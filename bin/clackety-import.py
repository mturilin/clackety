#!/usr/bin/env python3
"""
Cross-platform Mechvibes v1/v2 soundpack importer for Clackety (macOS & Linux).
Converts a Mechvibes folder or .zip archive (or native Clackety pack) into a
low-latency 48 kHz 16-bit mono pack (pack.json + audio.wav).

Prints the imported pack ID to stdout on success.
"""

from __future__ import annotations

import json
import math
import os
import re
import shutil
import statistics
import struct
import subprocess
import sys
import tempfile
import uuid
import wave
import zipfile

SR = 48000

V1_TO_W3C = {
    1: "Escape", 2: "Digit1", 3: "Digit2", 4: "Digit3", 5: "Digit4", 6: "Digit5",
    7: "Digit6", 8: "Digit7", 9: "Digit8", 10: "Digit9", 11: "Digit0",
    12: "Minus", 13: "Equal", 14: "Backspace", 15: "Tab",
    16: "KeyQ", 17: "KeyW", 18: "KeyE", 19: "KeyR", 20: "KeyT",
    21: "KeyY", 22: "KeyU", 23: "KeyI", 24: "KeyO", 25: "KeyP",
    26: "BracketLeft", 27: "BracketRight", 28: "Enter", 29: "ControlLeft",
    30: "KeyA", 31: "KeyS", 32: "KeyD", 33: "KeyF", 34: "KeyG",
    35: "KeyH", 36: "KeyJ", 37: "KeyK", 38: "KeyL",
    39: "Semicolon", 40: "Quote", 41: "Backquote", 42: "ShiftLeft", 43: "Backslash",
    44: "KeyZ", 45: "KeyX", 46: "KeyC", 47: "KeyV", 48: "KeyB",
    49: "KeyN", 50: "KeyM", 51: "Comma", 52: "Period", 53: "Slash",
    54: "ShiftRight", 55: "NumpadMultiply", 56: "AltLeft", 57: "Space", 58: "CapsLock",
    59: "F1", 60: "F2", 61: "F3", 62: "F4", 63: "F5", 64: "F6",
    65: "F7", 66: "F8", 67: "F9", 68: "F10", 69: "NumLock",
    71: "Numpad7", 72: "Numpad8", 73: "Numpad9", 74: "NumpadSubtract",
    75: "Numpad4", 76: "Numpad5", 77: "Numpad6", 78: "NumpadAdd",
    79: "Numpad1", 80: "Numpad2", 81: "Numpad3", 82: "Numpad0", 83: "NumpadDecimal",
    87: "F11", 88: "F12",
    3612: "NumpadEnter", 3613: "ControlRight", 3637: "NumpadDivide",
    3640: "AltRight", 3655: "Home", 3657: "PageUp", 3663: "End",
    3665: "PageDown", 3666: "Insert", 3667: "Delete",
    3675: "MetaLeft", 3676: "MetaRight",
    57416: "ArrowUp", 57419: "ArrowLeft", 57421: "ArrowRight", 57424: "ArrowDown",
}


def slugify(s: str) -> str:
    out = re.sub(r"[^a-z0-9]+", "-", s.lower()).strip("-")
    return out or "pack"


def default_dest_root() -> str:
    if sys.platform == "darwin":
        return os.path.join(os.path.expanduser("~"), "Library", "Application Support", "Clackety", "Soundpacks")
    xdg_data = os.environ.get("XDG_DATA_HOME") or os.path.join(os.path.expanduser("~"), ".local", "share")
    return os.path.join(xdg_data, "clackety", "soundpacks")


def find_ffmpeg() -> str | None:
    found = shutil.which("ffmpeg")
    if found:
        return found
    for cand in ("/opt/homebrew/bin/ffmpeg", "/usr/local/bin/ffmpeg", "/usr/bin/ffmpeg"):
        if os.path.isfile(cand) and os.access(cand, os.X_OK):
            return cand
    return None


def find_ffprobe(ffmpeg_path: str) -> str | None:
    sib = os.path.join(os.path.dirname(ffmpeg_path), "ffprobe")
    if os.path.isfile(sib) and os.access(sib, os.X_OK):
        return sib
    found = shutil.which("ffprobe")
    if found:
        return found
    for cand in ("/opt/homebrew/bin/ffprobe", "/usr/local/bin/ffprobe", "/usr/bin/ffprobe"):
        if os.path.isfile(cand) and os.access(cand, os.X_OK):
            return cand
    return None


def _read_wav_pcm16_mono(path: str) -> tuple[list[float], int]:
    with wave.open(path, "rb") as w:
        ch = w.getnchannels()
        sw = w.getsampwidth()
        sr = w.getframerate()
        n = w.getnframes()
        if sw != 2:
            raise RuntimeError(f"Unsupported WAV sample width: {sw * 8}-bit")
        raw = struct.unpack(f"<{n * ch}h", w.readframes(n))
    if ch == 1:
        mono = [x / 32768.0 for x in raw]
    else:
        inv = 1.0 / (32768.0 * ch)
        mono = [sum(raw[i * ch:(i + 1) * ch]) * inv for i in range(n)]
    return mono, sr


def _resample_linear(mono: list[float], sr: int) -> list[float]:
    if sr == SR or not mono:
        return mono
    out_n = int(round(len(mono) * SR / sr))
    ratio = sr / SR
    last = len(mono) - 1
    out = []
    for i in range(out_n):
        pos = i * ratio
        idx = int(pos)
        frac = pos - idx
        s0 = mono[idx] if idx <= last else 0.0
        s1 = mono[idx + 1] if idx + 1 <= last else s0
        out.append(s0 + (s1 - s0) * frac)
    return out


def load_mono_48k(path: str) -> list[float]:
    ffmpeg = find_ffmpeg()
    if ffmpeg:
        ch = None
        ffprobe = find_ffprobe(ffmpeg)
        if ffprobe:
            probe = subprocess.run(
                [ffprobe, "-v", "error", "-select_streams", "a:0",
                 "-show_entries", "stream=channels", "-of", "default=nw=1:nk=1", path],
                capture_output=True, text=True
            )
            if probe.returncode == 0 and probe.stdout.strip():
                try:
                    ch = int(probe.stdout.strip().splitlines()[0])
                except ValueError:
                    ch = None

        filters = ["pan=mono|c0=0.5*c0+0.5*c1,highpass=f=30", "highpass=f=30"] if (ch is None or ch >= 2) else ["highpass=f=30"]
        for af in filters:
            cmd = [ffmpeg, "-v", "error", "-i", path, "-af", af, "-ar", str(SR), "-f", "f32le", "-"]
            if af == "highpass=f=30":
                cmd = [ffmpeg, "-v", "error", "-i", path, "-ac", "1", "-af", af, "-ar", str(SR), "-f", "f32le", "-"]
            p = subprocess.run(cmd, capture_output=True)
            if p.returncode == 0 and len(p.stdout) >= 4:
                return list(struct.unpack(f"<{len(p.stdout) // 4}f", p.stdout))

    # macOS built-in CoreAudio converter (handles WAV, MP3, M4A, AAC, ALAC, FLAC, AIFF, CAF).
    if sys.platform == "darwin" and os.path.isfile("/usr/bin/afconvert"):
        fd, tmp_wav = tempfile.mkstemp(prefix="clackety-af-", suffix=".wav")
        os.close(fd)
        try:
            p = subprocess.run(
                ["/usr/bin/afconvert", "-f", "WAVE", "-d", f"LEI16@{SR}", path, tmp_wav],
                capture_output=True
            )
            if p.returncode == 0:
                mono, sr = _read_wav_pcm16_mono(tmp_wav)
                return _resample_linear(mono, sr)
        finally:
            if os.path.exists(tmp_wav):
                os.unlink(tmp_wav)

    # Pure-Python fallback for 16-bit PCM WAV when neither ffmpeg nor afconvert succeeded.
    try:
        mono, sr = _read_wav_pcm16_mono(path)
        return _resample_linear(mono, sr)
    except Exception as exc:
        ext = os.path.splitext(path)[1].lstrip(".").lower() or "unknown"
        raise RuntimeError(
            f"Unsupported audio format '.{ext}'. Install ffmpeg (or convert to WAV/MP3/M4A) to import this pack."
        ) from exc


def peak(s: list[float]) -> float:
    return max((abs(x) for x in s), default=0.0)


def rms(s: list[float]) -> float:
    return math.sqrt(sum(x * x for x in s) / len(s)) if s else 0.0


def clean_slice(s: list[float], lead_ratio=0.18, lead_abs=0.006, pre_ms=0.35, fade_out_ms=12.0) -> list[float]:
    if not s:
        return []
    pk = peak(s)
    if pk < 1e-4:
        return []
    strong_th = max(pk * lead_ratio, min(lead_abs, pk * 0.25))
    strong_idx = next((i for i, x in enumerate(s) if abs(x) >= strong_th), 0)
    edge_th = pk * 0.045
    min_back = max(0, strong_idx - int(0.0025 * SR))
    onset = strong_idx
    while onset > min_back and abs(s[onset - 1]) >= edge_th:
        onset -= 1
    start = max(0, onset - int(pre_ms * 0.001 * SR))
    out = list(s[start:start + int(0.280 * SR)])

    tail_th = pk * (10.0 ** (-50.0 / 20.0))
    min_len = min(len(out), int(0.018 * SR))
    last = len(out) - 1
    while last > min_len and abs(out[last]) < tail_th:
        last -= 1
    out = out[:min(len(out), last + int(0.010 * SR))]
    if len(out) < 64:
        return []

    mean = sum(out) / len(out)
    if abs(mean) > 1e-6:
        out = [x - mean for x in out]

    fi = min(len(out) // 4, max(4, int(0.0002 * SR)))
    for i in range(fi):
        out[i] *= 0.5 * (1.0 - math.cos(math.pi * i / fi))
    fo = min(len(out) // 2, max(16, int(fade_out_ms * 0.001 * SR)))
    for i in range(fo):
        out[-1 - i] *= 0.5 * (1.0 - math.cos(math.pi * i / fo))
    out[0] = 0.0
    out[-1] = 0.0
    return out


def estimate_noise_floor(s: list[float]) -> float:
    hop = int(0.020 * SR)
    vals = sorted(max((abs(x) for x in s[i:i + hop]), default=0.0) for i in range(0, len(s) - hop, hop))
    return max(0.0005, vals[int(len(vals) * 0.15)]) if vals else 0.001


def split_stroke(seg: list[float], nf: float):
    pk = peak(seg)
    lead_abs = max(0.0025, nf * 3.2)
    if len(seg) < int(0.070 * SR) or pk < 1e-3:
        return clean_slice(seg, lead_abs=lead_abs), None
    hop = int(0.002 * SR)
    bins = [max((abs(x) for x in seg[i:i + hop]), default=0.0) for i in range(0, len(seg), hop)]
    first = next((i for i, b in enumerate(bins) if b >= max(pk * 0.06, nf * 4.0)), 0)
    p1_end = min(len(bins), first + 22)
    p1 = max(range(first, p1_end), key=lambda i: bins[i])
    p1_val = bins[p1]

    search_start = max(first + 22, p1 + 15)
    found = None
    if search_start < len(bins) - 4:
        min_v, min_i = 1e9, search_start
        for b in range(search_start, len(bins)):
            if bins[b] < min_v:
                min_v, min_i = bins[b], b
            if b > min_i and bins[b] >= max(pk * 0.04, nf * 5.0, min_v * 3.6) and min_v < max(p1_val * 0.20, nf * 3.0):
                found = (min_i, b)
                break

    if not found:
        return clean_slice(seg, lead_abs=lead_abs, fade_out_ms=14.0), None
    split_s = max(1, max(found[0], found[1] - 2) * hop)
    d = clean_slice(seg[:split_s], lead_abs=lead_abs, fade_out_ms=8.0)
    u = clean_slice(seg[split_s:], lead_abs=lead_abs, fade_out_ms=16.0)
    if len(u) < int(0.012 * SR) or peak(u) < max(pk * 0.025, nf * 4.0):
        u = None
    return d, u


def safe_extract_zip(src_zip: str, dst_dir: str) -> None:
    real_dst = os.path.realpath(dst_dir)
    with zipfile.ZipFile(src_zip, "r") as zf:
        for member in zf.infolist():
            target = os.path.realpath(os.path.join(real_dst, member.filename))
            if not (target == real_dst or target.startswith(real_dst + os.sep)):
                raise RuntimeError("Archive contains unsafe path traversal entry.")
            zf.extract(member, real_dst)


def find_pack_dir(root: str) -> str:
    for fn in ("pack.json", "config.json"):
        if os.path.exists(os.path.join(root, fn)):
            return root
    for ent in sorted(os.listdir(root)):
        if ent.startswith(".") or ent == "__MACOSX":
            continue
        sub = os.path.join(root, ent)
        if os.path.isdir(sub):
            for fn in ("pack.json", "config.json"):
                if os.path.exists(os.path.join(sub, fn)):
                    return sub
    raise RuntimeError("No pack.json or Mechvibes config.json found in that soundpack.")


def extract_year(text: str) -> str | None:
    m = re.search(r"\b(19[789]\d|20[012]\d)\b", text)
    return m.group(1) if m else None


def infer_metadata(display_name: str, author: str | None) -> dict:
    lower = display_name.lower()
    year = extract_year(display_name)
    if any(k in lower for k in ("ibm", "model m", "model f", "buckl")):
        stem, accent, housing, retro, tag, family, order = (
            "bucklingSpring", [0.72, 0.48, 0.20], [0.84, 0.81, 0.74], True, year or "IBM", "Buckling Spring", 15
        )
    elif any(k in lower for k in ("topre", "hhkb", "realforce")):
        stem, accent, housing, retro, tag, family, order = (
            "topre", [0.56, 0.36, 0.82], [0.22, 0.22, 0.25], False, "EC", "Electro-Capacitive", 200
        )
    elif any(k in lower for k in ("box", "jade", "navy")):
        stem, accent, housing, retro, tag, family, order = (
            "box", [0.12, 0.69, 0.54], [0.86, 0.90, 0.89], False, "BOX", "Kailh Box", 200
        )
    elif "blue" in lower:
        stem, accent, housing, retro, tag, family, order = (
            "cherryMX", [0.09, 0.58, 0.90], [0.20, 0.21, 0.23], False, "MX", "Clicky", 200
        )
    elif "green" in lower:
        stem, accent, housing, retro, tag, family, order = (
            "cherryMX", [0.11, 0.62, 0.40], [0.20, 0.21, 0.23], False, "MX", "Clicky", 200
        )
    elif "brown" in lower:
        stem, accent, housing, retro, tag, family, order = (
            "cherryMX", [0.58, 0.36, 0.22], [0.20, 0.21, 0.23], False, "MX", "Tactile", 200
        )
    elif "red" in lower:
        stem, accent, housing, retro, tag, family, order = (
            "cherryMX", [0.86, 0.24, 0.24], [0.20, 0.21, 0.23], False, "MX", "Linear", 200
        )
    elif "black" in lower or "ink" in lower:
        stem, accent, housing, retro, tag, family, order = (
            "cherryMX", [0.46, 0.49, 0.54], [0.18, 0.19, 0.21], False, "MX", "Heavy Linear", 200
        )
    elif "cream" in lower or "panda" in lower:
        stem, accent, housing, retro, tag, family, order = (
            "cherryMX", [0.80, 0.66, 0.44], [0.86, 0.83, 0.76], False, "MX", "Mechanical", 200
        )
    else:
        stem, accent, housing, retro, tag, family, order = (
            "cherryMX", [0.24, 0.56, 0.86], [0.22, 0.23, 0.26], False, year or "PACK", "Imported Pack", 200
        )

    subtitle = f"{family} · {author}" if author else family
    summary = (
        f"Imported Mechvibes recording of {display_name} by {author}."
        if author else
        f"Imported Mechvibes recording of {display_name}."
    )
    return {
        "order": order,
        "year": tag,
        "subtitle": subtitle,
        "summary": summary,
        "stemStyle": stem,
        "accentRGB": accent,
        "housingRGB": housing,
        "isRetroIBM": retro,
    }


def main():
    if len(sys.argv) < 2:
        print("usage: clackety-import.py <pack.zip|folder> [dest-root]", file=sys.stderr)
        sys.exit(2)

    src = os.path.abspath(sys.argv[1])
    dest_root = os.path.abspath(sys.argv[2]) if len(sys.argv) > 2 else default_dest_root()
    os.makedirs(dest_root, exist_ok=True)

    tmp = None
    staging = None
    try:
        if os.path.isfile(src) and zipfile.is_zipfile(src):
            tmp = tempfile.mkdtemp(prefix="clackety-import-")
            safe_extract_zip(src, tmp)
            pack_dir = find_pack_dir(tmp)
        elif os.path.isdir(src):
            pack_dir = find_pack_dir(src)
        else:
            raise RuntimeError(f"Expected a soundpack folder or .zip archive: {src}")

        staging = os.path.join(dest_root, f".staging-{uuid.uuid4().hex}")

        if os.path.exists(os.path.join(pack_dir, "pack.json")):
            with open(os.path.join(pack_dir, "pack.json"), encoding="utf-8") as f:
                meta = json.load(f)
            pid = meta["id"]
            name = meta.get("name") or pid
            dst = os.path.join(dest_root, slugify(name) + "-" + slugify(pid)[-8:])
            shutil.copytree(pack_dir, staging)
            if os.path.exists(dst):
                shutil.rmtree(dst)
            os.replace(staging, dst)
            staging = None
            print(pid)
            return

        with open(os.path.join(pack_dir, "config.json"), encoding="utf-8") as f:
            cfg = json.load(f)
        raw_name = (cfg.get("name") or os.path.basename(pack_dir)).strip()
        m_by = re.search(r"\s+by\s+(.+)$", raw_name, re.I)
        if m_by and m_by.start() >= 4:
            display_name = raw_name[:m_by.start()].strip()
            author = m_by.group(1).strip()
        else:
            display_name = raw_name
            author = (cfg.get("author") or "").strip() or None
        raw_id = (cfg.get("id") or os.path.basename(pack_dir)).strip()
        pack_id = "custom-" + slugify(raw_id)

        entries = {}
        if "definitions" in cfg and "audio_file" in cfg:
            audio_path = os.path.join(pack_dir, cfg["audio_file"])
            if not os.path.isfile(audio_path):
                raise RuntimeError(f"Missing audio file '{cfg['audio_file']}'.")
            full = load_mono_48k(audio_path)
            nf = estimate_noise_floor(full)
            cache = {}
            for code, val in cfg["definitions"].items():
                tm = (val or {}).get("timing") or []
                if not tm or len(tm[0]) != 2:
                    continue
                t0, t1 = tm[0][0], tm[0][1]
                if len(tm) >= 2 and len(tm[1]) == 2 and abs(tm[1][0] - t1) <= 5.0:
                    t1 = tm[1][1]
                s0 = max(0, min(len(full), int(round(t0 * SR / 1000.0))))
                s1 = max(s0, min(len(full), int(round(t1 * SR / 1000.0))))
                if s1 - s0 < 128:
                    continue
                key = (s0, s1)
                if key not in cache:
                    cache[key] = split_stroke(full[s0:s1], nf)
                if cache[key][0]:
                    entries[code] = cache[key]
        elif "defines" in cfg:
            method = cfg.get("key_define_type", "single")
            if method == "multi":
                fcache = {}
                for k, fn in cfg["defines"].items():
                    if not k.isdigit() or int(k) not in V1_TO_W3C or not isinstance(fn, str):
                        continue
                    fp = os.path.join(pack_dir, fn)
                    if not os.path.isfile(fp):
                        continue
                    if fn not in fcache:
                        s = load_mono_48k(fp)
                        fcache[fn] = split_stroke(s, estimate_noise_floor(s))
                    if fcache[fn][0]:
                        entries[V1_TO_W3C[int(k)]] = fcache[fn]
            else:
                sound_fn = cfg.get("sound") or ""
                audio_path = os.path.join(pack_dir, sound_fn)
                if not os.path.isfile(audio_path):
                    raise RuntimeError(f"Missing audio file '{sound_fn}'.")
                full = load_mono_48k(audio_path)
                nf = estimate_noise_floor(full)
                for k, arr in cfg["defines"].items():
                    if not k.isdigit() or int(k) not in V1_TO_W3C or not isinstance(arr, list) or len(arr) != 2:
                        continue
                    s0 = max(0, min(len(full), int(round(arr[0] * SR / 1000.0))))
                    s1 = max(s0, min(len(full), int(round((arr[0] + arr[1]) * SR / 1000.0))))
                    if s1 - s0 < 128:
                        continue
                    pair = split_stroke(full[s0:s1], nf)
                    if pair[0]:
                        entries[V1_TO_W3C[int(k)]] = pair
        else:
            raise RuntimeError("Unrecognized Mechvibes config.json format.")

        if not entries:
            raise RuntimeError("No usable key recordings found in pack.")

        win = int(0.035 * SR)
        alphas = [v[0] for k, v in entries.items() if k.startswith("Key") and len(k) == 4] or [v[0] for v in entries.values()]
        med_rms = statistics.median(rms(a[:win]) for a in alphas)
        med_pk = statistics.median(peak(a) for a in alphas)
        gain = 0.090 / max(med_rms, 1e-4)
        if med_pk * gain > 0.62:
            gain = 0.62 / max(med_pk, 1e-4)

        pcm, dedup, keys_json = [], {}, {}
        pad = [0] * 32

        def store(samples):
            q = tuple(int(max(-32767, min(32767, round(x * 32767.0)))) for x in samples)
            h = (len(q), q[:12], q[len(q) // 2:len(q) // 2 + 12])
            if h in dedup and dedup[h][2] == q:
                return [dedup[h][0], dedup[h][1]]
            off = len(pcm)
            pcm.extend(q)
            pcm.extend(pad)
            dedup[h] = (off, len(q), q)
            return [off, len(q)]

        for code, (d, u) in sorted(entries.items()):
            kpk = max(peak(d), peak(u) if u else 0.0) * gain
            g = gain * (0.88 / kpk) if kpk > 0.88 else gain
            item = {"down": store([x * g for x in d])}
            if u:
                item["up"] = store([x * g for x in u])
            keys_json[code] = item

        os.makedirs(staging, exist_ok=True)
        with wave.open(os.path.join(staging, "audio.wav"), "wb") as w:
            w.setnchannels(1)
            w.setsampwidth(2)
            w.setframerate(SR)
            w.writeframes(struct.pack(f"<{len(pcm)}h", *pcm))

        inferred = infer_metadata(display_name, author)
        out_meta = {
            "formatVersion": 1,
            "id": pack_id,
            "order": inferred["order"],
            "name": display_name,
            "shortName": display_name[:18],
            "subtitle": inferred["subtitle"],
            "year": inferred["year"],
            "badge": "Imported",
            "summary": inferred["summary"],
            "stemStyle": inferred["stemStyle"],
            "accentRGB": inferred["accentRGB"],
            "housingRGB": inferred["housingRGB"],
            "isRetroIBM": inferred["isRetroIBM"],
            "audioFile": "audio.wav",
            "sampleRate": SR,
            "keys": keys_json,
        }
        if author:
            out_meta["author"] = author

        with open(os.path.join(staging, "pack.json"), "w", encoding="utf-8") as f:
            json.dump(out_meta, f, indent=2, ensure_ascii=False)
            f.write("\n")

        for lic in ("LICENSE.txt", "LICENSE", "LICENSE.md", "license.txt"):
            lp = os.path.join(pack_dir, lic)
            if os.path.exists(lp):
                shutil.copy2(lp, os.path.join(staging, lic))
                break

        dst = os.path.join(dest_root, slugify(display_name) + "-" + slugify(pack_id)[-8:])
        if os.path.exists(dst):
            shutil.rmtree(dst)
        os.replace(staging, dst)
        staging = None
        print(pack_id)
    except Exception as exc:
        print(f"error: {exc}", file=sys.stderr)
        sys.exit(1)
    finally:
        if staging and os.path.exists(staging):
            shutil.rmtree(staging, ignore_errors=True)
        if tmp:
            shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    main()
