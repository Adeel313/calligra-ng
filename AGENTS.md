# Calligra NG instructions

## Windows Build and Microsoft Store packaging

* Use Release mode for all Calligra builds, rebuilds, and packages.
* Build only the Microsoft Store MSIX under the Store identity. Self-sign the MSIX with a code-signing certificate whose subject exactly matches the manifest publisher. With administrator approval as needed, trust the public certificate under Local Machine Trusted People and install the signed MSIX system-wide, including provisioning it for new users. Verify the expected version and healthy package status. Do not generate a separate unsigned local-test MSIX.
* Whenever an MSIX is generated or updated, commit all repository changes and push the commit to GitHub as part of the same task.
* Every Store MSIX must open with an empty Recent Documents list across all Calligra apps and entry points that show recent files. Exclude developer and test document history from the package payload. For the local systemwide  installation no need to clear recent documents.
* Keep `/ai/` in `.gitignore`. Use the instructions in the local `ai/README.md` for Windows Store builds that use the local overlay.



## Linux Build

* Use Release mode for all Calligra builds, rebuilds, and packages.
* Exclude the Words AI assistant, its ribbon action, and all bundled AI assets from Linux builds and packages.
* When the user says “make deb,” fetch the latest commit from `main` on the Calligra NG GitHub repository and build that commit in Release mode in Ubuntu WSL. Generate the `.deb` in the workspace’s `build` folder, install it or upgrade the existing package in WSL, and verify that the installed package version matches the artifact. Report the Git commit, package path, and installed version.
