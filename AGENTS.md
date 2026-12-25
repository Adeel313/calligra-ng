# Calligra NG instructions

## Windows Build and Microsoft Store packaging

* Use Release mode for all Calligra builds, rebuilds, and packages.
* Build only the Microsoft Store MSIX under the Store identity. Self-sign the MSIX with a code-signing certificate whose subject exactly matches the manifest publisher. With administrator approval as needed, trust the public certificate under Local Machine Trusted People and install the signed MSIX system-wide, including provisioning it for new users. Verify the expected version and healthy package status. Do not generate a separate unsigned local-test MSIX.
* Whenever an MSIX is generated or updated, commit all repository changes and push the commit to GitHub as part of the same task.
* Every Store MSIX must open with an empty Recent Documents list across all Calligra apps and entry points that show recent files. Exclude developer and test document history from the package payload. For the local systemwide  installation no need to clear recent documents.
* Keep the Words model at `ai/words-lfm3-q4_k_m.gguf` and the llama.cpp Windows x64 CPU server, companion DLLs, and runtime licenses in `ai/llama/`. Keep `/ai/` in `.gitignore`. Use the pinned llama.cpp build b11960 and verify the model's redistribution terms before Store submission.
* Include both AI assets in every Store MSIX at those same relative paths. Verify on the installed package that Words can start the bundled server on `127.0.0.1:18081` and use it for a structured editing command.



## Linux Build

* Use Release mode for all Calligra builds, rebuilds, and packages.
