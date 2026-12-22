#!/usr/bin/env python3
"""
Builds Clackety's bundled 48 kHz 16-bit mono PCM soundpacks (audio.wav + pack.json)
from real recorded hardware sources:
  - zevv/bucklespring (GPL-2.0): IBM Model M Space Saver (104-key press + release WAVs)
  - hainguyents13/mechvibes (CC BY 4.0): Cherry MX Blue/Brown/Black/Red (PBT & ABS),
    Topre Purple Hybrid PBT, EG Crystal Purple, and EG Oreo (104-key recordings)
  - freesound.org/people/el_boss/sounds/643558/ (CC0 1.0): Kailh Box Jade (17 isolated
    press + release strokes mapped across all keys)

Usage:
  python3 scripts/build-soundpacks.py <sources-dir> [output-dir]
"""

import json
import math
import os
import statistics
import struct
import subprocess
import sys
import wave

SR = 48000

# Linux evdev scancode (hex, used by bucklespring) -> W3C KeyboardEvent.code
EVDEV_TO_CODE = {
    0x01: "Escape",
    0x02: "Digit1", 0x03: "Digit2", 0x04: "Digit3", 0x05: "Digit4", 0x06: "Digit5",
    0x07: "Digit6", 0x08: "Digit7", 0x09: "Digit8", 0x0A: "Digit9", 0x0B: "Digit0",
    0x0C: "Minus", 0x0D: "Equal", 0x0E: "Backspace",
    0x0F: "Tab",
    0x10: "KeyQ", 0x11: "KeyW", 0x12: "KeyE", 0x13: "KeyR", 0x14: "KeyT",
    0x15: "KeyY", 0x16: "KeyU", 0x17: "KeyI", 0x18: "KeyO", 0x19: "KeyP",
    0x1A: "BracketLeft", 0x1B: "BracketRight", 0x1C: "Enter",
    0x1D: "ControlLeft",
    0x1E: "KeyA", 0x1F: "KeyS", 0x20: "KeyD", 0x21: "KeyF", 0x22: "KeyG",
    0x23: "KeyH", 0x24: "KeyJ", 0x25: "KeyK", 0x26: "KeyL",
    0x27: "Semicolon", 0x28: "Quote", 0x29: "Backquote",
    0x2A: "ShiftLeft", 0x2B: "Backslash",
    0x2C: "KeyZ", 0x2D: "KeyX", 0x2E: "KeyC", 0x2F: "KeyV", 0x30: "KeyB",
    0x31: "KeyN", 0x32: "KeyM", 0x33: "Comma", 0x34: "Period", 0x35: "Slash",
    0x36: "ShiftRight",
    0x37: "NumpadMultiply",
    0x38: "AltLeft",
    0x39: "Space",
    0x3A: "CapsLock",
    0x3B: "F1", 0x3C: "F2", 0x3D: "F3", 0x3E: "F4", 0x3F: "F5",
    0x40: "F6", 0x41: "F7", 0x42: "F8", 0x43: "F9", 0x44: "F10",
    0x45: "NumLock", 0x46: "ScrollLock",
    0x47: "Numpad7", 0x48: "Numpad8", 0x49: "Numpad9", 0x4A: "NumpadSubtract",
    0x4B: "Numpad4", 0x4C: "Numpad5", 0x4D: "Numpad6", 0x4E: "NumpadAdd",
    0x4F: "Numpad1", 0x50: "Numpad2", 0x51: "Numpad3",
    0x52: "Numpad0", 0x53: "NumpadDecimal",
    0x56: "IntlBackslash",
    0x57: "F11", 0x58: "F12",
    0x60: "NumpadEnter",
    0x61: "ControlRight",
    0x62: "NumpadDivide",
    0x63: "PrintScreen",
    0x64: "AltRight",
    0x66: "Home", 0x67: "ArrowUp", 0x68: "PageUp",
    0x69: "ArrowLeft", 0x6A: "ArrowRight",
    0x6B: "End", 0x6C: "ArrowDown", 0x6D: "PageDown",
    0x6E: "Insert", 0x6F: "Delete",
    0x7D: "MetaLeft",
}

ALPHA_CODES = {f"Key{chr(c)}" for c in range(ord("A"), ord("Z") + 1)}


def load_mono_48k(path: str) -> list:
    """Decode audio to mono float32 at 48 kHz using exact 0.5*(L+R) for stereo (no +3dB boost)."""
    probe = subprocess.run(
        ["ffprobe", "-v", "error", "-select_streams", "a:0",
         "-show_entries", "stream=channels", "-of", "default=nw=1:nk=1", path],
        capture_output=True, text=True, check=True,
    )
    ch = int(probe.stdout.strip() or "1")
    af = "highpass=f=30"
    if ch >= 2:
        af = "pan=mono|c0=0.5*c0+0.5*c1,highpass=f=30"
    p = subprocess.run(
        ["ffmpeg", "-v", "error", "-i", path, "-af", af,
         "-ar", str(SR), "-f", "f32le", "-"],
        capture_output=True, check=True,
    )
    return list(struct.unpack(f"<{len(p.stdout) // 4}f", p.stdout))


def peak(s: list) -> float:
    return max((abs(x) for x in s), default=0.0)


def rms(s: list) -> float:
    if not s:
        return 0.0
    return math.sqrt(sum(x * x for x in s) / len(s))


def clean_slice(
    s: list,
    lead_thresh_ratio: float = 0.18,
    lead_thresh_abs: float = 0.008,
    pre_ms: float = 0.35,
    max_lookback_ms: float = 2.5,
    tail_db: float = -50.0,
    min_dur_ms: float = 18.0,
    max_dur_ms: float = 280.0,
    fade_in_ms: float = 0.20,
    fade_out_ms: float = 12.0,
) -> list:
    """Trim leading pre-travel/silence tightly to the real click onset, remove DC offset, and fade cleanly."""
    if not s:
        return []
    pk = peak(s)
    if pk < 1e-4:
        return []

    # Find the first real transient (>= 18% of peak) so 15-40 ms of pre-travel finger brush
    # or room wobble never delays playback, then step back slightly to the rising edge.
    strong_th = max(pk * lead_thresh_ratio, min(lead_thresh_abs, pk * 0.25))
    strong_idx = next((i for i, x in enumerate(s) if abs(x) >= strong_th), 0)
    edge_th = pk * 0.045
    min_back = max(0, strong_idx - int(max_lookback_ms * 0.001 * SR))
    onset = strong_idx
    while onset > min_back and abs(s[onset - 1]) >= edge_th:
        onset -= 1
    start = max(0, onset - int(pre_ms * 0.001 * SR))
    out = s[start:]

    # Cap maximum duration.
    max_len = int(max_dur_ms * 0.001 * SR)
    if len(out) > max_len:
        out = out[:max_len]

    # Trim trailing dead silence (keep natural decay down to tail_db below peak + 10ms margin).
    tail_th = pk * (10.0 ** (tail_db / 20.0))
    min_len = min(len(out), int(min_dur_ms * 0.001 * SR))
    last = len(out) - 1
    while last > min_len and abs(out[last]) < tail_th:
        last -= 1
    end = min(len(out), last + int(0.010 * SR))
    out = list(out[:end])

    if len(out) < 64:
        return []

    # Remove residual DC offset.
    mean = sum(out) / len(out)
    if abs(mean) > 1e-6:
        out = [x - mean for x in out]

    # Smooth raised-cosine fade-in and fade-out (never alters the main transient).
    fi = min(len(out) // 4, max(4, int(fade_in_ms * 0.001 * SR)))
    for i in range(fi):
        out[i] *= 0.5 * (1.0 - math.cos(math.pi * i / fi))

    fo = min(len(out) // 2, max(16, int(fade_out_ms * 0.001 * SR)))
    for i in range(fo):
        out[-1 - i] *= 0.5 * (1.0 - math.cos(math.pi * i / fo))

    out[0] = 0.0
    out[-1] = 0.0
    return out


def split_mechvibes_stroke(seg: list, noise_floor: float):
    """Split a single Mechvibes key recording (down ... quiet gap ... up) into (down, up).

    Waits at least 48 ms after the initial onset so a Cherry MX Blue click-jacket snap
    and its bottom-out clack (typically 5-25 ms apart) are never separated.
    """
    n = len(seg)
    pk = peak(seg)
    if n < int(0.070 * SR) or pk < 1e-3:
        return clean_slice(seg, lead_thresh_abs=max(0.003, noise_floor * 3.5)), None

    hop = int(0.002 * SR)  # 2 ms bins
    bins = [max((abs(x) for x in seg[i:i + hop]), default=0.0) for i in range(0, n, hop)]
    onset_th = max(pk * 0.06, noise_floor * 4.0)
    first_bin = next((i for i, b in enumerate(bins) if b >= onset_th), 0)

    # First transient (including click + bottom-out) settles within ~45 ms.
    p1_end = min(len(bins), first_bin + 22)
    p1_bin = max(range(first_bin, p1_end), key=lambda i: bins[i])
    p1_val = bins[p1_bin]

    # Search for a quiet valley starting at least 48 ms after first onset and 32 ms after p1.
    search_start = max(first_bin + 24, p1_bin + 16)
    best_up = None
    if search_start < len(bins) - 4:
        min_val = 1e9
        min_idx = search_start
        for i in range(search_start, len(bins)):
            b = bins[i]
            if b < min_val:
                min_val = b
                min_idx = i
            up_thresh = max(pk * 0.032, noise_floor * 5.0, min_val * 3.6)
            if i > min_idx and b >= up_thresh and min_val < max(p1_val * 0.18, noise_floor * 3.0):
                best_up = (min_idx, i)
                break

    lead_abs = max(0.0025, noise_floor * 3.2)
    if best_up is None:
        return clean_slice(seg, lead_thresh_abs=lead_abs, fade_out_ms=14.0), None

    valley_bin, up_bin = best_up
    # Place split right before the upstroke onset, inside the quiet valley.
    split_bin = max(valley_bin, up_bin - 2)
    split_sample = split_bin * hop
    down = clean_slice(seg[:split_sample], lead_thresh_abs=lead_abs, fade_out_ms=8.0)
    up = clean_slice(seg[split_sample:], lead_thresh_ratio=0.18, lead_thresh_abs=lead_abs, fade_out_ms=12.0)
    if len(up) < int(0.012 * SR) or peak(up) < max(pk * 0.025, noise_floor * 4.0):
        up = None
    return down, up


def estimate_noise_floor(full: list) -> float:
    """Estimate background recording noise floor from the 15th percentile of 20 ms peak bins."""
    hop = int(0.020 * SR)
    vals = sorted(max((abs(x) for x in full[i:i + hop]), default=0.0) for i in range(0, len(full) - hop, hop))
    if not vals:
        return 0.001
    return max(0.0005, vals[int(len(vals) * 0.15)])


def normalize_and_write_pack(out_dir: str, meta: dict, entries: dict, target_alpha_rms: float = 0.095, max_peak: float = 0.88):
    """
    `entries`: dict[code -> (down_samples, up_samples_or_None)]
    Normalizes the pack cleanly using the median active-window (first 35 ms) RMS of alpha
    downstrokes so all packs sound evenly balanced, while gently taming extreme single-key
    outliers (> 2.3x median peak) so Space/Enter stay punchy without blasting or clipping.
    Deduplicates identical slices in audio.wav.
    """
    os.makedirs(out_dir, exist_ok=True)

    # Measure alpha downstroke loudness (first 35 ms RMS and peak).
    win = int(0.035 * SR)
    alpha_rms = [rms(d[:win]) for k, (d, _) in entries.items() if k in ALPHA_CODES and d]
    alpha_pks = [peak(d) for k, (d, _) in entries.items() if k in ALPHA_CODES and d]
    med_rms = statistics.median(alpha_rms) if alpha_rms else 0.05
    med_pk = statistics.median(alpha_pks) if alpha_pks else 0.5

    # Compute uniform pack gain, keeping typical alpha peaks comfortably below max_peak.
    pack_gain = target_alpha_rms / max(med_rms, 1e-5)
    if med_pk * pack_gain > 0.62:
        pack_gain = 0.62 / med_pk

    # Softly tame extreme per-key outliers (preserving natural down/up ratio per key).
    scaled = {}
    for code, (d, u) in sorted(entries.items()):
        if not d:
            continue
        k_pk = max(peak(d), peak(u) if u else 0.0) * pack_gain
        key_gain = pack_gain
        # Gently lift unusually whisper-quiet keys in uneven recordings (like 0.20 vs 0.60).
        if code in ALPHA_CODES or code in ("Enter", "Backspace", "Tab", "ShiftLeft", "ShiftRight"):
            d_pk = peak(d)
            if 0 < d_pk < med_pk * 0.42:
                key_gain *= min(1.85, (med_pk * 0.48) / d_pk)
                k_pk = max(peak(d), peak(u) if u else 0.0) * key_gain
        if k_pk > max_peak:
            key_gain *= max_peak / k_pk

        sd = [x * key_gain for x in d]
        su = [x * key_gain for x in u] if u else None
        scaled[code] = (sd, su)

    # Pack into a single contiguous 16-bit mono PCM WAV with 32-sample zero padding between slices.
    pcm = []
    cache = {}
    keys_json = {}
    pad = [0] * 32

    def store(samples: list):
        q = tuple(int(max(-32767, min(32767, round(x * 32767.0)))) for x in samples)
        h = (len(q), q[:16], q[len(q)//2:len(q)//2+16], q[-16:])
        if h in cache and cache[h][2] == q:
            return [cache[h][0], cache[h][1]]
        offset = len(pcm)
        pcm.extend(q)
        pcm.extend(pad)
        cache[h] = (offset, len(q), q)
        return [offset, len(q)]

    up_count = 0
    for code, (sd, su) in sorted(scaled.items()):
        item = {"down": store(sd)}
        if su:
            item["up"] = store(su)
            up_count += 1
        keys_json[code] = item

    wav_path = os.path.join(out_dir, "audio.wav")
    with wave.open(wav_path, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(SR)
        w.writeframes(struct.pack(f"<{len(pcm)}h", *pcm))

    pack_json = dict(meta)
    pack_json["formatVersion"] = 1
    pack_json["audioFile"] = "audio.wav"
    pack_json["sampleRate"] = SR
    pack_json["keys"] = keys_json

    with open(os.path.join(out_dir, "pack.json"), "w", encoding="utf-8") as f:
        json.dump(pack_json, f, indent=2, sort_keys=False)
        f.write("\n")

    size_kb = os.path.getsize(wav_path) / 1024.0
    print(f"  {meta['id']:20s} keys={len(keys_json):3d} ups={up_count:3d} unique={len(cache):3d} dur={len(pcm)/SR:5.1f}s size={size_kb:6.0f} KB gain={pack_gain:.2f}")


def build_bucklespring(src_dir: str, out_dir: str):
    wav_dir = os.path.join(src_dir, "bucklespring", "wav")
    entries = {}
    for sc, code in sorted(EVDEV_TO_CODE.items()):
        dp = os.path.join(wav_dir, f"{sc:02x}-1.wav")
        up = os.path.join(wav_dir, f"{sc:02x}-0.wav")
        if not os.path.exists(dp):
            continue
        d = clean_slice(load_mono_48k(dp), lead_thresh_ratio=0.16, lead_thresh_abs=0.006,
                        pre_ms=0.30, tail_db=-52.0, max_dur_ms=260.0, fade_in_ms=0.20, fade_out_ms=22.0)
        u = None
        if os.path.exists(up):
            u = clean_slice(load_mono_48k(up), lead_thresh_ratio=0.16, lead_thresh_abs=0.006,
                            pre_ms=0.30, tail_db=-50.0, max_dur_ms=210.0, fade_in_ms=0.20, fade_out_ms=20.0)
        if d:
            entries[code] = (d, u)
    # Map MetaRight (Right Cmd) to AltRight if not sampled separately on vintage Model M.
    if "MetaRight" not in entries and "AltRight" in entries:
        entries["MetaRight"] = entries["AltRight"]
    if "MetaLeft" not in entries and "AltLeft" in entries:
        entries["MetaLeft"] = entries["AltLeft"]

    meta = {
        "id": "ibm-model-m",
        "order": 10,
        "name": "IBM Model M",
        "shortName": "Model M",
        "subtitle": "Buckling Spring · 70g",
        "year": "1986",
        "badge": "Classic",
        "summary": "Real per-key IBM Model M Space Saver recording—crisp snap, PBT clack, and real spring ping.",
        "stemStyle": "bucklingSpring",
        "accentRGB": [0.23, 0.44, 0.67],
        "housingRGB": [0.84, 0.81, 0.74],
        "isRetroIBM": True,
        "author": "Ico Doornekamp (bucklespring)",
        "license": "GPL-2.0",
        "sourceURL": "https://github.com/zevv/bucklespring",
    }
    normalize_and_write_pack(os.path.join(out_dir, "ibm-model-m"), meta, entries, target_alpha_rms=0.092)


def build_mechvibes(src_dir: str, out_dir: str, folder: str, meta: dict, target_rms: float = 0.088):
    pack_dir = os.path.join(src_dir, "mechvibes", folder)
    cfg = json.load(open(os.path.join(pack_dir, "config.json"), encoding="utf-8"))
    full = load_mono_48k(os.path.join(pack_dir, cfg["audio_file"]))
    nf = estimate_noise_floor(full)

    # Sort unique segment start times so we can safely allow a tiny tail lookahead without crossing into the next key.
    defs = cfg["definitions"]
    all_starts = sorted({v["timing"][0][0] for v in defs.values() if v.get("timing")})

    entries = {}
    for code, v in defs.items():
        tm = v.get("timing")
        if not tm:
            continue
        t0 = tm[0][0]
        t1 = tm[-1][1]
        # Allow up to +35 ms of natural tail if the next recorded key hasn't started yet.
        next_starts = [s for s in all_starts if s > t0 + 10.0]
        limit_ms = (next_starts[0] - 15.0) if next_starts else (len(full) * 1000.0 / SR)
        end_ms = min(t1 + 35.0, max(t1, limit_ms))
        s0 = max(0, int(t0 * SR / 1000.0))
        s1 = min(len(full), int(end_ms * SR / 1000.0))
        if s1 - s0 < 256:
            continue
        d, u = split_mechvibes_stroke(full[s0:s1], nf)
        if d:
            entries[code] = (d, u)

    normalize_and_write_pack(os.path.join(out_dir, meta["id"]), meta, entries, target_alpha_rms=target_rms)


def build_kailh_box_jade(src_dir: str, out_dir: str):
    """Build Kailh Box Jade pack from el_boss's CC0 1.0 Freesound recording (#643558).

    Extracts 17 cleanly separated (down, up) click-bar stroke pairs (preserving each
    switch's click + bottom-out downstroke and return click upstroke), routing the 3
    deepest hits to large stabilized keys and interleaving the remaining 14 across
    alphas, digits, punctuation, and modifiers so adjacent QWERTY keys differ.
    """
    candidates = [
        os.path.join(src_dir, "freesound", "643558-kailh-box-jade.wav"),
        os.path.join(src_dir, "freesound", "643558.wav"),
        os.path.join(src_dir, "freesound", "643558-kailh-box-jade-hq.mp3"),
    ]
    src_path = next((p for p in candidates if os.path.exists(p)), None)
    if not src_path:
        print("  [skip] kailh-box-jade (freesound/643558* not found)")
        return
    full = load_mono_48k(src_path)

    # Verified (down_start_ms, down_end_ms, up_start_ms, up_end_ms) windows in #643558.
    windows = [
        (248, 340, 404, 470),
        (904, 1000, 1158, 1220),
        (1722, 1815, 1912, 1982),
        (2434, 2525, 2642, 2705),
        (4716, 4796, 4824, 4885),
        (4906, 4988, 5032, 5094),
        (5270, 5355, 5390, 5444),
        (5448, 5518, 5542, 5602),
        (5644, 5732, 5762, 5824),
        (5832, 5922, 5962, 6024),
        (6062, 6132, 6150, 6225),
        (7254, 7340, 7370, 7430),
        (7464, 7560, 7582, 7640),
        (7646, 7732, 7762, 7832),
        (9098, 9180, 9210, 9272),
        (9282, 9372, 9394, 9458),
        (9662, 9758, 9784, 9855),
    ]

    def sl(a_ms: float, b_ms: float) -> list:
        return full[int(a_ms * SR / 1000.0):int(b_ms * SR / 1000.0)]

    def low_ratio(samples: list) -> float:
        y = le = te = 0.0
        for v in samples:
            y += 0.18 * (v - y)
            le += y * y
            te += v * v
        return le / max(te, 1e-12)

    pairs = []
    for da, db, ua, ub in windows:
        d = clean_slice(sl(da, db), lead_thresh_ratio=0.14, lead_thresh_abs=0.005,
                        pre_ms=0.25, tail_db=-48.0, max_dur_ms=95.0, fade_in_ms=0.15, fade_out_ms=12.0)
        u = clean_slice(sl(ua, ub), lead_thresh_ratio=0.14, lead_thresh_abs=0.005,
                        pre_ms=0.25, tail_db=-48.0, max_dur_ms=70.0, fade_in_ms=0.15, fade_out_ms=12.0)
        if d:
            pairs.append((low_ratio(d), d, u))

    # Deepest 3 hits -> Space / Enter / Backspace / Shift / CapsLock / Tab.
    pairs.sort(key=lambda item: item[0], reverse=True)
    deep = [(d, u) for _, d, u in pairs[:3]]
    regular = [(d, u) for _, d, u in pairs[3:]]

    entries = {
        "Space": deep[0],
        "Enter": deep[1],
        "NumpadEnter": deep[1],
        "Backspace": deep[2],
        "ShiftLeft": deep[1],
        "ShiftRight": deep[2],
        "CapsLock": deep[0],
        "Tab": deep[2],
    }

    # Standard 104-key W3C codes in QWERTY-interleaved order so neighboring keys differ.
    all_codes = [
        "KeyQ", "KeyW", "KeyE", "KeyR", "KeyT", "KeyY", "KeyU", "KeyI", "KeyO", "KeyP",
        "KeyA", "KeyS", "KeyD", "KeyF", "KeyG", "KeyH", "KeyJ", "KeyK", "KeyL",
        "KeyZ", "KeyX", "KeyC", "KeyV", "KeyB", "KeyN", "KeyM",
        "Digit1", "Digit2", "Digit3", "Digit4", "Digit5", "Digit6", "Digit7", "Digit8", "Digit9", "Digit0",
        "Minus", "Equal", "BracketLeft", "BracketRight", "Backslash", "Semicolon", "Quote",
        "Backquote", "Comma", "Period", "Slash", "IntlBackslash",
        "Escape", "F1", "F2", "F3", "F4", "F5", "F6", "F7", "F8", "F9", "F10", "F11", "F12",
        "PrintScreen", "ScrollLock", "Pause", "Insert", "Home", "PageUp", "Delete", "End", "PageDown",
        "ArrowUp", "ArrowLeft", "ArrowDown", "ArrowRight",
        "ControlLeft", "ControlRight", "AltLeft", "AltRight", "MetaLeft", "MetaRight", "ContextMenu",
        "NumLock", "NumpadDivide", "NumpadMultiply", "NumpadSubtract", "NumpadAdd", "NumpadDecimal",
        "Numpad0", "Numpad1", "Numpad2", "Numpad3", "Numpad4", "Numpad5", "Numpad6", "Numpad7", "Numpad8", "Numpad9",
    ]
    for idx, code in enumerate(all_codes):
        entries[code] = regular[(idx * 5) % len(regular)]

    meta = {
        "id": "kailh-box-jade",
        "order": 15,
        "name": "Kailh Box Jade",
        "shortName": "Box Jade",
        "subtitle": "Click Bar · Crisp",
        "year": "BOX",
        "badge": "Clicky",
        "summary": "Real Kailh Box Jade recording by el_boss (Freesound CC0 1.0)—sharp thick click-bar snap on press and release.",
        "stemStyle": "box",
        "accentRGB": [0.16, 0.72, 0.56],
        "housingRGB": [0.88, 0.91, 0.89],
        "isRetroIBM": False,
        "author": "el_boss (Freesound)",
        "license": "CC0-1.0",
        "sourceURL": "https://freesound.org/people/el_boss/sounds/643558/",
    }
    normalize_and_write_pack(os.path.join(out_dir, meta["id"]), meta, entries, target_alpha_rms=0.072)


def main():
    if len(sys.argv) < 2:
        print(__doc__, file=sys.stderr)
        sys.exit(2)
    src_dir = sys.argv[1]
    out_dir = sys.argv[2] if len(sys.argv) > 2 else "Resources/Sounds"
    os.makedirs(out_dir, exist_ok=True)

    print(f"Building real-recorded soundpacks into {out_dir}...")
    if os.path.isdir(os.path.join(src_dir, "bucklespring", "wav")):
        build_bucklespring(src_dir, out_dir)
    else:
        print("  [skip] ibm-model-m (bucklespring/wav not found)")

    build_kailh_box_jade(src_dir, out_dir)

    mv_packs = [
        ("cherrymx-blue-pbt", 0.088, {
            "id": "cherry-mx-blue",
            "order": 20,
            "name": "Cherry MX Blue",
            "shortName": "MX Blue PBT",
            "subtitle": "Clicky · PBT Caps",
            "year": "PBT",
            "badge": "Clicky",
            "summary": "Real per-key recording of Cherry MX Blue switches under thick PBT keycaps—crisp, full-bodied click-clack.",
            "stemStyle": "cherryMX",
            "accentRGB": [0.09, 0.58, 0.90],
            "housingRGB": [0.20, 0.21, 0.23],
            "isRetroIBM": False,
            "author": "Hai Nguyen (Mechvibes)",
            "license": "CC-BY-4.0",
            "sourceURL": "https://github.com/hainguyents13/mechvibes",
        }),
        ("cherrymx-blue-abs", 0.086, {
            "id": "cherry-mx-blue-abs",
            "order": 30,
            "name": "MX Blue (ABS)",
            "shortName": "MX Blue ABS",
            "subtitle": "Clicky · ABS Caps",
            "year": "ABS",
            "badge": "Bright",
            "summary": "Real per-key recording of Cherry MX Blue switches with lighter ABS keycaps for a sharper, brighter snap.",
            "stemStyle": "cherryMX",
            "accentRGB": [0.16, 0.68, 0.96],
            "housingRGB": [0.26, 0.27, 0.30],
            "isRetroIBM": False,
            "author": "Hai Nguyen (Mechvibes)",
            "license": "CC-BY-4.0",
            "sourceURL": "https://github.com/hainguyents13/mechvibes",
        }),
        ("cherrymx-brown-pbt", 0.078, {
            "id": "cherry-mx-brown",
            "order": 40,
            "name": "Cherry MX Brown",
            "shortName": "MX Brown",
            "subtitle": "Tactile · PBT Caps",
            "year": "PBT",
            "badge": "Tactile",
            "summary": "Real per-key recording of Cherry MX Brown tactile switches with PBT keycaps—warm, crisp, no click jacket.",
            "stemStyle": "cherryMX",
            "accentRGB": [0.58, 0.36, 0.22],
            "housingRGB": [0.20, 0.21, 0.23],
            "isRetroIBM": False,
            "author": "Hai Nguyen (Mechvibes)",
            "license": "CC-BY-4.0",
            "sourceURL": "https://github.com/hainguyents13/mechvibes",
        }),
        ("cherrymx-black-pbt", 0.080, {
            "id": "cherry-mx-black",
            "order": 50,
            "name": "Cherry MX Black",
            "shortName": "MX Black",
            "subtitle": "Heavy Linear · PBT",
            "year": "PBT",
            "badge": "Linear",
            "summary": "Real per-key recording of classic heavy Cherry MX Black linear switches with a deep, clean PBT bottom-out.",
            "stemStyle": "cherryMX",
            "accentRGB": [0.46, 0.49, 0.54],
            "housingRGB": [0.18, 0.19, 0.21],
            "isRetroIBM": False,
            "author": "Hai Nguyen (Mechvibes)",
            "license": "CC-BY-4.0",
            "sourceURL": "https://github.com/hainguyents13/mechvibes",
        }),
        ("cherrymx-red-abs", 0.078, {
            "id": "cherry-mx-red",
            "order": 60,
            "name": "Cherry MX Red",
            "shortName": "MX Red",
            "subtitle": "Light Linear · ABS",
            "year": "ABS",
            "badge": "Smooth",
            "summary": "Real per-key recording of light, smooth Cherry MX Red linear switches with crisp ABS keycaps.",
            "stemStyle": "cherryMX",
            "accentRGB": [0.86, 0.24, 0.24],
            "housingRGB": [0.20, 0.21, 0.23],
            "isRetroIBM": False,
            "author": "Hai Nguyen (Mechvibes)",
            "license": "CC-BY-4.0",
            "sourceURL": "https://github.com/hainguyents13/mechvibes",
        }),
        ("topre-purple-hybrid-pbt", 0.084, {
            "id": "topre-pbt",
            "order": 70,
            "name": "Topre Hybrid",
            "shortName": "Topre",
            "subtitle": "Electro-Cap · PBT",
            "year": "EC",
            "badge": "Thock",
            "summary": "Real per-key Topre electro-capacitive recording with PBT caps—deep, rounded thock.",
            "stemStyle": "topre",
            "accentRGB": [0.56, 0.36, 0.82],
            "housingRGB": [0.22, 0.22, 0.25],
            "isRetroIBM": False,
            "author": "Hai Nguyen (Mechvibes)",
            "license": "CC-BY-4.0",
            "sourceURL": "https://github.com/hainguyents13/mechvibes",
        }),
        ("eg-crystal-purple", 0.082, {
            "id": "eg-crystal-purple",
            "order": 75,
            "name": "EG Crystal Purple",
            "shortName": "Crystal Purple",
            "subtitle": "Tactile · Everglide",
            "year": "EG",
            "badge": "Snappy",
            "summary": "Real per-key recording of Everglide Crystal Purple tactile switches—clean, lively snap.",
            "stemStyle": "cherryMX",
            "accentRGB": [0.62, 0.36, 0.88],
            "housingRGB": [0.82, 0.80, 0.88],
            "isRetroIBM": False,
            "author": "Hai Nguyen (Mechvibes)",
            "license": "CC-BY-4.0",
            "sourceURL": "https://github.com/hainguyents13/mechvibes",
        }),
        ("eg-oreo", 0.082, {
            "id": "eg-oreo",
            "order": 80,
            "name": "EG Oreo",
            "shortName": "EG Oreo",
            "subtitle": "Tactile · Everglide",
            "year": "EG",
            "badge": "Poppy",
            "summary": "Real per-key recording of Everglide Oreo tactile switches—rounded, poppy acoustic profile.",
            "stemStyle": "cherryMX",
            "accentRGB": [0.90, 0.90, 0.92],
            "housingRGB": [0.16, 0.16, 0.18],
            "isRetroIBM": False,
            "author": "Hai Nguyen (Mechvibes)",
            "license": "CC-BY-4.0",
            "sourceURL": "https://github.com/hainguyents13/mechvibes",
        }),
        ("cherrymx-brown-abs", 0.078, {
            "id": "cherry-mx-brown-abs",
            "order": 85,
            "name": "MX Brown (ABS)",
            "shortName": "MX Brown ABS",
            "subtitle": "Tactile · ABS Caps",
            "year": "ABS",
            "badge": "Crisp",
            "summary": "Real per-key recording of Cherry MX Brown tactile switches with ABS keycaps—lighter, slightly brighter clack.",
            "stemStyle": "cherryMX",
            "accentRGB": [0.66, 0.43, 0.27],
            "housingRGB": [0.25, 0.26, 0.29],
            "isRetroIBM": False,
            "author": "Hai Nguyen (Mechvibes)",
            "license": "CC-BY-4.0",
            "sourceURL": "https://github.com/hainguyents13/mechvibes",
        }),
        ("cherrymx-black-abs", 0.080, {
            "id": "cherry-mx-black-abs",
            "order": 90,
            "name": "MX Black (ABS)",
            "shortName": "MX Black ABS",
            "subtitle": "Heavy Linear · ABS",
            "year": "ABS",
            "badge": "Deep",
            "summary": "Real per-key recording of heavy Cherry MX Black linear switches with ABS keycaps—punchy, crisp bottom-out.",
            "stemStyle": "cherryMX",
            "accentRGB": [0.54, 0.57, 0.62],
            "housingRGB": [0.24, 0.25, 0.28],
            "isRetroIBM": False,
            "author": "Hai Nguyen (Mechvibes)",
            "license": "CC-BY-4.0",
            "sourceURL": "https://github.com/hainguyents13/mechvibes",
        }),
    ]

    for folder, trms, meta in mv_packs:
        if os.path.isdir(os.path.join(src_dir, "mechvibes", folder)):
            build_mechvibes(src_dir, out_dir, folder, meta, target_rms=trms)
        else:
            print(f"  [skip] {meta['id']} (mechvibes/{folder} not found)")

    print("Done.")


if __name__ == "__main__":
    main()
