# Calligra NG instructions

## Windows Build and Microsoft Store packaging

* Use Release mode for all Calligra builds, rebuilds, and packages.
* Build only the Microsoft Store MSIX under the Store identity. Self-sign the MSIX with a code-signing certificate whose subject exactly matches the manifest publisher. With administrator approval as needed, trust the public certificate under Local Machine Trusted People and install the signed MSIX system-wide, including provisioning it for new users. Verify the expected version and healthy package status. Do not generate a separate unsigned local-test MSIX.
* Whenever an MSIX is generated or updated, commit all repository changes and push the commit to GitHub as part of the same task.
* Every Store MSIX must open with an empty Recent Documents list across all Calligra apps and entry points that show recent files. Exclude developer and test document history from the package payload. For the local systemwide  installation no need to clear recent documents.



## Linux Build

* Use Release mode for all Calligra builds, rebuilds, and packages.
