# Clackety

A unified, cross-platform, low-latency mechanical keyboard sound emulator for **macOS** and **Linux** (CachyOS / Omarchy / KDE Plasma 6 on ARM64 & `x86_64`). Clackety plays **real per-key microphone recordings**—IBM Model M buckling springs, Cherry MX switches, Topre, and imported Mechvibes v1/v2 soundpacks—with a shared **C11 audio engine** and a single shared **Qt6 (C++17, zero-MOC) GUI**.

<table align="center">
  <tr>
    <td align="center" valign="top" width="50%">
      <img src="docs/screenshot-switches.png" alt="Clackety Switches tab" width="380" />
    </td>
    <td align="center" valign="top" width="50%">
      <img src="docs/screenshot-tune.png" alt="Clackety Tune tab" width="380" />
    </td>
  </tr>
</table>

## Architecture

- **`src/core/`** — Pure C11 W3C/evdev/macOS key mapping, modifier tracker, WAV reader/writer, `pack.json` loader, and lock-free 64-voice MPSC mixer (planar float32 for CoreAudio, interleaved float32 for PipeWire/ALSA) with exact 1:1 playback at stock pitch and cubic Hermite resampling + soft-knee limiter above `0.86`.
- **`src/engine/`** — Shared thread-safe controller managing pack discovery/caching, `config.json` persistence, preview wake timer, typing demo, and foreground keycap state.
- **`src/platform/`** — Minimal OS shims:
  - **macOS:** Direct CoreAudio `DefaultOutput` AudioUnit at 64 frames (~2.4 ms presentation lead; 256 on Bluetooth; AirPlay untouched), passive `.listenOnly` `CGEventTap` on a user-interactive run loop, Carbon `⌃⌥⌘K` global mute shortcut, `SMAppService` launch at login, and one-time migration from legacy `NSUserDefaults`.
  - **Linux:** Native PipeWire (`libpipewire-0.3`, 64-frame quantum) with ALSA fallback, and direct `/dev/input/event*` (`evdev`) with `inotify` hotplug.
- **`src/gui/`** — Single zero-MOC Qt6 Widgets UI shared by both platforms: custom vector switch stem badges, 2-column switch cards, sculpted 3D keycap tester (with retro IBM pebble-beige mode and live foreground typing feedback), adaptive Light & Dark themes, beep-free typing audition, and native menu bar / KDE system tray integration. On macOS, Qt6 frameworks are **prepackaged inside `Clackety.app`** via `macdeployqt` (dynamically linked under LGPL-3.0) so the app is completely self-contained.
- **`src/daemon/`** — Lightweight Linux `clacketyd` daemon exposing the shared engine over `$XDG_RUNTIME_DIR/clackety.sock`.
- **`bin/`** — Cross-platform `clackety-import.py` (Mechvibes v1/v2 → onset-trimmed 48 kHz mono WAV + `pack.json`) and Linux `clackety` CLI / Walker / Waybar helper.

## Bundled Soundpacks

All bundled packs in [Resources/Sounds/](Resources/Sounds/) are 48 kHz 16-bit mono PCM recordings with individual press and release samples trimmed to sub-millisecond onset and loudness-matched across packs:

| Soundpack | Type | Keycaps | Source | License |
| --- | --- | --- | --- | --- |
| **IBM Model M** | Buckling Spring (70g) | PBT | [zevv/bucklespring](https://github.com/zevv/bucklespring) | GPL-2.0 |
| **Cherry MX Blue** | Clicky | PBT | [hainguyents13/mechvibes](https://github.com/hainguyents13/mechvibes) | MIT |
| **MX Blue (ABS)** | Clicky | ABS | [hainguyents13/mechvibes](https://github.com/hainguyents13/mechvibes) | MIT |
| **Cherry MX Brown** | Tactile | PBT | [hainguyents13/mechvibes](https://github.com/hainguyents13/mechvibes) | MIT |
| **Cherry MX Black** | Heavy Linear | PBT | [hainguyents13/mechvibes](https://github.com/hainguyents13/mechvibes) | MIT |
| **Cherry MX Red** | Light Linear | ABS | [hainguyents13/mechvibes](https://github.com/hainguyents13/mechvibes) | MIT |
| **Topre Hybrid** | Electro-Capacitive | PBT | [hainguyents13/mechvibes](https://github.com/hainguyents13/mechvibes) | MIT |

See [Resources/Sounds/LICENSES.md](Resources/Sounds/LICENSES.md) for full attribution and license texts.

## Importing Custom Mechvibes Soundpacks

Click **+ Import Pack** in the **Switches** tab and select any Mechvibes v1/v2 or Clackety folder or `.zip` archive (WAV, MP3, M4A, FLAC, and AIFF work natively on macOS via `afconvert`; OGG/Opus uses `ffmpeg` when installed).

- **macOS CLI:** `/Applications/Clackety.app/Contents/MacOS/Clackety --import-pack ~/Downloads/my-pack.zip` (stored in `~/Library/Application Support/Clackety/Soundpacks/`).
- **Linux CLI:** `clackety import ~/Downloads/my-pack.zip` (stored in `~/.local/share/clackety/soundpacks/`).

Right-click any imported card to remove it.

## macOS Build & Install

Requires macOS 15.0+, Xcode Command Line Tools, and Homebrew Qt6 (`brew install qtbase pkgconf`). The built `dist/Clackety.app` bundles Qt6 frameworks and requires no external Qt6 installation to run.

```bash
make app       # Build, bundle Qt6 via macdeployqt, and sign dist/Clackety.app
make install   # Copy into /Applications/Clackety.app
make run       # Build and launch dist/Clackety.app
make test      # Run C11 core & engine tests
```

### Persistent Input Monitoring Signature

Create a trusted local self-signed code-signing certificate once so macOS preserves your **Input Monitoring** grant across rebuilds:

```bash
make setup-signing
make install
```

`scripts/build-app.sh` automatically signs with **Clackety Local Dev** once it exists in your login keychain (or pass `CODESIGN_IDENTITY="Apple Development: …" make app`).

## Linux (CachyOS / Omarchy / Arch — ARM64 & `x86_64`)

Option 1 — Arch / CachyOS native package ([PKGBUILD](packaging/arch/PKGBUILD)):
```bash
sudo pacman -S --needed base-devel pipewire pkgconf python qt6-base ffmpeg
cd packaging/arch && makepkg -si
sudo usermod -aG input "$USER"   # log out and back in once
systemctl --user enable --now clackety.service
```

Option 2 — Direct install script:
```bash
./scripts/install-linux.sh
```

```bash
clackety-gui                       # open shared Qt6 GUI & KDE system tray
clackety status                    # show active pack, backend, keyboards
clackety menu                      # interactive Walker / fzf pack switcher
clackety set cherry-mx-blue        # switch pack directly
clackety toggle                    # mute / unmute
clackety volume +5                 # adjust volume
clackety import ~/Downloads/x.zip  # import any Mechvibes v1/v2 pack
clackety test                      # play typing preview
```

Optional Omarchy snippets live in [packaging/linux/hyprland.conf](packaging/linux/hyprland.conf) and [packaging/linux/waybar-module.jsonc](packaging/linux/waybar-module.jsonc).

## Downloads

Prebuilt binaries for **macOS (arm64)** (`.dmg` and `.zip`, self-contained with Qt6 bundled), **Linux (`x86_64`)**, and **Linux (`arm64` / `aarch64`)** are published on [GitHub Releases](https://github.com/mturilin/clackety/releases) via [release.yml](.github/workflows/release.yml).

## License

Clackety's source code is licensed under the GNU General Public License, version 2.0 or (at your option) any later version (`GPL-2.0-or-later`; see [LICENSE](LICENSE)). Bundled third-party soundpack assets remain under their original licenses as documented in [Resources/Sounds/LICENSES.md](Resources/Sounds/LICENSES.md) (`GPL-2.0` for IBM Model M, `MIT` for Mechvibes). Qt6 is dynamically linked under the `LGPL-3.0`.
