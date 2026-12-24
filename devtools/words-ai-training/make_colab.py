#!/usr/bin/env python3
"""Build self-contained GPU notebooks and a separate portable dataset bundle."""

import argparse
import base64
import io
import json
import zipfile
from pathlib import Path

HERE = Path(__file__).resolve().parent


def markdown(source):
    return {"cell_type": "markdown", "metadata": {}, "source": source.splitlines(keepends=True)}


def code(source):
    return {"cell_type": "code", "execution_count": None, "metadata": {}, "outputs": [], "source": source.splitlines(keepends=True)}


def make_bundle(dataset):
    buffer = io.BytesIO()
    with zipfile.ZipFile(buffer, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as archive:
        for name in ("generate_dataset.py", "evaluate.py", "train_lfm3.py", "requirements-colab.txt", "README.md"):
            archive.write(HERE / name, name)
        for name in ("train.jsonl", "validation.jsonl", "test.jsonl", "smoke.jsonl", "manifest.json"):
            archive.write(dataset / name, f"dataset/{name}")
    return buffer.getvalue()


def notebook(bundle, platform="colab"):
    kaggle = platform == "kaggle"
    output_root = "/kaggle/working/words-ai-training" if kaggle else "/content/words-ai-training"
    work_root = "/tmp/words-ai-training-kaggle" if kaggle else output_root
    settings = (
        "In Kaggle, choose **Settings → Accelerator → GPU**, enable **Internet**, then select **Run All**. "
        "The code uses the first GPU when Kaggle provides two. "
        if kaggle else "Choose **Runtime → Change runtime type → GPU**, then select **Run all**. "
    )
    download = (
        "Download the reports, adapter, and any GGUF from the notebook’s **Output** under `/kaggle/working/words-ai-training`."
        if kaggle else "For the large GGUF, run the split cell, then run each part-download cell separately and wait for each browser download to finish."
    )
    merge = (
        ""
        if kaggle else
        "Merge the downloaded files in order: `copy /b words-lfm3-q4_k_m.gguf.part1+words-lfm3-q4_k_m.gguf.part2 words-lfm3-q4_k_m.gguf` on Windows, or `cat words-lfm3-q4_k_m.gguf.part1 words-lfm3-q4_k_m.gguf.part2 > words-lfm3-q4_k_m.gguf` on Linux/macOS. "
    )
    encoded = base64.b64encode(bundle).decode("ascii")
    chunks = "\n".join(f'    "{encoded[start:start+100]}"' for start in range(0, len(encoded), 100))
    cells = [
        markdown(
            "# Fine-tune LFM3 for Calligra Words\n\n"
            + settings +
            "The synthetic dataset and training code are embedded. The notebook downloads the public LFM3 checkpoint "
            "and compares it with the adapter on the same held-out examples. No document edits run during evaluation.\n\n"
            "The first run defaults to a two-step setup check. "
            "Once it passes, set `SMOKE_ONLY = False` and rerun from the settings cell for full training and optional GGUF export."
        ),
        code(
            "import base64, io, json, os, subprocess, sys, zipfile\n"
            "from collections import deque\n"
            "from pathlib import Path\n\n"
            "subprocess.run(['nvidia-smi'], check=True)\n"
            f"WORK = Path({work_root!r})\n"
            f"RESULTS = Path({output_root!r})\n"
            "WORK.mkdir(parents=True, exist_ok=True)\n"
            "BUNDLE = (\n" + chunks + "\n)\n"
            "with zipfile.ZipFile(io.BytesIO(base64.b64decode(BUNDLE))) as archive:\n"
            "    archive.extractall(WORK)\n"
            "print((WORK / 'dataset' / 'manifest.json').read_text())\n"
        ),
        code(
            "SMOKE_ONLY = True\n"
            "EXPORT_GGUF = True\n"
            "EVAL_LIMIT = 64  # Set to 239 to evaluate the entire test split.\n\n"
            "subprocess.run([sys.executable, '-m', 'venv', str(WORK / 'venv')], check=True)\n"
            "PYTHON = str(WORK / 'venv' / 'bin' / 'python')\n"
            "def run(*command):\n"
            "    tail = deque(maxlen=30)\n"
            "    env = dict(os.environ, PYTHONUNBUFFERED='1')\n"
            + ("    env.update(CUDA_VISIBLE_DEVICES='0', HF_HOME=str(WORK / 'hf-cache'))\n" if kaggle else "") +
            "    with subprocess.Popen(list(command), cwd=WORK, env=env, stdout=subprocess.PIPE,\n"
            "                          stderr=subprocess.STDOUT, text=True, encoding='utf-8', errors='replace') as child:\n"
            "        for line in child.stdout:\n"
            "            tail.append(line)\n"
            "            print(line, end='', flush=True)\n"
            "        if child.wait():\n"
            "            raise RuntimeError('Command failed. Last output lines:\\n' + ''.join(tail))\n\n"
            "run(PYTHON, '-m', 'pip', 'install', '-r', 'requirements-colab.txt')\n"
        ),
        code(
            "OUT = RESULTS / ('smoke-run' if SMOKE_ONLY else 'full-run')\n"
            "command = [PYTHON, 'train_lfm3.py', '--dataset', 'dataset', '--out', str(OUT), '--eval-limit', str(EVAL_LIMIT)]\n"
            "if SMOKE_ONLY:\n"
            "    command.append('--smoke')\n"
            "elif EXPORT_GGUF:\n"
            "    command.append('--merge')\n"
            "run(*command)\n"
            "for name in ('base-evaluation.json', 'adapter-evaluation.json'):\n"
            "    print(name, json.loads((OUT / name).read_text())['summary'])\n"
        ),
        code(
            "if EXPORT_GGUF and not SMOKE_ONLY:\n"
            "    LLAMA = WORK / 'llama.cpp'\n"
            "    if not LLAMA.exists():\n"
            "        run('git', 'clone', '--depth', '1', 'https://github.com/ggml-org/llama.cpp.git', str(LLAMA))\n"
            "    run(sys.executable, '-m', 'venv', str(WORK / 'export-venv'))\n"
            "    EXPORT_PYTHON = str(WORK / 'export-venv' / 'bin' / 'python')\n"
            "    run(EXPORT_PYTHON, '-m', 'pip', 'install', '-r', str(LLAMA / 'requirements' / 'requirements-convert_hf_to_gguf.txt'))\n"
            "    run(EXPORT_PYTHON, '-m', 'pip', 'install', '--upgrade', 'transformers==5.24.1', 'tokenizers>=0.23.1', 'huggingface-hub>=1.31.0')\n"
            "    normalize_tokenizer = \"import json, pathlib; base=pathlib.Path(r'\" + str(OUT / 'merged') + \"'); paths=[base/'tokenizer_config.json', base/'special_tokens_map.json']; [(lambda p,d: (d.pop('extra_special_tokens', None), p.write_text(json.dumps(d, ensure_ascii=False, indent=2))))(p, json.loads(p.read_text())) for p in paths if p.exists()]\"\n"
            "    run(EXPORT_PYTHON, '-c', normalize_tokenizer)\n"
            "    run('cmake', '-S', str(LLAMA), '-B', str(LLAMA / 'build'), '-DCMAKE_BUILD_TYPE=Release',\n"
            "        '-DLLAMA_BUILD_TESTS=OFF', '-DLLAMA_BUILD_TOOLS=ON', '-DLLAMA_CURL=OFF')\n"
            "    run('cmake', '--build', str(LLAMA / 'build'), '--target', 'llama-quantize', '--parallel', '2')\n"
            "    f16 = OUT / 'words-lfm3-f16.gguf'\n"
            "    gguf = OUT / 'words-lfm3-q4_k_m.gguf'\n"
            "    run(EXPORT_PYTHON, str(LLAMA / 'convert_hf_to_gguf.py'), str(OUT / 'merged'), '--outfile', str(f16), '--outtype', 'f16')\n"
            "    run(str(LLAMA / 'build' / 'bin' / 'llama-quantize'), str(f16), str(gguf), 'Q4_K_M')\n"
            "    print(gguf)\n"
        ),
        *(
            [
                code(
                    "if EXPORT_GGUF and not SMOKE_ONLY:\n"
                    "    gguf_path = Path(gguf)\n"
                    "    if not gguf_path.is_file():\n"
                    "        raise FileNotFoundError(f'GGUF not found: {gguf_path}; run the export cell first.')\n"
                    "    total_size = gguf_path.stat().st_size\n"
                    "    first_size = (total_size + 1) // 2\n"
                    "    parts = []\n"
                    "    with gguf_path.open('rb') as source:\n"
                    "        for index, part_size in enumerate((first_size, total_size - first_size), start=1):\n"
                    "            part = gguf_path.with_name(gguf_path.name + f'.part{index}')\n"
                    "            remaining = part_size\n"
                    "            with part.open('wb') as target:\n"
                    "                while remaining:\n"
                    "                    chunk = source.read(min(16 * 1024 * 1024, remaining))\n"
                    "                    if not chunk:\n"
                    "                        raise EOFError(f'Unexpected end of {gguf_path} while writing {part}.')\n"
                    "                    target.write(chunk)\n"
                    "                    remaining -= len(chunk)\n"
                    "            if part.stat().st_size != part_size:\n"
                    "                raise IOError(f'Incorrect size for {part}: expected {part_size} bytes.')\n"
                    "            parts.append(part)\n"
                    "            print(f'{part}: {part_size:,} bytes')\n"
                    "else:\n"
                    "    print('No GGUF to split. Set SMOKE_ONLY = False and EXPORT_GGUF = True to create one.')\n"
                ),
                code(
                    "if EXPORT_GGUF and not SMOKE_ONLY:\n"
                    "    from google.colab import files\n"
                    "    files.download(str(parts[0]))\n"
                    "else:\n"
                    "    print('Create the GGUF parts first by running the split cell.')\n"
                ),
                code(
                    "if EXPORT_GGUF and not SMOKE_ONLY:\n"
                    "    from google.colab import files\n"
                    "    files.download(str(parts[1]))\n"
                    "else:\n"
                    "    print('Create the GGUF parts first by running the split cell.')\n"
                ),
            ]
            if not kaggle
            else []
        ),
        markdown(
            download + " " + merge +
            "Keep the existing Ollama model for comparison and check the tuned model with the same command schema before using it in Words."
        ),
    ]
    return {
        "cells": cells,
        "metadata": {
            **({} if kaggle else {"accelerator": "GPU", "colab": {"name": "Calligra Words LFM3 fine-tuning"}}),
            "kernelspec": {"display_name": "Python 3", "language": "python", "name": "python3"},
            "language_info": {"name": "python"},
        },
        "nbformat": 4,
        "nbformat_minor": 0,
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--dataset", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--platform", choices=("colab", "kaggle"), default="colab")
    args = parser.parse_args()
    data = make_bundle(args.dataset)
    args.out.mkdir(parents=True, exist_ok=True)
    (args.out / "words-ai-training.zip").write_bytes(data)
    path = args.out / f"Calligra-Words-LFM3-{args.platform.capitalize()}.ipynb"
    path.write_text(json.dumps(notebook(data, args.platform), ensure_ascii=False, indent=1) + "\n", encoding="utf-8")
    print(path.resolve())


if __name__ == "__main__":
    main()
