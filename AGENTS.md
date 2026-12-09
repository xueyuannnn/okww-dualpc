# Agent Instructions

## Python

- When running Python commands in this repository, use the local virtual environment if it exists.
- On Windows/PowerShell, prefer `.\.venv\Scripts\python.exe` when present.
- On POSIX shells, prefer `./.venv/bin/python` when present.
- Fall back to `python` only when no local `.venv` interpreter exists.
- Prefer invoking the interpreter directly, for example `.\.venv\Scripts\python.exe -m pytest`, instead of relying on shell activation.

## Windows compatibility

- Base Win7 application builds on the latest published GitHub application Release tag and its exact commit, excluding environment releases and drafts. Do not include unreleased development changes or change only the version label. Keep Win7 platform adaptations separate.
- Maintain Windows 7 SP1 x64 as a separate compatibility target alongside the Windows 10/11 build. Follow `docs/windows-compatibility.md` for the current status and acceptance requirements.
- Keep the task, combat and device protocol behavior shared. Isolate platform and dependency differences instead of downgrading the modern runtime.
- When changing Windows APIs, capture, inference, Python dependencies or packaging, check both targets. Run `tools_release/audit_win7.py --check-optional-apis` for source changes.
- Do not claim Windows 7 support or publish a Windows 7 package until that complete package passes the Windows 7 acceptance checks. A successful modern build or static audit is insufficient.
- While the first Win7 port is incomplete, modern releases may continue with their existing requirements. Record pending legacy work explicitly; do not label a modern package as Win7-compatible.

## Build delivery and publication

- Build and validate packages locally first. After every completed build, provide the version and clickable absolute paths to the standard package, personal package and installed executable when available.
- For every standard cumulative update build, deliver two local copies: the original unversioned archive (`OK-WW-DualPC-update-win10-11-x64.zip`, for GitHub Release upload) and a versioned copy (`OK-WW-DualPC-update-win10-11-x64-beta<N>.zip`, for local identification), and report both clickable paths.
- After local validation, update the personal installation targeted by the desktop shortcut by default. Keep the shortcut in place, preserve the existing profile, and verify the installed version and profile before reporting delivery.
- Wait for an explicit publication command for that build before pushing to GitHub, creating or pushing tags, uploading release assets, or publishing a release. Approval for an earlier build does not authorize publication of a later build.
- Keep existing published versions unchanged unless the user explicitly requests a change or removal.

## Language responsibility boundaries (release acceptance gate)

These layers are fixed for all future versions, not just for one fix:

- **C++ (`native/`)** owns capture, image processing, hardware input, UI, task scheduling, state, decisions, rotation sequencing, and the low-level bridge. Every shared image capability has exactly one C++ implementation exposed through a typed interface (`CombatHost::segmentedGauge`, `CombatHost::whiteRatio`, `CombatVision`, `character_bridge`). Rust (`crates/`) has been retired and migrated completely into C++.
- **Python (`workshop/`, `src/char/`, imported teams)** executes workshop/team scripts and user logic only. Capture and input go through the bridge, never through OS or hardware APIs directly.

Adding a cross-language capability means one C++ implementation plus a typed bridge interface. Never reimplement the same low-level capability in Python or reintroduce Rust (`crates/`). Changes that add an OS/hardware/capture API dependency to Python workshop code, remove a C++ central entry, or reintroduce `crates/*.rs` are rejected.

Frozen legacy exceptions: `src/task/MouseResetTask.py` and `src/task/MultiAccountDailyTask.py` are original single-PC Python tasks that call Win32 directly. Do not add new files to this set; new code must route through C++.

Before every build and release, run:

```powershell
.\.venv\Scripts\python.exe tools_release\check_architecture_boundaries.py
.\.venv\Scripts\python.exe tools_release\check_architecture_boundaries.py --self-test
```

A non-zero exit code is an acceptance failure; do not deliver that build. `run_tests.ps1` executes the first check automatically. See `docs/development.md` for the Chinese description.

## Environment and cumulative updates

- Default public delivery is a fixed environment archive plus one cumulative application archive per version. Compare against the environment, not the preceding application release; users must be able to skip intermediate releases.
- Use `tools_release/prepare_environment.py`. Keep runtime dependencies and models immutable within an environment ID. Dependency changes require a new environment ID and archive; never replace a published environment in place.
- Keep the matching environment link first in the README download section. Version releases provide the cumulative application archive, source archive and checksums. Do not put the complete source tree or private profiles into application updates.
- Publish the immutable environment in its own Release. Keep its download link at the top of the README and in every matching application release. Do not mark an environment release as the application's Latest. Verify both public release asset hashes and download links before reporting publication complete.
- Test version jumps, reverted application files, removed managed files, mismatched environments, preserved profiles and rollback. Keep personal archives local. Publication still requires an explicit command for that build.
