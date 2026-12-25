# Calligra NG instructions

## Windows Build and Microsoft Store packaging

* Use Release mode for all Calligra builds, rebuilds, and packages.
* Build only the Microsoft Store MSIX under the Store identity. Self-sign the MSIX with a code-signing certificate whose subject exactly matches the manifest publisher. With administrator approval as needed, trust the public certificate under Local Machine Trusted People and install the signed MSIX system-wide, including provisioning it for new users. Verify the expected version and healthy package status. Do not generate a separate unsigned local-test MSIX.
* Whenever an MSIX is generated or updated, commit all repository changes and push the commit to GitHub as part of the same task.
* Every Store MSIX must open with an empty Recent Documents list across all Calligra apps and entry points that show recent files. Exclude developer and test document history from the package payload. For the local systemwide  installation no need to clear recent documents.
* Keep the Words model at `ai/words-lfm3-q4_k_m.gguf` and the llama.cpp Windows x64 CPU server, companion DLLs, and runtime licenses in `ai/llama/`. Keep `/ai/` in `.gitignore`. Use the pinned llama.cpp build b11960 and verify the model's redistribution terms before Store submission.
* Build the standalone Windows AI companion in Release from the private sources in `ai/companion/`. Keep those sources outside the public repository and ship only `CalligraAiCompanion.exe` and its license from that directory. Keep the Words client and document integration under their existing LGPL license.
* Include the companion, runtime and model in the Store MSIX at those same relative paths. Include the LFM Open License and fine-tune notice beside the GGUF. Verify on the installed package that Words can start the companion, use its local endpoint on `127.0.0.1:18081`, and apply a structured edit.



## Linux Build

* Use Release mode for all Calligra builds, rebuilds, and packages.
* Exclude the Words AI assistant, its ribbon action, and all bundled AI assets from Linux builds and packages.
* When the user says “make deb,” fetch the latest commit from `main` on the Calligra NG GitHub repository and build that commit in Release mode in Ubuntu WSL. Generate the `.deb` in the workspace’s `build` folder, install it or upgrade the existing package in WSL, and verify that the installed package version matches the artifact. Report the Git commit, package path, and installed version.
