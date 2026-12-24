# Calligra Words action fine-tuning

This project trains LFM3-1.7B to return the Words assistant’s action, target, and text fields. The generator uses the current C++ system prompt and action catalog. Examples are synthetic and use no user documents or third-party dataset rows. Training covers routing. The model does not execute any document edits during evaluation.

## Google Colab

Upload `Calligra-Words-LFM3-Colab.ipynb` to Colab. Choose **Runtime → Change runtime type → GPU**, then select **Run all**. The notebook embeds the data and code. It starts with a two-step setup check. Set `SMOKE_ONLY = False` and rerun from the settings cell when the check passes.

The full run saves an adapter, evaluates the base and tuned model on the same held-out prompts, and can export a Q4_K_M GGUF. The Colab notebook splits the GGUF into two binary parts, then downloads each part separately. Merge them in order with `copy /b words-lfm3-q4_k_m.gguf.part1+words-lfm3-q4_k_m.gguf.part2 words-lfm3-q4_k_m.gguf` on Windows or `cat words-lfm3-q4_k_m.gguf.part1 words-lfm3-q4_k_m.gguf.part2 > words-lfm3-q4_k_m.gguf` on Linux/macOS. The notebook uses Liquid AI’s documented CUDA training versions. [Liquid AI TRL guide](https://docs.liquid.ai/lfm/fine-tuning/trl)

The training script also accepts `--cpu-smoke` for one local step. It loads the public 16-bit model and uses workspace storage if you set `HF_HOME` there.

## Reproduce the bundle

From the repository root, run:

```powershell
python devtools/words-ai-training/generate_dataset.py
python devtools/words-ai-training/make_colab.py --dataset build-win/words-ai-training/dataset --out build-win/words-ai-training
python devtools/words-ai-training/evaluate.py build-win/words-ai-training/dataset/smoke.jsonl --out build-win/words-ai-training/lfm3-baseline.json
```

The generator rejects duplicate prompts with the same context across partitions and labels that refer to unavailable actions. The validation and test splits contain alternate phrasing and reserve unseen values for several action families. The smoke split covers commands reported during development and similar cases. Template siblings remain across splits, so benchmark figures still need confirmation on real, independently written requests.

## Evaluate for deployment

Compare action, target, and argument accuracy and check each wrong destructive proposal. The Colab comparison uses ordinary generation with the same settings for both weights. The Ollama evaluator applies the constrained JSON schema that Words uses. Compare both exported models through Ollama before deploying, and check actual document edits and Undo separately.

To stage a quantized candidate in Ollama, place the GGUF alongside a `Modelfile` whose `FROM` points to that file. Use a separate model name such as `words-lfm3:trial`. If Ollama does not select the LFM3 template, copy the template and settings from `ollama show lfm3:1.7b-q4_K_M --modelfile`, and update its `FROM` line to use the new GGUF. [Ollama model import](https://docs.ollama.com/import)

```powershell
ollama create words-lfm3:trial -f Modelfile
python devtools/words-ai-training/evaluate.py build-win/words-ai-training/dataset/test.jsonl --model words-lfm3:trial --out build-win/words-ai-training/lfm3-trial.json
```
