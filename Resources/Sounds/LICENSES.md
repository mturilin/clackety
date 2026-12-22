# Bundled Soundpack Licenses & Attribution

All bundled soundpacks in `Resources/Sounds/` are derived from real mechanical keyboard
recordings and modified (trimmed to onset, split into press/release, resampled to 48 kHz
16-bit mono PCM, and loudness-normalized) using `scripts/build-soundpacks.py`:

| Pack | Source | Author | License | Modified |
| --- | --- | --- | --- | --- |
| `ibm-model-m` | https://github.com/zevv/bucklespring | Ico Doornekamp | GPL-2.0 | 2026-12-15 |
| `kailh-box-jade` | https://freesound.org/people/el_boss/sounds/643558/ | el_boss | CC0-1.0 | 2026-12-22 |
| `cherry-mx-blue` | https://github.com/hainguyents13/mechvibes/tree/main/soundpacks/keyboard/cherrymx-blue-pbt | Hai Nguyen (Mechvibes) | CC-BY-4.0 | 2026-12-15 |
| `cherry-mx-blue-abs` | https://github.com/hainguyents13/mechvibes/tree/main/soundpacks/keyboard/cherrymx-blue-abs | Hai Nguyen (Mechvibes) | CC-BY-4.0 | 2026-12-15 |
| `cherry-mx-brown` | https://github.com/hainguyents13/mechvibes/tree/main/soundpacks/keyboard/cherrymx-brown-pbt | Hai Nguyen (Mechvibes) | CC-BY-4.0 | 2026-12-15 |
| `cherry-mx-brown-abs` | https://github.com/hainguyents13/mechvibes/tree/main/soundpacks/keyboard/cherrymx-brown-abs | Hai Nguyen (Mechvibes) | CC-BY-4.0 | 2026-12-22 |
| `cherry-mx-black` | https://github.com/hainguyents13/mechvibes/tree/main/soundpacks/keyboard/cherrymx-black-pbt | Hai Nguyen (Mechvibes) | CC-BY-4.0 | 2026-12-15 |
| `cherry-mx-black-abs` | https://github.com/hainguyents13/mechvibes/tree/main/soundpacks/keyboard/cherrymx-black-abs | Hai Nguyen (Mechvibes) | CC-BY-4.0 | 2026-12-22 |
| `cherry-mx-red` | https://github.com/hainguyents13/mechvibes/tree/main/soundpacks/keyboard/cherrymx-red-abs | Hai Nguyen (Mechvibes) | CC-BY-4.0 | 2026-12-15 |
| `topre-pbt` | https://github.com/hainguyents13/mechvibes/tree/main/soundpacks/keyboard/topre-purple-hybrid-pbt | Hai Nguyen (Mechvibes) | CC-BY-4.0 | 2026-12-15 |
| `eg-crystal-purple` | https://github.com/hainguyents13/mechvibes/tree/main/soundpacks/keyboard/eg-crystal-purple | Hai Nguyen (Mechvibes) | CC-BY-4.0 | 2026-12-22 |
| `eg-oreo` | https://github.com/hainguyents13/mechvibes/tree/main/soundpacks/keyboard/eg-oreo | Hai Nguyen (Mechvibes) | CC-BY-4.0 | 2026-12-22 |

*(Note: User-imported community soundpacks live separately in `~/Library/Application Support/Clackety/Soundpacks/` on macOS or `~/.local/share/clackety/soundpacks/` on Linux, retain their own licenses, and are not redistributed with Clackety.)*

---

## Mechvibes Built-in Sound Packs (CC BY 4.0)

> Keyboard sounds from Mechvibes (https://mechvibes.com)

Copyright (c) Hai Nguyen. Licensed under the Creative Commons Attribution 4.0 International
License (CC BY 4.0): https://creativecommons.org/licenses/by/4.0/

**Source:** https://github.com/hainguyents13/mechvibes/tree/main/soundpacks

**Changes made (2026-12-15 & 2026-12-22):** Decoded from OGG, downmixed to mono (0.5 L + 0.5 R),
high-pass filtered at 30 Hz, split into separate key-down and key-up samples, trimmed to click
onset with short raised-cosine fades, resampled to 48 kHz 16-bit PCM, deduplicated, and
loudness-normalized across packs. No additional restrictions are applied beyond CC BY 4.0.

See `CC-BY-4.0.txt` for the verbatim upstream notice and full CC BY 4.0 legal code.

---

## bucklespring — IBM Model M (GNU General Public License v2.0)

Copyright (c) 2016 Ico Doornekamp. Licensed under the GNU General Public License v2.0.

**Source:** https://github.com/zevv/bucklespring

**Changes made (2026-12-15):** Downmixed to mono, high-pass filtered at 30 Hz, trimmed to click
onset with short raised-cosine fades, resampled to 48 kHz 16-bit PCM, packed into a single
contiguous WAV with `pack.json` offset index, and loudness-normalized.

See `ibm-model-m/LICENSE` for the full GPL-2.0 text.

---

## Kailh Box Jade (CC0 1.0 Universal — Public Domain Dedication)

Recorded by `el_boss` ("Kailh Box Jade Switches Sound"). Dedicated to the public domain under
CC0 1.0 Universal: https://creativecommons.org/publicdomain/zero/1.0/

**Source:** https://freesound.org/people/el_boss/sounds/643558/

**Changes made (2026-12-22):** Sourced from the public CC0 HQ MP3 preview, downmixed to mono,
high-pass filtered at 30 Hz, sliced into 17 distinct press/release stroke pairs (with the 3
deepest routed to large stabilized keys and the remaining 14 interleaved across all standard
keys), resampled to 48 kHz 16-bit PCM, deduplicated, and loudness-normalized.
