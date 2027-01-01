#!/usr/bin/env python3
"""Core library for GF10 M0: High-bit .cube conversion, GF10LUTS.BIN v1 pack/unpack,
and hardware-accurate 9x9x9 YCbCr / high-bit .cube image preview engine.

100% pure PC offline. Zero camera / USB / Flash access.
Byte-for-byte compatible with GF10 v0x0138 & v0x013A verified 9x9x9 6-bit YCbCr LUT tables.
"""
from __future__ import annotations

import ctypes
import hashlib
import math
import os
import re
import shutil
import struct
import sys
import zlib
from dataclasses import dataclass, field
from decimal import Decimal, InvalidOperation, ROUND_HALF_UP
from pathlib import Path
from typing import Iterable, Sequence

import numpy as np

# ---------------------------------------------------------------------------
# GF10 Hardware & GF10LUTS.BIN v1 Constants (mirrors include/gf10luts_format.h)
# ---------------------------------------------------------------------------
GF10LUTS_MAGIC = b"GF1L"
GF10LUTS_VERSION = 1
GF10LUTS_HEADER_SIZE = 32
GF10LUTS_ENTRY_SIZE = 2960        # 0x0B90, 16-byte aligned
GF10LUTS_MAX_ENTRIES = 64
GF10LUTS_NAME_SIZE = 24           # up to 23 printable ASCII + NUL
GF10LUTS_NAME_MAX_CHARS = 23
GF10LUTS_TABLE_BYTES = 2916       # 729 nodes x 2 x u16
GF10LUTS_YCC_BYTES = 2187         # 729 nodes x 3 bytes (0..63)

GF10LUTS_FLAG_CLIP = 1 << 0
GF10LUTS_FLAG_VLOG_LIFT = 1 << 1
GF10LUTS_FLAG_HIGH_BIT = 1 << 2

GX3_MAGIC = b"GX3L"
GX3_VERSION = 1
GX3_BYTES = 16 + GF10LUTS_YCC_BYTES

GRP_ORDER = (0, 4, 1, 2, 5, 6, 3, 7)

_HEADER_STRUCT = struct.Struct("<4sHHHHIIIII")
_ENTRY_HEAD_STRUCT = struct.Struct("<24sBBBBI")
_ENTRY_TAIL_STRUCT = struct.Struct("<III")

assert _HEADER_STRUCT.size == GF10LUTS_HEADER_SIZE
assert _ENTRY_HEAD_STRUCT.size + GF10LUTS_TABLE_BYTES + _ENTRY_TAIL_STRUCT.size == GF10LUTS_ENTRY_SIZE


class CubeError(ValueError):
    """Raised when a .cube file is invalid or unsupported."""


class PackFormatError(ValueError):
    """Raised when a GF10LUTS.BIN file fails structure or CRC validation."""


# ---------------------------------------------------------------------------
# CRC32 & Hardware Packing / Unpacking / Signature
# ---------------------------------------------------------------------------
def crc32_u32(data: bytes | bytearray | memoryview) -> int:
    """Standard IEEE 802.3 CRC-32 as unsigned 32-bit integer."""
    return zlib.crc32(data) & 0xFFFFFFFF


def sha256_hex(data: bytes | bytearray | memoryview) -> str:
    return hashlib.sha256(data).hexdigest()


def make_signature(packed: bytes) -> tuple[int, int]:
    """Compute GF10/NOVA 8-byte hardware signature from 2916-byte packed table."""
    if len(packed) != GF10LUTS_TABLE_BYTES:
        raise ValueError(f"packed table must be {GF10LUTS_TABLE_BYTES} bytes, got {len(packed)}")
    serial = int.from_bytes(hashlib.sha256(packed).digest()[:4], "little")
    sig0 = (serial & 0x00FFFFFF) | (ord("L") << 24)
    sig1 = (0x5800 | (serial >> 24)) | (0x4C33 << 16)
    return sig0, sig1


def pack_lut(ycc_bytes: bytes | Sequence[Sequence[int]]) -> bytes:
    """Pack 729 x {Y,Cb,Cr} (0..63) into GF10 2916-byte hardware 3D LUT format.

    100% identical to build_lut_hook.pack_lut and NOVA lut3d_pack.
    """
    if isinstance(ycc_bytes, (bytes, bytearray, memoryview)):
        if len(ycc_bytes) != GF10LUTS_YCC_BYTES:
            raise ValueError(f"YCbCr table must be {GF10LUTS_YCC_BYTES} bytes")
        flat = ycc_bytes
        def get_node(idx: int) -> tuple[int, int, int]:
            o = idx * 3
            return flat[o], flat[o + 1], flat[o + 2]
    else:
        if len(ycc_bytes) != 729:
            raise ValueError("LUT must have 729 nodes")
        seq = ycc_bytes
        def get_node(idx: int) -> tuple[int, int, int]:
            e = seq[idx]
            return int(e[0]), int(e[1]), int(e[2])

    out = bytearray(GF10LUTS_TABLE_BYTES)
    pos = 0
    for d in range(8):
        pb = (d >> 0) & 1
        pc = (d >> 1) & 1
        pa = (d >> 2) & 1
        for g in range(8):
            want = GRP_ORDER[g]
            for i in range(pa, 9, 2):          # a = Y (outer)
                for k in range(pc, 9, 2):      # c = Cb (middle)
                    for j in range(pb, 9, 2):  # b = Cr (inner)
                        mask = ((i == 8) << 2) | ((j == 8) << 1) | (k == 8)
                        if mask != want:
                            continue
                        y, cb, cr = get_node((i * 9 + k) * 9 + j)
                        a = y & 63
                        bc = (cr & 63) | ((cb & 63) << 6)
                        struct.pack_into("<HH", out, pos, a, bc)
                        pos += 4
    assert pos == GF10LUTS_TABLE_BYTES
    return bytes(out)


def unpack_lut(packed: bytes) -> bytes:
    """Inverse of pack_lut: 2916-byte hardware table -> 2187-byte flat 9x9x9 {Y,Cb,Cr}."""
    if len(packed) != GF10LUTS_TABLE_BYTES:
        raise ValueError(f"packed table must be {GF10LUTS_TABLE_BYTES} bytes, got {len(packed)}")
    out = bytearray(GF10LUTS_YCC_BYTES)
    pos = 0
    for d in range(8):
        pb = (d >> 0) & 1
        pc = (d >> 1) & 1
        pa = (d >> 2) & 1
        for g in range(8):
            want = GRP_ORDER[g]
            for i in range(pa, 9, 2):
                for k in range(pc, 9, 2):
                    for j in range(pb, 9, 2):
                        mask = ((i == 8) << 2) | ((j == 8) << 1) | (k == 8)
                        if mask != want:
                            continue
                        a, bc = struct.unpack_from("<HH", packed, pos)
                        pos += 4
                        y = a & 63
                        cr = bc & 63
                        cb = (bc >> 6) & 63
                        o = ((i * 9 + k) * 9 + j) * 3
                        out[o] = y
                        out[o + 1] = cb
                        out[o + 2] = cr
    assert pos == GF10LUTS_TABLE_BYTES
    return bytes(out)


def make_builtin_ycc(name: str) -> bytes:
    """Built-in diagnostic / identity 2187-byte YCbCr tables."""
    out = bytearray()
    for iy in range(9):
        for icb in range(9):
            for icr in range(9):
                y, cb, cr = min(63, 8 * iy), min(63, 8 * icb), min(63, 8 * icr)
                if name == "identity":
                    pass
                elif name == "swap-cbcr":
                    cb, cr = cr, cb
                elif name == "invert-y":
                    y = 63 - y
                elif name == "mono":
                    cb, cr = 32, 32
                else:
                    raise ValueError(f"Unknown builtin LUT: {name}")
                out.extend((y, cb, cr))
    return bytes(out)


def wrap_gx3(ycc_table: bytes, *, title: str = "") -> bytes:
    if len(ycc_table) != GF10LUTS_YCC_BYTES:
        raise CubeError(f"GX3 table must be {GF10LUTS_YCC_BYTES} bytes")
    t = title.encode("ascii", "ignore")[:7].ljust(7, b"\0")
    return GX3_MAGIC + struct.pack("<H", GX3_VERSION) + t + b"\0\0\0" + ycc_table


def read_gx3(path: Path) -> tuple[bytes, str]:
    raw = path.read_bytes()
    if len(raw) != GX3_BYTES or raw[:4] != GX3_MAGIC or raw[4:6] != b"\x01\x00":
        raise CubeError(f"Not a valid {GX3_BYTES}-byte GX3L v1 table: {path}")
    return raw[16:], raw[6:13].split(b"\0", 1)[0].decode("ascii", "replace")


# ---------------------------------------------------------------------------
# High-bit .cube Parser & Exact NOVA/GF10 Converter
# ---------------------------------------------------------------------------
def _q14_decimal(token: str) -> int:
    try:
        value = Decimal(token) * 16384
        integer = int(value.to_integral_value(rounding=ROUND_HALF_UP))
    except (InvalidOperation, ValueError, OverflowError) as exc:
        raise CubeError(f"invalid cube number: {token!r}") from exc
    return max(-32768, min(32767, integer))


def _q14_fast(token: str) -> int:
    """Fast exact Q14 rounding, bit-identical to Decimal(token)*16384 ROUND_HALF_UP."""
    if "e" in token or "E" in token:
        return _q14_decimal(token)
    s = token
    neg = False
    if s[0] == "-":
        neg = True
        s = s[1:]
    elif s[0] == "+":
        s = s[1:]
    if not s:
        raise CubeError(f"invalid cube number: {token!r}")
    dot = s.find(".")
    try:
        if dot < 0:
            val = int(s) * 16384
        else:
            ip = s[:dot]
            fp = s[dot + 1:]
            if not ip and not fp:
                raise CubeError(f"invalid cube number: {token!r}")
            if not (ip.isdigit() or ip == "") or not (fp.isdigit() or fp == ""):
                return _q14_decimal(token)
            scale = 10 ** len(fp)
            num = ((int(ip) if ip else 0) * scale + (int(fp) if fp else 0)) * 16384
            # ROUND_HALF_UP (away from zero for ties); scale is 1 or even power of 10
            if scale == 1:
                val = num
            else:
                val = (num + (scale >> 1)) // scale
    except ValueError as exc:
        return _q14_decimal(token)
    if neg:
        val = -val
    if val < -32768:
        return -32768
    if val > 32767:
        return 32767
    return val


def _q16(token: str) -> int:
    try:
        value = Decimal(token) * 65536
        integer = int(value.to_integral_value(rounding=ROUND_HALF_UP))
    except (InvalidOperation, ValueError, OverflowError) as exc:
        raise CubeError(f"invalid cube domain number: {token!r}") from exc
    return max(-(1 << 31), min((1 << 31) - 1, integer))


def _strip_inline_comment(line: str) -> str:
    """Strip '#' comments outside double quotes."""
    in_quote = False
    for idx, ch in enumerate(line):
        if ch == '"':
            in_quote = not in_quote
        elif ch == "#" and not in_quote:
            return line[:idx]
    return line


def sanitize_ascii_name(raw_name: str, fallback: str = "LUT") -> str:
    """Convert any filename / title into clean printable ASCII <= 23 chars for GF10 OSD."""
    cleaned = []
    for ch in raw_name.strip():
        o = ord(ch)
        if 0x20 <= o <= 0x7E:
            cleaned.append(ch)
        elif ch in ("\t", "\n", "\r"):
            cleaned.append(" ")
        else:
            cleaned.append(" ")
    s = re.sub(r"\s+", " ", "".join(cleaned))
    s = re.sub(r"_+", "_", s).strip(" _")
    if not s:
        s = fallback
    return s[:GF10LUTS_NAME_MAX_CHARS]


def parse_cube(path: Path, *, strict: bool = False, max_size: int = 129) -> dict:
    """Parse an Adobe / Resolve / LUMIX Lab / Photoshop 3D .cube LUT.

    Supports high-bit float exports (10/12/16/32-bit float precision), sizes 2..max_size
    (17, 32, 33, 64, 65, ...), DOMAIN_MIN/MAX, LUT_3D_INPUT_RANGE, TITLE, UTF-8 BOM,
    scientific notation, and optional 1D shaper preceding a 3D LUT.
    """
    raw = path.read_bytes()
    if raw.startswith(b"\xef\xbb\xbf"):
        raw = raw[3:]
    try:
        text = raw.decode("utf-8")
    except UnicodeDecodeError:
        if strict:
            raise CubeError("cube is not valid UTF-8 text")
        text = raw.decode("latin-1")

    size_3d: int | None = None
    size_1d: int | None = None
    dmin = [0, 0, 0]
    dmax = [1 << 16, 1 << 16, 1 << 16]
    dmin_f = [0.0, 0.0, 0.0]
    dmax_f = [1.0, 1.0, 1.0]
    title = ""
    values_q14: list[tuple[int, int, int]] = []
    values_f32: list[tuple[float, float, float]] = []
    shaper_1d: list[tuple[float, float, float]] = []
    started = False
    seen_headers: set[str] = set()
    max_decimals = 0

    for line_no, raw_line in enumerate(text.splitlines(), 1):
        stripped = _strip_inline_comment(raw_line).strip()
        if not stripped:
            continue
        fields = stripped.split()
        key = fields[0].upper()

        if key in {
            "LUT_3D_SIZE", "LUT_1D_SIZE", "DOMAIN_MIN", "DOMAIN_MAX",
            "LUT_3D_INPUT_RANGE", "LUT_1D_INPUT_RANGE", "TITLE",
        }:
            if started:
                if strict:
                    raise CubeError(f"line {line_no}: header {key} appears after LUT data")
                continue
            if strict and key in seen_headers:
                raise CubeError(f"line {line_no}: duplicate {key} header")
            try:
                if key == "TITLE":
                    if '"' in stripped:
                        title = stripped.split('"', 1)[1].rsplit('"', 1)[0][:63]
                    else:
                        title = stripped[5:].strip()[:63]
                elif key == "LUT_1D_SIZE":
                    if strict:
                        raise CubeError("1D/shaper LUTs are not supported in strict mode; export a 3D CUBE")
                    if len(fields) != 2:
                        raise CubeError(f"line {line_no}: bad LUT_1D_SIZE")
                    size_1d = int(fields[1], 10)
                    if not 2 <= size_1d <= 65536:
                        raise CubeError("LUT_1D_SIZE out of range")
                elif key == "LUT_3D_SIZE":
                    if len(fields) != 2:
                        raise CubeError(f"line {line_no}: bad LUT_3D_SIZE")
                    size_3d = int(fields[1], 10)
                    if not 2 <= size_3d <= max_size:
                        raise CubeError(f"LUT_3D_SIZE must be between 2 and {max_size}")
                elif key in {"DOMAIN_MIN", "DOMAIN_MAX"}:
                    if len(fields) != 4:
                        raise CubeError(f"line {line_no}: bad {key}")
                    target = dmin if key == "DOMAIN_MIN" else dmax
                    target_f = dmin_f if key == "DOMAIN_MIN" else dmax_f
                    target[:] = [_q16(v) for v in fields[1:]]
                    target_f[:] = [float(v) for v in fields[1:]]
                elif key == "LUT_3D_INPUT_RANGE":
                    if len(fields) != 3:
                        raise CubeError(f"line {line_no}: bad LUT_3D_INPUT_RANGE")
                    lo, hi = (_q16(v) for v in fields[1:])
                    lo_f, hi_f = float(fields[1]), float(fields[2])
                    dmin[:] = [lo, lo, lo]
                    dmax[:] = [hi, hi, hi]
                    dmin_f[:] = [lo_f, lo_f, lo_f]
                    dmax_f[:] = [hi_f, hi_f, hi_f]
                    if strict and lo >= hi:
                        raise CubeError(f"line {line_no}: LUT_3D_INPUT_RANGE min must be below max")
                elif key == "LUT_1D_INPUT_RANGE":
                    pass  # accepted if 1D+3D shaper present
            except ValueError as exc:
                if isinstance(exc, CubeError):
                    raise
                raise CubeError(f"line {line_no}: invalid header value") from exc
            seen_headers.add(key)
            continue

        # Data row
        if len(fields) < 3:
            if strict:
                raise CubeError(f"line {line_no}: data row needs three numeric fields")
            continue
        if strict and len(fields) != 3:
            raise CubeError(f"line {line_no}: data row has extra fields")

        t0, t1, t2 = fields[0], fields[1], fields[2]
        if max_decimals < 12:
            for tk in (t0, t1, t2):
                dot = tk.find(".")
                if dot >= 0:
                    dlen = len(tk) - dot - 1
                    if dlen > max_decimals:
                        max_decimals = min(dlen, 12)

        # If a 1D shaper precedes a 3D LUT (non-strict), consume size_1d rows first
        if size_1d is not None and size_3d is not None and len(shaper_1d) < size_1d:
            try:
                f_triple = (float(t0), float(t1), float(t2))
                if not all(math.isfinite(x) for x in f_triple):
                    raise ValueError("non-finite")
            except ValueError as exc:
                raise CubeError(f"line {line_no}: invalid 1D shaper row") from exc
            started = True
            shaper_1d.append(f_triple)
            continue

        try:
            q_triple = (_q14_fast(t0), _q14_fast(t1), _q14_fast(t2))
            f_triple = (float(t0), float(t1), float(t2))
            if not all(math.isfinite(x) for x in f_triple):
                raise CubeError(f"line {line_no}: non-finite value")
        except (CubeError, ValueError) as exc:
            if strict:
                raise CubeError(f"line {line_no}: invalid cube data row: {exc}") from exc
            continue

        if not started:
            if size_3d is None:
                if size_1d is not None:
                    raise CubeError("1D-only LUTs are not supported; export a 3D .cube")
                raise CubeError("data appears before LUT_3D_SIZE")
            started = True

        if size_3d is None:
            raise CubeError("missing LUT_3D_SIZE (1D-only LUTs are not supported)")

        expected_3d = size_3d ** 3
        if len(values_q14) >= expected_3d:
            raise CubeError("cube contains more than LUT_3D_SIZE^3 data rows")
        values_q14.append(q_triple)
        values_f32.append(f_triple)

    if size_3d is None:
        if size_1d is not None:
            raise CubeError("1D-only LUTs are not supported; export a 3D .cube")
        raise CubeError("missing LUT_3D_SIZE")
    if not started:
        raise CubeError("missing cube data rows")
    expected_3d = size_3d ** 3
    if len(values_q14) != expected_3d:
        raise CubeError(
            f"expected {expected_3d} data rows for size {size_3d}, got {len(values_q14)}"
        )
    for c in range(3):
        if dmax[c] <= dmin[c]:
            raise CubeError(f"DOMAIN_MAX must exceed DOMAIN_MIN on channel {c}")

    # Build (N, N, N, 3) float32 grid indexed [b, g, r, ch] (matching R-fastest order)
    arr_f32 = np.asarray(values_f32, dtype=np.float32).reshape((size_3d, size_3d, size_3d, 3))
    shaper_arr = np.asarray(shaper_1d, dtype=np.float32) if shaper_1d else None

    return {
        "size": size_3d,
        "dmin": dmin,
        "dmax": dmax,
        "dmin_f": dmin_f,
        "dmax_f": dmax_f,
        "values": values_q14,
        "grid_f32": arr_f32,
        "shaper_1d": shaper_arr,
        "title": title,
        "max_decimals": max_decimals,
        "source_path": str(path),
    }


def _node_rgb(i: int, lift: bool) -> tuple[int, int, int]:
    """Return unclipped 8-bit-unit RGB in Q16 for YCbCr lattice node i."""
    icr = i % 9
    icb = (i // 9) % 9
    iy = i // 81
    y = min(255, iy * 32)
    cb = min(255, icb * 32) - 128
    cr = min(255, icr * 32) - 128
    if lift:
        yq = (32 << 16) + y * 57344
        cbq = cb * 57344
        crq = cr * 57344
    else:
        yq, cbq, crq = y << 16, cb << 16, cr << 16
    r = yq + ((crq * 91881) >> 16)
    g = yq - ((cbq * 22553) >> 16) - ((crq * 46802) >> 16)
    b = yq + ((cbq * 116130) >> 16)
    return r, g, b


def _clip255(v: int) -> int:
    return 0 if v < 0 else (255 << 16) if v > (255 << 16) else v


def _node_pos(c: int, ch: int, dmin: list[int], den: list[int], n: int) -> int:
    num = c - dmin[ch] * 255
    if num <= 0:
        return 0
    if num >= den[ch]:
        return (n - 1) << 16
    return ((num * (n - 1)) << 16) // den[ch]


def _lerp(a: int, b: int, f: int) -> int:
    return a + (((b - a) * f) >> 16)


def _apply_shaper_q16(val_q16: int, ch: int, shaper: np.ndarray) -> int:
    """Apply optional 1D shaper table to a clipped [0..255<<16] Q16 channel value."""
    m = shaper.shape[0]
    u = max(0.0, min(1.0, val_q16 / float(255 << 16)))
    pos = u * (m - 1)
    idx = min(int(pos), m - 2)
    frac = pos - idx
    out_u = float(shaper[idx, ch]) * (1.0 - frac) + float(shaper[idx + 1, ch]) * frac
    return int(round(max(0.0, min(1.0, out_u)) * (255 << 16)))


def convert_cube(
    cube: dict,
    *,
    clip: bool = False,
    lift: bool = False,
    strength_pct: int = 100,
) -> bytes:
    """Convert parsed .cube to 2187-byte 9x9x9 {Y,Cb,Cr} (0..63).

    When strength_pct == 100 and no 1D shaper is present, this executes the EXACT
    integer Q14/Q16 algorithm from cube_import.py (100% bit-identical to v0x0138/v0x013A).
    """
    if not 0 <= strength_pct <= 100:
        raise ValueError(f"strength_pct must be 0..100, got {strength_pct}")

    n = cube["size"]
    dmin, dmax, vals = cube["dmin"], cube["dmax"], cube["values"]
    shaper = cube.get("shaper_1d")
    den = [(dmax[c] - dmin[c]) * 255 for c in range(3)]
    out = bytearray(GF10LUTS_YCC_BYTES)
    pos_out = 0

    for i in range(729):
        rgb = _node_rgb(i, lift)
        rgbc = [_clip255(c) for c in rgb]
        if shaper is not None:
            sample_rgb = [_apply_shaper_q16(rgbc[ch], ch, shaper) for ch in range(3)]
        else:
            sample_rgb = rgbc

        i0 = [0, 0, 0]
        frac = [0, 0, 0]
        for ch in range(3):
            p = _node_pos(sample_rgb[ch], ch, dmin, den, n)
            k = p >> 16
            if k > n - 2:
                k = n - 2
            i0[ch] = k
            frac[ch] = p - (k << 16)
        r0, g0, b0 = i0
        fr, fg, fb = frac

        base0 = (b0 * n + g0) * n + r0
        base1 = ((b0 + 1) * n + g0) * n + r0
        c000 = vals[base0]
        c100 = vals[base0 + 1]
        c010 = vals[base0 + n]
        c110 = vals[base0 + n + 1]
        c001 = vals[base1]
        c101 = vals[base1 + 1]
        c011 = vals[base1 + n]
        c111 = vals[base1 + n + 1]

        o = [0, 0, 0]
        for ch in range(3):
            c00 = _lerp(c000[ch], c100[ch], fr)
            c01 = _lerp(c010[ch], c110[ch], fr)
            c10 = _lerp(c001[ch], c101[ch], fr)
            c11 = _lerp(c011[ch], c111[ch], fr)
            v = _lerp(_lerp(c00, c01, fg), _lerp(c10, c11, fg), fb)
            v8 = v * 1020  # Q14 * 255 -> Q16, relative to 0..1
            full_o = v8 if clip else rgb[ch] + (v8 - rgbc[ch])
            if strength_pct == 100:
                o[ch] = full_o
            elif strength_pct == 0:
                o[ch] = rgb[ch]
            else:
                delta = full_o - rgb[ch]
                # Symmetric rounding to nearest
                if delta >= 0:
                    o[ch] = rgb[ch] + (delta * strength_pct + 50) // 100
                else:
                    o[ch] = rgb[ch] - ((-delta) * strength_pct + 50) // 100

        rr, gg, bb = o
        y = (rr * 19595 + gg * 38470 + bb * 7471) >> 16
        cb = (128 << 16) + (((bb - y) * 36984) >> 16)
        cr = (128 << 16) + (((rr - y) * 46745) >> 16)
        for v in (y, cb, cr):
            q = (v + (2 << 16)) >> 18
            out[pos_out] = 0 if q < 0 else 63 if q > 63 else q
            pos_out += 1

    assert pos_out == GF10LUTS_YCC_BYTES
    return bytes(out)


# ---------------------------------------------------------------------------
# GF10LUTS.BIN v1 Data Model & Pack / Unpack / Verify
# ---------------------------------------------------------------------------
@dataclass
class LutEntry:
    name: str
    packed_table: bytes
    sig0: int = 0
    sig1: int = 0
    clip: bool = False
    vlog_lift: bool = False
    high_bit_source: bool = True
    strength_pct: int = 100
    src_cube_size: int = 0
    # Optional PC-only metadata (not stored in GF10LUTS.BIN)
    source_path: str = ""
    cube_data: dict | None = field(default=None, repr=False)

    def __post_init__(self) -> None:
        self.name = sanitize_ascii_name(self.name)
        if len(self.packed_table) != GF10LUTS_TABLE_BYTES:
            raise ValueError(
                f"packed_table must be {GF10LUTS_TABLE_BYTES} bytes, got {len(self.packed_table)}"
            )
        if not 0 <= self.strength_pct <= 100:
            raise ValueError(f"strength_pct must be 0..100, got {self.strength_pct}")
        calc_s0, calc_s1 = make_signature(self.packed_table)
        if self.sig0 == 0 and self.sig1 == 0:
            self.sig0, self.sig1 = calc_s0, calc_s1
        elif (self.sig0, self.sig1) != (calc_s0, calc_s1):
            raise ValueError(
                f"signature mismatch for {self.name!r}: "
                f"got (0x{self.sig0:08x}, 0x{self.sig1:08x}), expected (0x{calc_s0:08x}, 0x{calc_s1:08x})"
            )

    @property
    def flags(self) -> int:
        f = 0
        if self.clip:
            f |= GF10LUTS_FLAG_CLIP
        if self.vlog_lift:
            f |= GF10LUTS_FLAG_VLOG_LIFT
        if self.high_bit_source:
            f |= GF10LUTS_FLAG_HIGH_BIT
        return f

    @property
    def table_sha256(self) -> str:
        return sha256_hex(self.packed_table)

    def reconvert_from_cube(self) -> None:
        """Re-run hardware table conversion using current clip/vlog_lift/strength_pct."""
        if self.cube_data is None:
            return
        ycc = convert_cube(
            self.cube_data,
            clip=self.clip,
            lift=self.vlog_lift,
            strength_pct=self.strength_pct,
        )
        self.packed_table = pack_lut(ycc)
        self.sig0, self.sig1 = make_signature(self.packed_table)

    @classmethod
    def from_cube_file(
        cls,
        path: Path,
        *,
        name: str | None = None,
        clip: bool = False,
        vlog_lift: bool = False,
        strength_pct: int = 100,
        strict: bool = False,
    ) -> "LutEntry":
        cube = parse_cube(path, strict=strict)
        ycc = convert_cube(cube, clip=clip, lift=vlog_lift, strength_pct=strength_pct)
        packed = pack_lut(ycc)
        s0, s1 = make_signature(packed)
        display_name = name if name else sanitize_ascii_name(path.stem, fallback=cube.get("title") or "LUT")
        src_sz = min(255, int(cube["size"]))
        return cls(
            name=display_name,
            packed_table=packed,
            sig0=s0,
            sig1=s1,
            clip=clip,
            vlog_lift=vlog_lift,
            high_bit_source=True,
            strength_pct=strength_pct,
            src_cube_size=src_sz,
            source_path=str(path),
            cube_data=cube,
        )

    @classmethod
    def from_packed_file(cls, path: Path, *, name: str | None = None) -> "LutEntry":
        packed = path.read_bytes()
        if len(packed) != GF10LUTS_TABLE_BYTES:
            raise ValueError(f"{path} is {len(packed)} bytes, expected {GF10LUTS_TABLE_BYTES}")
        s0, s1 = make_signature(packed)
        stem = path.name
        if stem.lower().endswith(".packed.bin"):
            stem = stem[:-11]
        else:
            stem = path.stem
        return cls(
            name=name or sanitize_ascii_name(stem),
            packed_table=packed,
            sig0=s0,
            sig1=s1,
            clip=False,
            vlog_lift=False,
            high_bit_source=False,
            strength_pct=100,
            src_cube_size=0,
            source_path=str(path),
            cube_data=None,
        )

    @classmethod
    def from_gx3_file(cls, path: Path, *, name: str | None = None) -> "LutEntry":
        ycc, title = read_gx3(path)
        packed = pack_lut(ycc)
        s0, s1 = make_signature(packed)
        return cls(
            name=name or sanitize_ascii_name(path.stem or title),
            packed_table=packed,
            sig0=s0,
            sig1=s1,
            clip=False,
            vlog_lift=False,
            high_bit_source=False,
            strength_pct=100,
            src_cube_size=0,
            source_path=str(path),
            cube_data=None,
        )


def pack_gf10luts(entries: Sequence[LutEntry]) -> bytes:
    """Serialize 1..64 LutEntry objects into a verified GF10LUTS.BIN v1 binary blob."""
    count = len(entries)
    if not 1 <= count <= GF10LUTS_MAX_ENTRIES:
        raise PackFormatError(f"GF10LUTS.BIN requires 1..{GF10LUTS_MAX_ENTRIES} entries, got {count}")

    payload = bytearray(count * GF10LUTS_ENTRY_SIZE)
    for idx, entry in enumerate(entries):
        if len(entry.packed_table) != GF10LUTS_TABLE_BYTES:
            raise PackFormatError(f"Entry #{idx} packed_table length invalid")
        calc_s0, calc_s1 = make_signature(entry.packed_table)
        if (entry.sig0, entry.sig1) != (calc_s0, calc_s1):
            raise PackFormatError(f"Entry #{idx} signature mismatch")

        name_bytes = sanitize_ascii_name(entry.name).encode("ascii")
        if len(name_bytes) > GF10LUTS_NAME_MAX_CHARS:
            name_bytes = name_bytes[:GF10LUTS_NAME_MAX_CHARS]
        name_field = name_bytes.ljust(GF10LUTS_NAME_SIZE, b"\x00")
        assert name_field[-1] == 0

        hw_payload = entry.packed_table + struct.pack("<II", entry.sig0, entry.sig1)
        entry_crc = crc32_u32(hw_payload)

        off = idx * GF10LUTS_ENTRY_SIZE
        _ENTRY_HEAD_STRUCT.pack_into(
            payload,
            off,
            name_field,
            entry.flags & 0xFF,
            entry.strength_pct & 0xFF,
            entry.src_cube_size & 0xFF,
            0,
            entry_crc,
        )
        t_off = off + _ENTRY_HEAD_STRUCT.size
        payload[t_off: t_off + GF10LUTS_TABLE_BYTES] = entry.packed_table
        _ENTRY_TAIL_STRUCT.pack_into(
            payload,
            t_off + GF10LUTS_TABLE_BYTES,
            entry.sig0,
            entry.sig1,
            0,
        )

    total_size = GF10LUTS_HEADER_SIZE + len(payload)
    payload_crc = crc32_u32(payload)
    # Header bytes [0x00 .. 0x14) -> 20 bytes
    header_prefix = struct.pack(
        "<4sHHHHII",
        GF10LUTS_MAGIC,
        GF10LUTS_VERSION,
        GF10LUTS_HEADER_SIZE,
        GF10LUTS_ENTRY_SIZE,
        count,
        total_size,
        payload_crc,
    )
    header_crc = crc32_u32(header_prefix)
    header = _HEADER_STRUCT.pack(
        GF10LUTS_MAGIC,
        GF10LUTS_VERSION,
        GF10LUTS_HEADER_SIZE,
        GF10LUTS_ENTRY_SIZE,
        count,
        total_size,
        payload_crc,
        header_crc,
        0,
        0,
    )
    return header + bytes(payload)


def unpack_gf10luts(data: bytes) -> tuple[dict, list[LutEntry]]:
    """Parse and strictly validate a GF10LUTS.BIN v1 binary blob.

    Checks magic, version, sizes, header CRC32, payload CRC32, every entry's
    ASCII name termination, entry CRC32, and hardware signature words.
    """
    if len(data) < GF10LUTS_HEADER_SIZE:
        raise PackFormatError(f"File too small ({len(data)} bytes < {GF10LUTS_HEADER_SIZE})")

    (
        magic,
        version,
        header_size,
        entry_size,
        count,
        total_size,
        payload_crc,
        header_crc,
        pack_flags,
        reserved,
    ) = _HEADER_STRUCT.unpack_from(data, 0)

    if magic != GF10LUTS_MAGIC:
        raise PackFormatError(f"Bad magic: {magic!r}, expected {GF10LUTS_MAGIC!r}")
    if version != GF10LUTS_VERSION:
        raise PackFormatError(f"Unsupported version: {version}, expected {GF10LUTS_VERSION}")
    if header_size != GF10LUTS_HEADER_SIZE:
        raise PackFormatError(f"Bad header_size: {header_size}")
    if entry_size != GF10LUTS_ENTRY_SIZE:
        raise PackFormatError(f"Bad entry_size: {entry_size}")
    if not 1 <= count <= GF10LUTS_MAX_ENTRIES:
        raise PackFormatError(f"Invalid entry count: {count} (must be 1..{GF10LUTS_MAX_ENTRIES})")
    expected_total = header_size + count * entry_size
    if total_size != expected_total:
        raise PackFormatError(f"Header total_size={total_size} != expected {expected_total}")
    if len(data) != total_size:
        raise PackFormatError(f"Actual file size {len(data)} != header total_size {total_size}")

    calc_hcrc = crc32_u32(data[:20])
    if header_crc != calc_hcrc:
        raise PackFormatError(f"Header CRC32 mismatch: got 0x{header_crc:08x}, expected 0x{calc_hcrc:08x}")

    payload = memoryview(data)[header_size:]
    calc_pcrc = crc32_u32(payload)
    if payload_crc != calc_pcrc:
        raise PackFormatError(f"Payload CRC32 mismatch: got 0x{payload_crc:08x}, expected 0x{calc_pcrc:08x}")

    entries: list[LutEntry] = []
    for idx in range(count):
        off = header_size + idx * entry_size
        name_raw, flags, strength_pct, src_cube_size, res0, entry_crc = _ENTRY_HEAD_STRUCT.unpack_from(data, off)
        if name_raw[-1] != 0:
            raise PackFormatError(f"Entry #{idx} name is not NUL-terminated")
        nul_pos = name_raw.index(0)
        name_bytes = name_raw[:nul_pos]
        if any(not (0x20 <= b <= 0x7E) for b in name_bytes):
            raise PackFormatError(f"Entry #{idx} name contains non-printable ASCII")
        name_str = name_bytes.decode("ascii")
        if strength_pct > 100:
            raise PackFormatError(f"Entry #{idx} strength_pct={strength_pct} > 100")

        t_off = off + _ENTRY_HEAD_STRUCT.size
        packed_table = data[t_off: t_off + GF10LUTS_TABLE_BYTES]
        sig0, sig1, res1 = _ENTRY_TAIL_STRUCT.unpack_from(data, t_off + GF10LUTS_TABLE_BYTES)

        hw_slice = memoryview(data)[t_off: t_off + GF10LUTS_TABLE_BYTES + 8]
        calc_ecrc = crc32_u32(hw_slice)
        if entry_crc != calc_ecrc:
            raise PackFormatError(
                f"Entry #{idx} ({name_str!r}) CRC32 mismatch: got 0x{entry_crc:08x}, expected 0x{calc_ecrc:08x}"
            )
        calc_s0, calc_s1 = make_signature(packed_table)
        if (sig0, sig1) != (calc_s0, calc_s1):
            raise PackFormatError(
                f"Entry #{idx} ({name_str!r}) signature mismatch: "
                f"got (0x{sig0:08x}, 0x{sig1:08x}), expected (0x{calc_s0:08x}, 0x{calc_s1:08x})"
            )

        entries.append(
            LutEntry(
                name=name_str,
                packed_table=packed_table,
                sig0=sig0,
                sig1=sig1,
                clip=bool(flags & GF10LUTS_FLAG_CLIP),
                vlog_lift=bool(flags & GF10LUTS_FLAG_VLOG_LIFT),
                high_bit_source=bool(flags & GF10LUTS_FLAG_HIGH_BIT),
                strength_pct=strength_pct,
                src_cube_size=src_cube_size,
            )
        )

    header_info = {
        "magic": magic.decode("ascii"),
        "version": version,
        "header_size": header_size,
        "entry_size": entry_size,
        "count": count,
        "total_size": total_size,
        "payload_crc32": f"0x{payload_crc:08x}",
        "header_crc32": f"0x{header_crc:08x}",
        "flags": pack_flags,
        "reserved": reserved,
        "sha256": sha256_hex(data),
    }
    return header_info, entries


# ---------------------------------------------------------------------------
# Fast NumPy Preview Engine (Hardware 9x9x9 YCbCr + High-Bit .cube + Metrics)
# ---------------------------------------------------------------------------
def _trilinear_3d(grid: np.ndarray, c0: np.ndarray, c1: np.ndarray, c2: np.ndarray) -> np.ndarray:
    """Vectorized 3D trilinear interpolation on grid[d0, d1, d2, 3].
    c0, c1, c2 are float32 arrays in [0, N-1] of identical shape (H, W).
    """
    n0, n1, n2, _ = grid.shape
    c0 = np.clip(c0, 0.0, n0 - 1.0)
    c1 = np.clip(c1, 0.0, n1 - 1.0)
    c2 = np.clip(c2, 0.0, n2 - 1.0)

    i0 = np.minimum(c0.astype(np.int32), n0 - 2)
    i1 = np.minimum(c1.astype(np.int32), n1 - 2)
    i2 = np.minimum(c2.astype(np.int32), n2 - 2)

    f0 = (c0 - i0)[..., None]
    f1 = (c1 - i1)[..., None]
    f2 = (c2 - i2)[..., None]

    v000 = grid[i0,     i1,     i2    ]
    v001 = grid[i0,     i1,     i2 + 1]
    v010 = grid[i0,     i1 + 1, i2    ]
    v011 = grid[i0,     i1 + 1, i2 + 1]
    v100 = grid[i0 + 1, i1,     i2    ]
    v101 = grid[i0 + 1, i1,     i2 + 1]
    v110 = grid[i0 + 1, i1 + 1, i2    ]
    v111 = grid[i0 + 1, i1 + 1, i2 + 1]

    v00 = v000 + (v001 - v000) * f2
    v01 = v010 + (v011 - v010) * f2
    v10 = v100 + (v101 - v100) * f2
    v11 = v110 + (v111 - v110) * f2

    v0 = v00 + (v01 - v00) * f1
    v1 = v10 + (v11 - v10) * f1
    return v0 + (v1 - v0) * f0


def _ycc_node_pos(val_255: np.ndarray) -> np.ndarray:
    """Map [0..255] onto GF10 9-node lattice [0,32,64,96,128,160,192,224,255] -> [0..8]."""
    return np.where(val_255 <= 224.0, val_255 * (1.0 / 32.0), 7.0 + (val_255 - 224.0) * (1.0 / 31.0))


def _q6_to_255(q6: np.ndarray) -> np.ndarray:
    """Map 6-bit YCbCr node value [0..63] back to 8-bit [0..255] with exact neutral 32->128 and 63->255."""
    # Piecewise exact at 0->0, 32->128, 62->248, 63->255
    return np.where(q6 <= 62.0, q6 * 4.0, 248.0 + (q6 - 62.0) * 7.0)


def apply_hw_lut_to_rgb(rgb_u8: np.ndarray, packed_table: bytes) -> np.ndarray:
    """Simulate GF10 hardware 9x9x9 6-bit YCbCr 3D LUT on an (H, W, 3) uint8 RGB image."""
    ycc_flat = unpack_lut(packed_table)
    grid_q6 = np.frombuffer(ycc_flat, dtype=np.uint8).astype(np.float32).reshape((9, 9, 9, 3))
    # Pre-scale grid to 8-bit YCbCr so trilinear interpolation smoothly reaches 255
    grid_255 = _q6_to_255(grid_q6)

    rgb = rgb_u8.astype(np.float32)
    r, g, b = rgb[..., 0], rgb[..., 1], rgb[..., 2]

    # BT.601 full-range RGB -> YCbCr (matches convert_cube Q16 coefficients)
    y = 0.299 * r + 0.587 * g + 0.114 * b
    cb = 128.0 + (b - y) * (36984.0 / 65536.0)
    cr = 128.0 + (r - y) * (46745.0 / 65536.0)

    py = _ycc_node_pos(np.clip(y, 0.0, 255.0))
    pcb = _ycc_node_pos(np.clip(cb, 0.0, 255.0))
    pcr = _ycc_node_pos(np.clip(cr, 0.0, 255.0))

    out_ycc = _trilinear_3d(grid_255, py, pcb, pcr)
    oy = out_ycc[..., 0]
    ocb = out_ycc[..., 1] - 128.0
    ocr = out_ycc[..., 2] - 128.0

    # BT.601 full-range YCbCr -> RGB (matches _node_rgb Q16 coefficients)
    or_ = oy + ocr * (91881.0 / 65536.0)
    og = oy - ocb * (22553.0 / 65536.0) - ocr * (46802.0 / 65536.0)
    ob = oy + ocb * (116130.0 / 65536.0)

    out_rgb = np.stack((or_, og, ob), axis=-1)
    return np.clip(np.rint(out_rgb), 0, 255).astype(np.uint8)


