# DeskHop — custom firmware

This branch adds a set of features on top of the official [hrvach/deskhop](https://github.com/hrvach/deskhop) firmware.

- **Base:** tag `official-base` (official `main` at commit `7c1e7b2`, v0.80 plus later upstream fixes).
- **Integration branch:** `custom`. Every change goes through a `feat/<scope>/<details>` branch and a pull request.
- **Full diff with upstream:** `git diff official-base custom`, or `compare/official-base...custom` on GitHub.

## Features

| Feature | Behaviour |
| --- | --- |
| Shared monitor | One monitor for both outputs. The toggle key (Mail key, or Left Ctrl + Caps Lock) switches keyboard, mouse and the monitor input. The firmware sends F23 / F24 to a host that switches the input over DDC/CI. |
| Secondary screen on the macOS output | While the shared monitor shows the macOS output, the mouse runs in relative mode so macOS handles its own screens. While it shows the other output, the mouse moves between that output and the macOS secondary screen without switching the monitor. |
| Synced Caps Lock | On every output switch, the new output takes the Caps Lock state of the previous one. |
| Wake both hosts | After one minute without input, the first key or mouse event wakes both hosts (USB remote wake-up, or a 1-pixel mouse nudge to turn the display back on). |
| Per-OS shortcuts | Back mouse button + wheel, or Right Ctrl + arrows: previous / next virtual desktop and overview, translated for the active output's OS (macOS, Windows, GNOME). |
| Diagnostic build | The `-logs` firmware streams a log over USB serial on output A. Right Ctrl + 1…9 writes a marker, Right Ctrl + 0 prints both boards' versions. |

Settings live in `src/include/custom.h`; the code is in `src/custom.c`, with small hooks in the upstream sources.

## Host side

The firmware sends **F23** (monitor to the macOS output) or **F24** (monitor to the other output) to the host on output A. That host runs a small script that changes the monitor input with DDC/CI (VCP code `0x60`), for example with [ControlMyMonitor](https://www.nirsoft.net/utils/control_my_monitor.html) and AutoHotkey on Windows, or `ddcutil` on Linux.

## Build and release

- The CI (`.github/workflows/custom-firmware.yml`) builds every pull request to `custom` and every push to `custom`, and uploads the normal and `-logs` `.uf2` files as an artifact.
- When a push to `custom` carries a `VERSION_MINOR` that has no `v0.XX-custom` tag yet, the CI creates the tag and a GitHub release with both `.uf2` files. **Run workflow** in the Actions tab does the same on demand.
- **Always bump `VERSION_MINOR` in `CMakeLists.txt` for a new release**: the second board only pulls firmware that is newer than its own.
- Local build: `docker compose -f misc/docker.yml run --rm build_container`.

## Flashing

Press **Left Ctrl + Right Shift + C + O**, copy the `.uf2` file to the `DESKHOP` drive, and wait about two minutes while the second board updates.
