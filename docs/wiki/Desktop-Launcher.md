# Desktop Launcher

The experimental C# launcher is not part of the nightlies yet. Use
`Launch Consolation.bat` unless you build the launcher yourself. Its Settings page includes **Repair client files**, which
reinstalls the latest nightly package after a warning and confirmation. Nightly
builds are highly unstable; if repair does not help, try an older nightly.

Repair replaces approved client files, including debug builds, and backs up
existing copies. It does not install the original game, remove extra files or
launch the game afterward. Close the game before updating or repairing.

Progress is shown for download bytes, file verification, backup preparation,
installation and rollback. Lookup and archive hashing use an indeterminate
bar; percentages describe the current stage rather than overall time remaining.

## Updater script options

The update confirmation offers Yes, No and Cancel. No or Cancel skips the
installation and continues starting the game if the operation came from Play.
The **Skip updates (-noupdate)** checkbox beside Play mirrors the inverse of
the Settings pre-launch update checkbox and is saved with launch preferences.
It skips automatic checks, not explicit update or repair actions.
All launch-option checkboxes save immediately when toggled, including Skip
updates, skip intro and diagnostics.
They restore on the next launcher start without requiring Save or Play.
Game-folder and offline-name edits still use their Save buttons. Preferences
are stored in `%LOCALAPPDATA%/ProjectConsolation/launcher.json`.

The launcher does not force fullscreen or windowed mode. Its display-mode
toggle has been removed, and older saved values for that toggle are ignored.
Existing game display settings are left unchanged.

After successfully starting the native game launcher, the desktop launcher exits
completely instead of minimizing. Its timer stops and its single-instance lock
is released. Launch failures leave it open with error details; update/repair
operations do not trigger auto-exit. Old minimize-after-launch preferences are
ignored. This confirms process creation, not that the game reached a map.

The launcher bundles `Support/Check Consolation Updates.ps1`; these are script
switches, not game console commands or game launch flags:

- `-GameDirectory <path>` selects the game installation.
- `-Repair` warns and asks for confirmation, then reinstalls all approved files
  from the latest nightly, even when local files already match. It permits
  replacing a debug client, unlike ordinary updates.
- `-ProgressOutput` emits line-delimited `[consolation-progress]` JSON records
  for the launcher's progress display. Without it, normal script output remains.
- `-CheckOnly` reports changes without installation or repair confirmation.
- `-NoUpdate` returns immediately without downloading or changing files.
- `-CancelEventName <name>` is the launcher's cooperative Windows event, not a
  general game flag. Requests stop lookup/download/verification before any game
  files change. Installation and rollback are never interrupted. Cancellation
  during a pre-launch update still permits normal game validation and launch.
- `-RestoreBackup <id>` verifies and restores original files from a complete
  `consolation-update-backups/<id>/backup.json` backup, after confirmation.
  Current copies receive a new backup. Added files are retained; this is not
  an exact downgrade to an older release. Older backups without manifests,
  incomplete backups and corrupt originals require manual recovery.

Keep the complete launcher output together, including its Support folder.
Package verification and rollback remain required in repair mode. A failed
rollback blocks further launches in that launcher session and reports the
backup path for manual restoration.

## Installation details and diagnostics

Play shows the installed client version/debug flag and the selected nightly
name, tag and date during an update. A disk-only x86 multiplayer marker check,
matching the client's compatibility policy, blocks unsupported original game
binaries before launch. Repair does not replace the original multiplayer DLL.

Steam status distinguishes running, not running and unavailable. Running does
not establish sign-in or a working game connection; those are not verified by
the launcher. Without Steam, System Link remains the fallback.

The Play page fits without a scrollbar: its artwork shrinks with the window
while launch controls and installation details remain visible. When Steam is
not running, a reminder urges you to set your name in Settings (with a direct
link to the name field), or use `name "YourName"` in the in-game console. The
reminder is advisory and does not block launching. Settings retains scrolling
so all its options remain accessible.

Result/error windows offer Copy details, Open logs and the wiki. Reports are
stored locally in `%LOCALAPPDATA%/ProjectConsolation/logs` and are not uploaded.
Settings offers backup selection/restoration. Window size/position are saved on
close without implicitly saving other edited preferences; unplugged-monitor
positions are clamped to the primary work area.
