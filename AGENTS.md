# Agent instructions

## Desktop application updates

- After every change affecting MT Application, build the latest Release version and run the relevant regression tests.
- Deploy the tested executable and its required runtime files, resources and scripts to the build used by the existing `MT Application` desktop shortcut.
- If the application is running and its executable is locked, deploy to a separate Release directory and update the existing desktop shortcut to point to it. Preserve the running session and any unsaved work.
- Verify that the shortcut target, working directory and executable match the latest tested build before reporting the task complete.
- Tell the user that the desktop application is updated. If an older instance is still running, tell them to reopen MT Application using the desktop shortcut.
- If building, testing or deployment fails, report the specific failure and which version the shortcut currently opens.
