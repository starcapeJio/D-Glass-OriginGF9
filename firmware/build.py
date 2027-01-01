#!/usr/bin/env python3
"""Portable build for the GF9 D-Glass LDR payload (M4, RC3.1 source edition).

Usage (Windows / any OS with Python 3 and Zig 0.15.x):
    python build.py --zig "C:\\path\\to\\zig.exe"
    python build.py --zig zig --out out

After font generation, the only external build dependency is Zig (for `zig cc`, `zig ld.lld`, `zig objcopy`).
No workspace paths, network, camera, USB or SD-card access is required.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import pathlib
import shutil
import struct
import subprocess
import sys
import zlib

BUILD = pathlib.Path(__file__).resolve().parent
SRC = BUILD
INC = BUILD

CFILES = ["platform.c", "journal.c", "lut_hook.c", "lut_synth.c", "disp.c", "ui_hook.c",
          "keys.c", "sdpack.c", "menu_ui.c", "main.c"]
SFILES = ["tramp.S"]
OZ_FILES = ("menu_ui.c", "main.c", "lut_synth.c", "sdpack.c")

COMMON = ["cc", "-target", "thumb-freestanding-eabi", "-mcpu=cortex_a7-neon-vfp4-vfp3-vfp2",
          "-mthumb", "-mfloat-abi=soft", "-msoft-float", "-fno-pic", "-mno-unaligned-access"]
CFLAGS = [*COMMON, "-Os", "-ffreestanding", "-fno-builtin", "-nostdlib",
          "-fno-unwind-tables", "-fno-asynchronous-unwind-tables",
          "-ffunction-sections", "-fdata-sections",
          "-Wall", "-Wextra", "-Werror", "-Wno-unused-function",
          f"-I{INC}", f"-I{SRC}"]


def sha(b: bytes) -> str:
    return hashlib.sha256(b).hexdigest()


def run(cmd: list[str], env: dict[str, str] | None = None) -> None:
    subprocess.run(cmd, check=True, env=env)


def parse_syms(elf: bytes) -> dict[str, int]:
    e_shoff = struct.unpack_from("<I", elf, 32)[0]
    e_shentsize = struct.unpack_from("<H", elf, 46)[0]
    e_shnum = struct.unpack_from("<H", elf, 48)[0]
    secs = []
    for i in range(e_shnum):
        sh = struct.unpack_from("<10I", elf, e_shoff + i * e_shentsize)
        secs.append({"type": sh[1], "offset": sh[4], "size": sh[5], "link": sh[6]})
    syms: dict[str, int] = {}
    for sec in secs:
        if sec["type"] != 2:
            continue
        strsec = secs[sec["link"]]
        strtab = elf[strsec["offset"]:strsec["offset"] + strsec["size"]]
        for i in range(1, sec["size"] // 16):
            st_name, st_value, st_size, st_info, st_other, st_shndx = struct.unpack_from(
                "<IIIBBH", elf, sec["offset"] + i * 16)
            if st_name == 0:
                continue
            name = strtab[st_name:strtab.find(b"\x00", st_name)].decode("ascii", "replace")
            if name and not name.startswith("$") and st_shndx != 0:
                syms[name] = st_value
    return syms


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description="Build GF9LDR.BIN from source")
    ap.add_argument("--zig", default=os.environ.get("ZIG", "zig"), help="path to zig executable")
    ap.add_argument("--out", default=str(BUILD / "out"), help="output directory (default: ./out)")
    args = ap.parse_args(argv)

    zig = [args.zig]
    out = pathlib.Path(args.out).resolve()
    out.mkdir(parents=True, exist_ok=True)
    cache_root = pathlib.Path(os.getenv("STUDIO_TMP",BUILD / ".zig-cache"))
    import tempfile
    cache_root.mkdir(exist_ok=True,parents=True)
    work = pathlib.Path(tempfile.mkdtemp(dir=cache_root))
    obj = work / "obj"
    obj.mkdir(parents=True)
    # Zig insists on a writable global/local cache and temp directory. Keep all
    # build state inside the source tree (the same arrangement used by the
    # original verified build) because the default %LOCALAPPDATA%\zig path and
    # the system temp directory were not writable in the original environment.
    env = os.environ.copy()
    for key, sub in (("ZIG_GLOBAL_CACHE_DIR", "global"), ("ZIG_LOCAL_CACHE_DIR", "local"),
                     ("TMP", "tmp"), ("TEMP", "tmp"), ("TMPDIR", "tmp")):
        value = cache_root / sub
        value.mkdir(parents=True, exist_ok=True)
        env[key] = str(value)
    try:
        objs: list[str] = []
        for sf in SFILES + CFILES:
            o = obj / (pathlib.Path(sf).stem + ".o")
            opts = ["-Oz"] if sf in CFILES else []
            run([*zig, *CFLAGS, *opts, "-c", str(SRC / sf), "-o", str(o)], env=env)
            objs.append(str(o))
        elf_path = work / "gf9ldr.elf"
        run([*zig, "ld.lld", "--gc-sections",  "-T", str(SRC / "gf10ldr.ld"), *objs, "-o", str(elf_path)], env=env)
        # Copy file-backed PT_LOAD ranges directly. BSS remains NOLOAD.
        elf=elf_path.read_bytes()
        base=0x800000
        raw=bytearray(parse_syms(elf)['__file_end']-base)
        ph=struct.unpack_from('<I',elf,28)[0]
        size,count=struct.unpack_from('<HH',elf,42)
        for i in range(count):
            kind,off,va,pa,n=struct.unpack_from('<5I',elf,ph+i*size)
            if kind==1 and n:
                if va!=pa or not base<=va<=base+len(raw)-n:raise ValueError('segment bounds')
                raw[va-base:va-base+n]=elf[off:off+n]
        if not (0x200 <= len(raw) <= 0x00C000):
            raise SystemExit(f"bad payload size {len(raw)}")
        magic, ver, hsz, psz, eoff, pcrc = struct.unpack_from("<IHHIII", raw, 0)
        if magic != 0x4C314647 or struct.unpack_from("<I", raw, 0x100)[0] != 0x4D344354:
            raise SystemExit(f"bad payload magic ({magic:#x}, {raw[0x100:0x104].hex()})")
        payload_size = len(raw) - 32
        crc = zlib.crc32(raw[32:]) & 0xFFFFFFFF
        struct.pack_into("<I", raw, 0x08, payload_size)
        struct.pack_into("<I", raw, 0x10, crc)
        final = bytes(raw)

        elf = elf_path.read_bytes()
        syms = parse_syms(elf)
        if (syms["gf10ldr_entry"] & ~1) != 0x00800020:
            raise SystemExit(f"bad entry {syms['gf10ldr_entry']:#x}")
        if syms["g_ctrl"] != 0x00800100:
            raise SystemExit(f"bad g_ctrl {syms['g_ctrl']:#x}")
        room = 0x80C000 - syms["_end"]
        if room < 0:
            raise SystemExit(f"payload overflows end: _end={syms['_end']:#x}")
        stats = {"bytes": len(final), "sha256": sha(final), "end": hex(syms["_end"]), "space": room}

        (out / "GF9LDR.BIN").write_bytes(final)
        shutil.copy2(elf_path, out / "gf9ldr.elf")
        (out / "gf9ldr.sym").write_text(
            "\n".join(f"0x{v:08X} {k}" for k, v in sorted(syms.items(), key=lambda kv: (kv[1], kv[0]))) + "\n",
            encoding="utf-8")
        (out / "stats.json").write_text(json.dumps(stats, indent=2), encoding="utf-8")
        print(json.dumps(stats, indent=2))
        return 0
    finally:
        shutil.rmtree(work, ignore_errors=True)


if __name__ == "__main__":
    raise SystemExit(main())




