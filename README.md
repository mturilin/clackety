<h1 align="center">⌨️✨ Clackety</h1>

<p align="center">
  <em>Feel every word. Real mechanical keyboard ASMR for macOS and Linux.</em>
</p>

<p align="center">
  <a href="https://github.com/mturilin/clackety/releases/latest"><strong>Download Latest</strong></a>
  &nbsp;·&nbsp;
  <a href="#why-clackety">Why Clackety</a>
  &nbsp;·&nbsp;
  <a href="#soundpacks">Soundpacks</a>
  &nbsp;·&nbsp;
  <a href="#under-the-hood">Under the Hood</a>
</p>

<br />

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

<a id="why-clackety"></a>
## 🎧 Why the sound of typing matters

There is a reason the mechanical keyboard community is thriving right now — from classic IBM Model Ms to modern custom builds with crisp Cherry MX or cushioned Topre switches. Every keystroke has weight, a sharp snap, or a soft, resonant *thock*. Compared to a flat, whisper-quiet laptop keyboard, it feels like working with a machine that actually answers back: calming ASMR while writing late at night, steady momentum when you are deep in code, and a grounded sense of feeling connected to your thoughts and your computer.

Of course, great mechanical keyboards are not cheap — and owning a few to explore different switches, keycaps, or classics like a Topre or Model M can easily run into hundreds of dollars. And even if you already have a favorite board sitting on your desk, you cannot always haul it to a café, a quiet office, or the couch without annoying the people sitting nearby.

**Clackety** brings that sound and presence to whatever keyboard is already in front of you, for free. Whether you want the satisfaction of real switch ASMR without spending a fortune, want to live with different switch sounds before buying hardware, or just want to slip on headphones and take your favorite sound on the go, pick a switch and start typing.

## 💛 Made for the feel

- **🎙️ Real recordings, never fake clicks** — Every sound comes from real 48 kHz microphone recordings of actual switches, capturing both the downstroke and the subtle return when your finger lifts.
- **⚡ Instant under your fingers** — Triggered directly on the native audio path so each click lands the moment you press a key, not a beat later. Your ears and fingertips stay in sync, so the illusion actually holds.
- **🎚️ Shape it to your mood** — Shift pitch up or down, add gentle key-to-key variation so fast typing stays organic instead of robotic, widen the stereo spread across the board, or dial back key-up sounds.
- **🎹 Play with switches like a desk toy** — Tap the sculpted mini keycaps (which even shift into retro IBM pebble-beige on the Model M) or just type straight inside the window with zero system alert beeps.
- **📦 Bring your own favorites** — Already collect Mechvibes soundpacks? Import any Mechvibes v1/v2 or Clackety folder or `.zip` and keep it right alongside the built-in switches.
- **🔒 Quiet, light, and private** — Lives softly in your menu bar or KDE system tray, pauses automatically in macOS password fields, toggles anywhere with `⌃⌥⌘K` on macOS, and never translates, logs, stores, or transmits a single character you type.

<a id="soundpacks"></a>
## 🎛️ Choose your sound

Twelve classic and modern switches are bundled in [Resources/Sounds/](Resources/Sounds/) — recorded from real keyboards, trimmed cleanly to the onset, resampled to 48 kHz, and loudness-matched so switching feels effortless:

| Soundpack | Type | Keycaps / Notes | Feel & Vibe | Source | License |
| --- | --- | --- | --- | --- | --- |
| **IBM Model M** | Buckling Spring (70g) | PBT | Crisp vintage snap with unmistakable spring ring | [zevv/bucklespring](https://github.com/zevv/bucklespring) | GPL-2.0 |
| **Kailh Box Jade** | Click Bar | 17 real strokes mapped | Sharp, punchy click-bar snap on press and release | [el_boss (Freesound)](https://freesound.org/people/el_boss/sounds/643558/) | [CC0 1.0](https://creativecommons.org/publicdomain/zero/1.0/) |
| **Cherry MX Blue** | Clicky | PBT | Bright, lively click with a fuller body | [Mechvibes](https://mechvibes.com) | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| **MX Blue (ABS)** | Clicky | ABS | Sharper, snappier high-end clack | [Mechvibes](https://mechvibes.com) | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| **Cherry MX Brown** | Tactile | PBT | Warm, understated bump — easy on the ears | [Mechvibes](https://mechvibes.com) | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| **Cherry MX Black** | Heavy Linear | PBT | Deep, solid, steady bottom-out | [Mechvibes](https://mechvibes.com) | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| **Cherry MX Red** | Light Linear | ABS | Quick, airy, effortless tap | [Mechvibes](https://mechvibes.com) | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| **Topre Hybrid** | Electro-Capacitive | PBT | Soft, rounded, cozy *thock* | [Mechvibes](https://mechvibes.com) | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| **EG Crystal Purple** | Tactile | Everglide | Clean, lively tactile snap | [Mechvibes](https://mechvibes.com) | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| **EG Oreo** | Tactile | Everglide | Rounded, poppy acoustic feel | [Mechvibes](https://mechvibes.com) | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| **MX Brown (ABS)** | Tactile | ABS | Lighter, slightly brighter tactile clack | [Mechvibes](https://mechvibes.com) | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| **MX Black (ABS)** | Heavy Linear | ABS | Punchy, crisp heavy bottom-out | [Mechvibes](https://mechvibes.com) | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |

Keyboard sounds from [Mechvibes](https://mechvibes.com) (by Hai Nguyen, [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) — modified: trimmed, split into press/release, resampled to 48 kHz, and loudness-matched). See [Resources/Sounds/LICENSES.md](Resources/Sounds/LICENSES.md) for full attribution, modification notes, and license texts.

## ⬇️ Get Clackety

Prebuilt downloads are published on [GitHub Releases](https://github.com/mturilin/clackety/releases/latest) via [release.yml](.github/workflows/release.yml) (with checksums in `SHA256SUMS.txt`):

- **macOS (Apple Silicon / arm64, macOS 15+):** Grab `Clackety-*-macos-arm64.dmg` (or `.zip`) and drag `Clackety.app` into `/Applications`. Qt6 is bundled right inside the app, so nothing else is required.
  - *First launch:* CI builds are ad-hoc signed. If Gatekeeper prompts, run `xattr -dr com.apple.quarantine /Applications/Clackety.app`, then grant **Input Monitoring** when asked so Clackety can hear key presses across apps.
- **Linux (`x86_64` & `arm64` / `aarch64`):** Grab the matching `clackety-*-linux-*.tar.gz`, extract it, and run `./install.sh` (dynamically linked against PipeWire and Qt6 6.4+).
  - Add yourself to the `input` group once (`sudo usermod -aG input "$USER"`, then log out and back in) for global key capture.
  - Using Arch, CachyOS, or Omarchy? You can also build a native package with [PKGBUILD](packaging/arch/PKGBUILD) below.

## 📦 Adding Custom Soundpacks

Want even more switches — like Kailh Box White, custom boards, or niche builds? Browse community packs on [mechvibes.com/sound-packs](https://mechvibes.com/sound-packs) (each pack keeps its own creator license for personal use) and import them straight into Clackety.

Click **+ Import Pack** in the **Switches** tab and pick any Mechvibes v1/v2 or Clackety folder or `.zip` archive (WAV, MP3, M4A, FLAC, and AIFF work natively on macOS via `afconvert`; OGG/Opus uses `ffmpeg` when installed).

- **macOS CLI:** `/Applications/Clackety.app/Contents/MacOS/Clackety --import-pack ~/Downloads/my-pack.zip` (stored in `~/Library/Application Support/Clackety/Soundpacks/`).
- **Linux CLI:** `clackety import ~/Downloads/my-pack.zip` (stored in `~/.local/share/clackety/soundpacks/`).

Right-click any imported card to remove it.

<a id="under-the-hood"></a>
## 🛠️ Under the Hood & Building from Source

Clackety is powered by a shared C11 audio engine and a single shared Qt6 (C++17, zero-MOC) GUI across macOS and Linux (CachyOS / Omarchy / KDE Plasma 6 on ARM64 & `x86_64`).

<details>
<summary><strong>Architecture & technical details</strong></summary>

- **`src/core/`** — Pure C11 W3C/evdev/macOS key mapping, modifier tracker, WAV reader/writer, `pack.json` loader, and lock-free 64-voice MPSC mixer (planar float32 for CoreAudio, interleaved float32 for PipeWire/ALSA) with exact 1:1 playback at stock pitch and cubic Hermite resampling + soft-knee limiter above `0.86`.
- **`src/engine/`** — Shared thread-safe controller managing pack discovery/caching, `config.json` persistence, preview wake timer, typing demo, and foreground keycap state.
- **`src/platform/`** — Minimal OS shims:
  - **macOS:** Direct CoreAudio `DefaultOutput` AudioUnit at 64 frames (~2.4 ms presentation lead; 256 on Bluetooth; AirPlay untouched), passive `.listenOnly` `CGEventTap` on a user-interactive run loop, Carbon `⌃⌥⌘K` global mute shortcut, `SMAppService` launch at login, and one-time migration from legacy `NSUserDefaults`.
  - **Linux:** Native PipeWire (`libpipewire-0.3`, 64-frame quantum) with ALSA fallback, and direct `/dev/input/event*` (`evdev`) with `inotify` hotplug.
- **`src/gui/`** — Single zero-MOC Qt6 Widgets UI shared by both platforms: custom vector switch stem badges, 2-column switch cards, sculpted 3D keycap tester (with retro IBM pebble-beige mode and live foreground typing feedback), adaptive Light & Dark themes, beep-free typing audition, and native menu bar / KDE system tray integration. On macOS, Qt6 frameworks are **prepackaged inside `Clackety.app`** via `macdeployqt` (dynamically linked under LGPL-3.0) so the app is completely self-contained.
- **`src/daemon/`** — Lightweight Linux `clacketyd` daemon exposing the shared engine over `$XDG_RUNTIME_DIR/clackety.sock`.
- **`bin/`** — Cross-platform `clackety-import.py` (Mechvibes v1/v2 → onset-trimmed 48 kHz mono WAV + `pack.json`) and Linux `clackety` CLI / Walker / Waybar helper.

</details>

<details>
<summary><strong>Build from source on macOS</strong></summary>

Requires macOS 15.0+, Xcode Command Line Tools, and Homebrew Qt6 (`brew install qtbase pkgconf`). The built `dist/Clackety.app` bundles Qt6 frameworks and requires no external Qt6 installation to run.

```bash
make app       # Build, bundle Qt6 via macdeployqt, and sign dist/Clackety.app
make install   # Copy into /Applications/Clackety.app
make run       # Build and launch dist/Clackety.app
make test      # Run C11 core & engine tests
```

#### Persistent Input Monitoring Signature

Create a trusted local self-signed code-signing certificate once so macOS preserves your **Input Monitoring** grant across rebuilds:

```bash
make setup-signing
make install
```

`scripts/build-app.sh` automatically signs with **Clackety Local Dev** once it exists in your login keychain (or pass `CODESIGN_IDENTITY="Apple Development: …" make app`).

</details>

<details>
<summary><strong>Build from source on Linux (CachyOS / Omarchy / Arch) & CLI</strong></summary>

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

CLI commands:

```bash
clackety-gui                       # open shared Qt6 GUI & KDE system tray
clackety status                    # show active pack, backend, keyboards
clackety menu                      # interactive Walker / fzf pack switcher
clackety set cherry-mx-blue        # switch pack directly
clackety toggle                    # mute / unmute
clackety volume +5                 # adjust volume (or active sink target when constant-volume is on)
clackety constant-volume on        # keep loudness flat when system volume changes (PipeWire)
clackety sink-volume default 40    # set per-output target volume (0-100 or clear)
clackety trigger 97 down           # play a keystroke respecting mute/modifiers (or: clacketyd --trigger 97 down)
clackety suppress 250              # transiently suppress global input for 250 ms (or: clacketyd --suppress 250)
clackety import ~/Downloads/x.zip  # import any Mechvibes v1/v2 pack
clackety test                      # play typing preview
```

Optional Omarchy snippets live in [packaging/linux/hyprland.conf](packaging/linux/hyprland.conf) and [packaging/linux/waybar-module.jsonc](packaging/linux/waybar-module.jsonc).

</details>

## 📄 License

Clackety's source code is licensed under the GNU General Public License, version 2.0 or (at your option) any later version (`GPL-2.0-or-later`; see [LICENSE](LICENSE)). Bundled third-party soundpack assets remain under their original licenses as documented in [Resources/Sounds/LICENSES.md](Resources/Sounds/LICENSES.md) (`GPL-2.0` for IBM Model M, [`CC BY 4.0`](https://creativecommons.org/licenses/by/4.0/) for the 10 Mechvibes packs — keyboard sounds from [Mechvibes](https://mechvibes.com) — and [`CC0 1.0`](https://creativecommons.org/publicdomain/zero/1.0/) for Kailh Box Jade). Qt6 is dynamically linked under the `LGPL-3.0`.
