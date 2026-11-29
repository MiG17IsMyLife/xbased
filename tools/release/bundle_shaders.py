#!/usr/bin/env python3
"""The shader presets xbased ships (shaders/ in the source tree), copied out
of a checkout of libretro's slang-shaders with every file they read: their
passes, the files those include, their textures and the presets they
reference, at the same paths under shaders/ as in slang-shaders.

    python tools/release/bundle_shaders.py <slang-shaders checkout> [out]

out: shaders/ beside this tree's tools/ by default (emptied first).
"""
import os
import re
import shutil
import sys

# the presets the CRT filter and the video signal settings name
# (native/app/presets.c)
PRESETS = [
    "crt/crt-guest-advanced.slangp",
    "crt/crt-lottes.slangp",
    "crt/crt-geom.slangp",
    "subframe-bfi/crt-beam-simulator.slangp",
    "ntsc/shaders/decoupled-guest/decoupled-guest-advanced-ntsc 1-Composite.slangp",
    "ntsc/decoupled-guest-advanced-ntsc 0-Svideo.slangp",
    "ntsc/decoupled-guest-advanced-ntsc 2-RF.slangp",
    "pal/shaders/decoupled-guest/decoupled-guest-advanced-pal 2-Composite.slangp",
]

# xbased's own notes in out, kept (what's there, whose it is, the terms:
# each shader's own header has its authors' license)
KEEP = ["README.md"]


def norm(root, base, rel):
    p = os.path.normpath(os.path.join(base, rel.replace("\\", "/")))
    r = os.path.relpath(p, root)
    if r.startswith(".."):
        sys.exit("outside the checkout: %s (from %s)" % (rel, base))
    return r.replace("\\", "/")


def preset_files(root, rel, seen, out):
    if rel in seen:
        return
    seen.add(rel)
    out.add(rel)
    path = os.path.join(root, rel)
    base = os.path.dirname(path)
    with open(path, encoding="utf-8", errors="replace") as f:
        text = f.read()
    for line in text.splitlines():
        s = line.strip()
        m = re.match(r'#reference\s+"([^"]+)"', s)
        if m:
            preset_files(root, norm(root, base, m.group(1)), seen, out)
            continue
        m = re.match(r'([A-Za-z0-9_]+)\s*=\s*"?([^"]*)"?\s*$', s)
        if not m:
            continue
        key, val = m.group(1), m.group(2).strip()
        if re.fullmatch(r"shader\d+", key):
            slang_files(root, norm(root, base, val), seen, out)
        elif key == "textures":
            for name in val.split(";"):
                name = name.strip()
                tm = re.search(r'^\s*%s\s*=\s*"?([^"\n]+)"?\s*$' % re.escape(name), text, re.M)
                if name and tm:
                    out.add(norm(root, base, tm.group(1).strip()))


def slang_files(root, rel, seen, out):
    if rel in seen:
        return
    seen.add(rel)
    out.add(rel)
    path = os.path.join(root, rel)
    base = os.path.dirname(path)
    with open(path, encoding="utf-8", errors="replace") as f:
        for line in f:
            m = re.match(r'\s*#include\s+"([^"]+)"', line)
            if m:
                slang_files(root, norm(root, base, m.group(1)), seen, out)


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    root = os.path.abspath(sys.argv[1])
    here = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    dst = os.path.abspath(sys.argv[2]) if len(sys.argv) > 2 else os.path.join(here, "shaders")
    files, seen = set(), set()
    for p in PRESETS:
        preset_files(root, p, seen, files)
    kept = {}
    for n in KEEP:
        p = os.path.join(dst, n)
        if os.path.exists(p):
            with open(p, "rb") as f:
                kept[n] = f.read()
    if os.path.isdir(dst):
        shutil.rmtree(dst)
    for n, data in kept.items():
        os.makedirs(dst, exist_ok=True)
        with open(os.path.join(dst, n), "wb") as f:
            f.write(data)
    total = 0
    for rel in sorted(files):
        src = os.path.join(root, rel)
        if not os.path.exists(src):
            sys.exit("missing: %s" % rel)
        d = os.path.join(dst, rel)
        os.makedirs(os.path.dirname(d), exist_ok=True)
        shutil.copyfile(src, d)
        total += os.path.getsize(src)
    print("%d files, %.1f KiB into %s" % (len(files), total / 1024.0, dst))


if __name__ == "__main__":
    main()
