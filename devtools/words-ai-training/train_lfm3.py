#!/usr/bin/env python3
"""Train and compare a Calligra Words classifier adapter on one CUDA GPU."""

import argparse
import json
import time
from pathlib import Path

from evaluate import read_rows, score, write_report

MODEL = "LiquidAI/LFM3-1.7B"
MAX_LENGTH = 1536


def training_columns(rows):
    return [{key: row[key] for key in ("prompt", "completion", "chat_template_kwargs")} for row in rows]


def check_dataset(tokenizer, *splits):
    for rows in splits:
        for row in rows:
            messages = row["prompt"] + row["completion"]
            tokens = tokenizer.apply_chat_template(messages, tokenize=True, return_dict=True, enable_thinking=False)
            if len(tokens["input_ids"]) > MAX_LENGTH:
                raise ValueError(f"Would truncate a training example: {row['prompt'][-1]['content']}")


def compare(model, tokenizer, rows, output, name, torch):
    results = []
    model.eval()
    for row in rows:
        inputs = tokenizer.apply_chat_template(
            row["prompt"], add_generation_prompt=True, tokenize=True,
            return_dict=True, return_tensors="pt", enable_thinking=False,
        ).to(model.device)
        start = time.perf_counter()
        with torch.inference_mode():
            generated = model.generate(**inputs, do_sample=False, max_new_tokens=128, use_cache=True)
        continuation = generated[0, inputs["input_ids"].shape[-1]:]
        content = tokenizer.decode(continuation, skip_special_tokens=True).strip()
        if "</think>" in content:
            content = content.rsplit("</think>", 1)[1].strip()
        results.append(score(row, content, time.perf_counter() - start))
    summary = write_report(output, name, results)
    print(f"{name}: {json.dumps(summary)}", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--dataset", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--epochs", type=float, default=2)
    parser.add_argument("--eval-limit", type=int, default=64)
    parser.add_argument("--smoke", action="store_true", help="Run two training steps as a CUDA setup check.")
    parser.add_argument("--cpu-smoke", action="store_true", help="Run one local training step without CUDA.")
    parser.add_argument("--merge", action="store_true", help="Save merged BF16/FP16 weights for GGUF export.")
    args = parser.parse_args()
    if args.epochs <= 0 or args.eval_limit < 1:
        parser.error("Epochs and evaluation limit must be positive.")

    import torch

    if not args.cpu_smoke and not torch.cuda.is_available():
        raise SystemExit("CUDA is unavailable. In Colab choose Runtime > Change runtime type > GPU.")
    if args.cpu_smoke:
        args.smoke = True
        torch.set_num_threads(min(4, torch.get_num_threads()))

    from datasets import Dataset
    from peft import LoraConfig
    from transformers import AutoModelForCausalLM, AutoTokenizer
    from trl import SFTConfig, SFTTrainer

    device = "cpu" if args.cpu_smoke else "cuda"
    bf16 = device == "cuda" and torch.cuda.is_bf16_supported()
    dtype = torch.bfloat16 if bf16 or args.cpu_smoke else torch.float16
    hardware = "CPU" if args.cpu_smoke else torch.cuda.get_device_name(0)
    print(f"Device: {hardware}; weight precision: {dtype}", flush=True)

    train = read_rows(args.dataset / "train.jsonl")
    validation = read_rows(args.dataset / "validation.jsonl")
    test = read_rows(args.dataset / "test.jsonl")[:args.eval_limit]
    smoke = read_rows(args.dataset / "smoke.jsonl")
    tokenizer = AutoTokenizer.from_pretrained(MODEL)
    if tokenizer.pad_token is None:
        tokenizer.pad_token = tokenizer.eos_token
    if args.smoke:
        train, validation = train[:16], validation[:8]
    check_dataset(tokenizer, train, validation)

    model = AutoModelForCausalLM.from_pretrained(MODEL, dtype=dtype, device_map=device)
    eval_rows = smoke[:1] if args.cpu_smoke else smoke[:2] if args.smoke else smoke + test
    compare(model, tokenizer, eval_rows, args.out / "base-evaluation.json", MODEL, torch)

    config = SFTConfig(
        output_dir=str(args.out / "checkpoints"),
        num_train_epochs=args.epochs,
        max_steps=1 if args.cpu_smoke else 2 if args.smoke else -1,
        per_device_train_batch_size=1,
        gradient_accumulation_steps=1 if args.smoke else 8,
        per_device_eval_batch_size=1,
        learning_rate=2e-4,
        max_length=MAX_LENGTH,
        completion_only_loss=True,
        gradient_checkpointing=True,
        use_cpu=args.cpu_smoke,
        bf16=bf16,
        fp16=device == "cuda" and not bf16,
        eval_strategy="no" if args.smoke else "epoch",
        save_strategy="no" if args.smoke else "epoch",
        save_total_limit=1,
        logging_steps=1 if args.smoke else 10,
        report_to="none",
        seed=2026,
    )
    trainer = SFTTrainer(
        model=model,
        args=config,
        train_dataset=Dataset.from_list(training_columns(train)),
        eval_dataset=Dataset.from_list(training_columns(validation)),
        processing_class=tokenizer,
        peft_config=LoraConfig(r=8, lora_alpha=16, target_modules="all-linear", task_type="CAUSAL_LM"),
    )
    trainer.model.print_trainable_parameters()
    batch = next(iter(trainer.get_train_dataloader()))
    supervised = batch["labels"] != -100
    if not supervised.any() or supervised.all():
        raise RuntimeError("Expected masked prompt tokens and supervised answer tokens.")
    print("First supervised answer:", tokenizer.decode(batch["labels"][supervised].tolist()), flush=True)
    del batch, supervised

    trainer.train()
    adapter = args.out / "adapter"
    trainer.save_model(str(adapter))
    tokenizer.save_pretrained(adapter)
    compare(trainer.model, tokenizer, eval_rows, args.out / "adapter-evaluation.json", "Words LFM3 LoRA", torch)
    if args.merge:
        merged = trainer.model.merge_and_unload()
        merged.save_pretrained(args.out / "merged")
        tokenizer.save_pretrained(args.out / "merged")


if __name__ == "__main__":
    main()
