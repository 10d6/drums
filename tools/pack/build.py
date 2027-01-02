#!/usr/bin/env python3
"""Builds samples/drums.pack from the recordings samples/kits.json names.

    pip install numpy soundfile        # and a C compiler (cc, or $CC)
    python3 tools/pack/build.py [--stats] [--accept]

Downloads only the files it needs, at each library's pinned commit, into
.pack-cache/. Each hit is mixed down from its microphones, brought to 48 kHz,
trimmed to its attack, faded out at the end and compressed with QOA.

The result is the same file, bit for bit, on any machine: the resampling is
in whole numbers and nothing depends on summing order. samples/drums.pack.sha256
says which one; the build fails on any other. After changing kits.json or this
script, --accept writes the new hash, and samples/SOURCES.json, the list of
every recording used with its licence.

The pack's format is at the top of src/Pack.h.
"""
import argparse
import hashlib
import json
import math
import os
import re
import struct
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

import numpy as np
import soundfile as sf

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
CACHE = os.path.join(ROOT, ".pack-cache")
RATE = 48000
DEFAULT_MATCH = r"(?:(?:vl|_v)(?P<v>\d+)_)?rr(?P<r>\d+)"
CHOKES = ["", "hat", "triangle", "whistle", "guiro", "cuica"]
MAX_TAIL = 5.0      # seconds
ALLOWED = {"CC0-1.0"}


def git(*args, cwd=None):
    return subprocess.run(["git", "-c", "gc.auto=0", *args], cwd=cwd, check=True, capture_output=True).stdout


def open_source(name, src):
    """A checkout-less clone of the library at its commit; returns (folder, its files)."""
    if src["licence"] not in ALLOWED:
        sys.exit("%s is %s: only %s may go in the pack" % (name, src["licence"], ", ".join(sorted(ALLOWED))))
    d = os.path.join(CACHE, "%s-%s" % (name, src["commit"]))
    if not os.path.isdir(os.path.join(d, ".git")):
        os.makedirs(d, exist_ok=True)
        git("clone", "-q", "--filter=blob:none", "--no-checkout", src["repo"], ".", cwd=d)
    files = git("ls-tree", "-r", "-z", "--name-only", src["commit"], cwd=d).decode().split("\0")
    text = git("show", "%s:%s" % (src["commit"], src["licenceFile"]), cwd=d).decode("utf-8", "replace")
    says = src.get("licenceSays", "CC0 1.0 Universal")
    if says not in " ".join(text.split()):
        sys.exit("%s: %s doesn't say \"%s\"" % (name, src["licenceFile"], says))
    return d, [f for f in files if f.lower().endswith((".wav", ".flac"))]


def spread(items, n):
    """n of the items, evenly spaced, first and last included."""
    if n >= len(items):
        return items
    if n == 1:
        return [items[-1]]
    return [items[(i * (len(items) - 1) + (n - 1) // 2) // (n - 1)] for i in range(n)]


def choose(name, art, files):
    """[(layer, {mic: file})] for an articulation, softest layer first."""
    if "takes" in art:                                             # named one by one: a list of files for each layer
        out = [(layer, {"": art["dir"] + "/" + f}) for layer, fs in enumerate(art["takes"]) for f in fs]
        for _, h in out:
            if h[""] not in files:
                sys.exit("%s: no %s" % (name, h[""]))
        return out
    mics = art.get("mics", {"": 1})
    found = {}
    for mic in mics:
        match = re.compile(art.get("match", DEFAULT_MATCH).replace("{mic}", mic))
        folder = art["dir"].replace("{mic}", mic) + "/"
        for f in files:
            m = match.search(f[len(folder):]) if f.startswith(folder) else None
            if m:
                g = m.groupdict()
                found.setdefault(int(g.get("v") or 0), {}).setdefault(int(g.get("r") or 0), {})[mic] = f
    hits = {v: [rr[r] for r in sorted(rr) if len(rr[r]) == len(mics)] for v, rr in found.items()}
    hits = {v: h for v, h in hits.items() if h}
    if not hits:
        sys.exit("%s: no recordings match" % name)
    if art.get("bands"):
        # One take at each of many strengths: neighbours become each other's takes.
        every = [h for v in sorted(hits) for h in hits[v]]
        n = art["layers"]
        bands = [every[i * len(every) // n:(i + 1) * len(every) // n] for i in range(n)]
        return [(layer, h) for layer, band in enumerate(bands) for h in spread(band, art["rr"])]
    out = []
    for layer, v in enumerate(spread(sorted(hits), art["layers"])):
        out += [(layer, h) for h in hits[v][:art["rr"]]]
    return out


# 44.1 to 48 kHz: a windowed sinc, 160/147, in whole numbers (22-bit coefficients).
TAPS = 64


def resampler():
    t = (np.arange(TAPS) - TAPS // 2 + 1)[None, :] - np.arange(160)[:, None] / 160
    w = np.i0(9 * np.sqrt(np.clip(1 - (t / (TAPS / 2)) ** 2, 0, None))) / np.i0(9.0)
    h = np.sinc(t) * w
    return np.rint(h / h.sum(1, keepdims=True) * (1 << 22)).astype(np.int64)


COEFS = resampler()


def to48k(x, rate):
    if rate == RATE:
        return x
    if rate != 44100:
        sys.exit("no resampler for %d Hz" % rate)
    n = len(x) * 160 // 147
    pad = np.concatenate([np.zeros((TAPS, x.shape[1]), np.int64), x, np.zeros((TAPS, x.shape[1]), np.int64)])
    out = np.empty((n, x.shape[1]), np.int64)
    for a in range(0, n, 20000):
        k = np.arange(a, min(n, a + 20000)) * 147
        idx = (k // 160)[:, None] + np.arange(TAPS) + TAPS - TAPS // 2 + 1
        c = COEFS[k % 160]
        for ch in range(x.shape[1]):
            out[a:a + len(k), ch] = ((pad[idx, ch] * c).sum(1) + (1 << 21)) >> 22
    return out


def render(art, folder, hit):
    """One hit, mixed and trimmed: (16-bit frames at full scale, its peak, loudness dB of its attack)."""
    mix = None
    for mic, gain in art.get("mics", {"": 1}).items():
        x, rate = sf.read(os.path.join(folder, hit[mic]), dtype="int32", always_2d=True)
        x = to48k(x.astype(np.int64) >> 8, rate)
        if x.shape[1] == 1 and len(art.get("mics", "1")) > 1:
            x = np.repeat(x, 2, 1)
        x = x * round(gain * 1024)
        if mix is None:
            mix = x
        else:
            n = min(len(mix), len(x))
            mix = mix[:n] + x[:n]
    mix >>= 10
    if art.get("swap"):
        mix = mix[:, ::-1]                                         # recorded from the audience's side; every kit is the drummer's
    if "loop" in art:
        return loop(mix, int(art["loop"] * RATE), hit)
    level = np.abs(mix).max(1)
    peak = int(level.max())
    if peak == 0:
        sys.exit("silent recording: %s" % hit)
    start = max(0, int(np.argmax(level * 50 > peak)) - 24)        # 2% of the peak, and half a millisecond
    # The end: where 10 ms stay 60 dB under the loudest 10 ms.
    win = 480
    k = (len(mix) - start) // win
    power = (mix[start:start + k * win] ** 2).reshape(k, -1).sum(1)
    last = int(np.nonzero(power * 1000000 > power.max())[0][-1]) + 2
    n = min(last * win, int(art.get("tail", MAX_TAIL) * RATE), len(mix) - start)
    y = mix[start:start + n]
    attack = y[:min(n, RATE * 3 // 50)]                            # 60 ms
    loud = 10 * math.log10(int((attack ** 2).sum()) / attack.size / (1 << 46) + 1e-20)
    f = min(n, RATE // 2 if n > RATE else n // 4)
    fade = np.ones(n)
    ramp = np.arange(f, 0, -1) / f
    fade[n - f:] = ramp * ramp
    pcm = np.rint(y * fade[:, None] * (31000.0 / peak)).astype("<i2")
    return pcm, peak / (1 << 23), loud


def loop(mix, n, hit):
    """A steady sound (a roll, a stir) that repeats without a seam: what follows its end is faded under its start."""
    skip, x = RATE * 4 // 5, RATE // 4
    y = mix[skip:skip + n + x].astype(np.float64)
    if len(y) < n + x:
        sys.exit("too short to loop: %s" % hit)
    up = np.arange(x) / x
    y[:x] = y[:x] * np.sqrt(up)[:, None] + y[n:] * np.sqrt(1 - up)[:, None]
    y = y[:n]
    peak = float(np.abs(y).max())
    whole = mix[skip:skip + n]
    loud = 10 * math.log10(int((whole ** 2).sum()) / whole.size / (1 << 46) + 1e-20)
    return np.rint(y * (31000.0 / peak)).astype("<i2"), peak / (1 << 23), loud


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--stats", action="store_true", help="print each articulation's layers and levels")
    ap.add_argument("--accept", action="store_true", help="write the new hash and SOURCES.json")
    a = ap.parse_args()
    spec = json.load(open(os.path.join(ROOT, "samples", "kits.json")))
    os.makedirs(CACHE, exist_ok=True)
    encoder = os.path.join(CACHE, "encode" + (".exe" if os.name == "nt" else ""))
    subprocess.run([os.environ.get("CC", "cc"), "-O2", "-o", encoder, os.path.join(ROOT, "tools", "pack", "encode.c"), "-lm"], check=True)

    sources = {n: open_source(n, s) for n, s in spec["sources"].items()}
    arts = spec["articulations"]
    hits = {n: choose(n, art, sources[art["from"]][1]) for n, art in arts.items()}
    wanted = {n: sorted({f for m, h in hits.items() if arts[m]["from"] == n for _, mics in h for f in mics.values()}) for n in sources}
    for n, files in wanted.items():
        missing = [f for f in files if not os.path.exists(os.path.join(sources[n][0], f))]
        if missing:
            print("downloading %d files of %s" % (len(missing), spec["sources"][n]["title"]), flush=True)
            subprocess.run(["git", "-c", "gc.auto=0", "checkout", "-q", spec["sources"][n]["commit"], "--pathspec-from-file=-", "--pathspec-file-nul"],
                           cwd=sources[n][0], input="\0".join(missing).encode(), check=True)

    def encode(job):
        name, layer, hit = job
        art = arts[name]
        pcm, peak, loud = render(art, sources[art["from"]][0], hit)
        r = subprocess.run([encoder, str(pcm.shape[1]), str(len(pcm))], input=pcm.tobytes(), capture_output=True)
        if r.returncode:
            sys.exit("encode failed: %s" % hit)
        return {"layer": layer, "pcm": pcm.shape, "peak": peak, "loud": loud, "qoa": r.stdout}

    jobs = [(n, layer, h) for n in arts for layer, h in hits[n]]
    with ThreadPoolExecutor(os.cpu_count()) as ex:
        done = list(ex.map(encode, jobs))
    made = {}
    for (n, _, _), r in zip(jobs, done):
        made.setdefault(n, []).append(r)

    art_rows, sample_rows, data = [], [], bytearray()
    for n in arts:
        rs = made[n]
        layers = max(r["layer"] for r in rs) + 1
        # "peak" is where the hardest layer's loudest hit should reach; the rest keep the distance they were played at.
        top = max(r["peak"] for r in rs if r["layer"] == layers - 1)
        gain = 10 ** (arts[n]["peak"] / 20) / top
        loud = [sum(r["loud"] for r in rs if r["layer"] == i) / sum(r["layer"] == i for r in rs) for i in range(layers)]
        for i in range(layers - 2, -1, -1):
            loud[i] = min(loud[i], loud[i + 1] - 3)                # playing harder is always heard
            loud[i] = max(loud[i], loud[i + 1] - arts[n].get("step", 99))
        art_rows.append(struct.pack("<24sIIII", n.encode(), len(sample_rows), len(rs), layers, (1 if "loop" in arts[n] else 0) | (2 if arts[n].get("wide") else 0)))
        for r in rs:
            # Hits of one layer are kept within 0.75 dB of its level.
            off = max(-0.75, min(0.75, r["loud"] - loud[r["layer"]])) - (r["loud"] - loud[r["layer"]])
            g = r["peak"] * gain * 10 ** (off / 20) * 32768 / 31000
            sample_rows.append(struct.pack("<IIIHHff", len(data), len(r["qoa"]), r["pcm"][0], r["pcm"][1], r["layer"], g, loud[r["layer"]]))
            data += r["qoa"]
            data += bytes(-len(data) % 8)
        if a.stats:
            print("%-15s %2d layers %3d hits %6.1f s %5.2f MB  loudness %s" % (n, layers, len(rs), sum(r["pcm"][0] for r in rs) / RATE,
                  sum(len(r["qoa"]) for r in rs) / 1e6, " ".join("%.0f" % (x + 20 * math.log10(gain)) for x in loud)))

    names = list(arts)
    kit_rows = []
    for kit in spec["kits"]:
        keys = {**spec["percussion"], **kit["keys"]}
        row = struct.pack("<24s8i", kit["name"].encode(), *([names.index(h) for h in kit["hats"]] + [-1] * (8 - len(kit["hats"]))))
        for k in range(128):
            if str(k) not in keys:
                row += struct.pack("<hBBfff", -1, 0, 0, 0, 0, 0)
                continue
            e = keys[str(k)]
            o = e[2] if len(e) > 2 else {}
            row += struct.pack("<hBBfff", names.index(e[0]), spec["groups"].index(e[1]),
                               CHOKES.index(o.get("choke", "")) | (128 if o.get("foot") else 0), o.get("gain", 0), o.get("tune", 0), o.get("pan", 0))
        kit_rows.append(row)
    tables = b"".join(art_rows + sample_rows + kit_rows)
    head = struct.pack("<4sIIIIIII", b"DRPK", 3, len(art_rows), len(sample_rows), len(kit_rows), 32 + len(tables), 0, 0)
    assert (32 + len(tables)) % 8 == 0
    pack = head + tables + bytes(data)
    digest = hashlib.sha256(pack).hexdigest()
    print("drums.pack: %d hits, %.1f MB, %s" % (len(sample_rows), len(pack) / 1e6, digest[:16]))

    hash_file = os.path.join(ROOT, "samples", "drums.pack.sha256")
    listing = {n: {**{k: s[k] for k in ("title", "by", "licence", "note", "repo") if k in s}, "commit": git("rev-parse", s["commit"], cwd=sources[n][0]).decode().strip(),
                   "files": wanted[n]} for n, s in spec["sources"].items()}
    listing = json.dumps(listing, indent=1, ensure_ascii=False) + "\n"
    list_file = os.path.join(ROOT, "samples", "SOURCES.json")
    if a.accept:
        open(hash_file, "w", newline="\n").write(digest + "\n")
        open(list_file, "w", encoding="utf-8", newline="\n").write(listing)
    elif open(hash_file).read().strip() != digest or open(list_file, encoding="utf-8").read() != listing:
        sys.exit("not the pack samples/drums.pack.sha256 and SOURCES.json describe (--accept, if that's what you meant)")
    with open(os.path.join(ROOT, "samples", "drums.pack"), "wb") as f:
        f.write(pack)


if __name__ == "__main__":
    main()
