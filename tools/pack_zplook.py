#!/usr/bin/env python3
"""
ZV-E10 净室自主双格式色彩滤镜打包工具 (GPL-3.0)。

支持格式：
  1. 单滤镜硬件参数块 (.bank, 2640 bytes, 严格对齐 zvp_color_bank_t)
  2. 集合包 (.zplook, ZPLOOK01, 24B header + N * 2604B entries + 4B CRC32, N <= 24)
  3. 嵌入式 C 内置集合包头文件 (include/zvp_zplook_builtins.h)
"""

from __future__ import annotations

import argparse
import json
import struct
import zlib
from pathlib import Path
from typing import Any

ZPLOOK_MAGIC = b"ZPLOOK01"
ZPLOOK_VERSION = 1
ZPLOOK_MAX_LOOKS = 64
ZPLOOK_HEADER_SIZE = 24
ZPLOOK_ENTRY_SIZE = 2604
ZVP_BANK_SIZE = 2640

FLAG_FORCE_LUT_WRITE = 1 << 0
FLAG_MATRIX_MUL = 1 << 1

CH_MATRIX = 1 << 0
CH_COEF8 = 1 << 1
CH_GAMMA96 = 1 << 2
CH_LUT3D = 1 << 3


def _pack_fixed_utf8(text: str, size: int, field_name: str) -> bytes:
    raw = text.encode("utf-8")
    if len(raw) == 0:
        raise ValueError(f"{field_name} 不能为空")
    if len(raw) >= size:
        raise ValueError(f"{field_name} UTF-8 字节长度超出上限 ({len(raw)} >= {size}): {text!r}")
    return raw + b"\x00" * (size - len(raw))


def validate_recipe(recipe: dict[str, Any]) -> None:
    if recipe.get("format") != "zvp-color-look-v1":
        raise ValueError(f"不支持的滤镜 JSON 格式: {recipe.get('format')!r}")

    for side in ("photo", "live"):
        mat = recipe[side]["mat3x3"]
        coef = recipe[side]["coef8"]
        if len(mat) != 9 or any(int(v) < -4096 or int(v) > 4096 for v in mat):
            raise ValueError(f"{side}.mat3x3 越界: {mat}")
        if len(coef) != 8:
            raise ValueError(f"{side}.coef8 长度必须为 8")
        if any(int(v) < -127 or int(v) > 127 for v in coef[:4]):
            raise ValueError(f"{side}.coef8[:4] 越界 [-127..127]: {coef[:4]}")
        if any(int(v) < 0 or int(v) > 255 for v in coef[4:]):
            raise ValueError(f"{side}.coef8[4:] 越界 [0..255]: {coef[4:]}")

    ec = recipe["ec_gamma"]
    for sub_k, exps_k in (("sub0_y96", "sub0_exps"), ("sub1_y96", "sub1_exps")):
        y = ec[sub_k]
        exps = ec[exps_k]
        if len(y) != 96 or any(int(v) < 0 or int(v) > 65500 for v in y):
            raise ValueError(f"ec_gamma.{sub_k} 越界 [0..65500]")
        if any(int(y[i]) < int(y[i - 1]) for i in range(1, 96)):
            raise ValueError(f"ec_gamma.{sub_k} 非单调递增")
        if len(exps) != 9 or sum(1 << int(e) for e in exps) != 96:
            raise ValueError(f"ec_gamma.{exps_k} 非法: {exps}")

    lut = recipe["lut3d"]
    words = lut["hw_words_permuted"]
    if len(words) != 405 or any((int(w) & ~0x007F7F7F) != 0 for w in words):
        raise ValueError("lut3d.hw_words_permuted 格式非法")


def _extract_hw_fields(recipe: dict[str, Any]) -> dict[str, Any]:
    validate_recipe(recipe)
    ch = recipe.get("channels", {})
    ch_mask = (
        (CH_MATRIX if ch.get("matrix", True) else 0)
        | (CH_COEF8 if ch.get("coef8", True) else 0)
        | (CH_GAMMA96 if ch.get("gamma96", True) else 0)
        | (CH_LUT3D if ch.get("lut3d", True) else 0)
    )
    fl = recipe.get("flags", {})
    flags = (FLAG_MATRIX_MUL if fl.get("matrix_mul", True) else 0) | (
        FLAG_FORCE_LUT_WRITE if fl.get("force_lut_write", False) else 0
    )
    lut = recipe["lut3d"]
    ec = recipe["ec_gamma"]
    return {
        "ch_mask": ch_mask,
        "flags": flags,
        "photo_mat": [int(v) for v in recipe["photo"]["mat3x3"]],
        "live_mat": [int(v) for v in recipe["live"]["mat3x3"]],
        "photo_coef": [int(v) for v in recipe["photo"]["coef8"]],
        "live_coef": [int(v) for v in recipe["live"]["coef8"]],
        "lut_blend_y": int(lut.get("blend_y", 32)),
        "lut_blend_c": int(lut.get("blend_c", 32)),
        "lut_mode_flag": int(lut.get("mode_flag", 1)),
        "lut_bypass_hi": int(lut.get("bypass_hi", 0)),
        "lut_words": [int(w) for w in lut["hw_words_permuted"]],
        "sub0_y96": [int(v) for v in ec["sub0_y96"]],
        "sub1_y96": [int(v) for v in ec["sub1_y96"]],
        "sub0_exps": [int(v) for v in ec["sub0_exps"]],
        "sub1_exps": [int(v) for v in ec["sub1_exps"]],
    }


def pack_bank_bytes(recipe: dict[str, Any], generation: int = 1) -> bytes:
    """将单滤镜 JSON 打包为 2640 字节 zvp_color_bank_t 二进制。"""
    f = _extract_hw_fields(recipe)
    buf = bytearray(ZVP_BANK_SIZE)
    struct.pack_into("<III", buf, 0, generation, f["ch_mask"], f["flags"])
    struct.pack_into("<9h", buf, 12, *f["photo_mat"])
    struct.pack_into("<9h", buf, 30, *f["live_mat"])
    struct.pack_into("<8h", buf, 48, *f["photo_coef"])
    struct.pack_into("<8h", buf, 64, *f["live_coef"])
    struct.pack_into("<4B", buf, 80, f["lut_blend_y"], f["lut_blend_c"], f["lut_mode_flag"], f["lut_bypass_hi"])
    struct.pack_into("<405I", buf, 84, *f["lut_words"])

    # ec_rec_sub0 @ offset 1704 (96*4 + 9*4 + 4*4 = 436 bytes)
    struct.pack_into("<96I", buf, 1704, *f["sub0_y96"])
    struct.pack_into("<9I", buf, 1704 + 384, *f["sub0_exps"])
    struct.pack_into("<4I", buf, 1704 + 420, 12, 0, 1, 1)

    # ec_rec_sub1 @ offset 2140
    struct.pack_into("<96I", buf, 2140, *f["sub1_y96"])
    struct.pack_into("<9I", buf, 2140 + 384, *f["sub1_exps"])
    struct.pack_into("<4I", buf, 2140 + 420, 12, 0, 0, 1)

    assert len(buf) == ZVP_BANK_SIZE
    return bytes(buf)


def pack_zplook_entry(
    recipe: dict[str, Any],
    look_id: str,
    name: str,
    short_name: str,
    default_adjust: tuple[int, int, int, int, int, int] = (0, 0, 0, 0, 0, 10),
) -> bytes:
    """将单滤镜打包为 2604 字节 ZPLOOK01 条目。"""
    f = _extract_hw_fields(recipe)
    contrast, saturation, highlights, shadows, fade, strength10 = default_adjust
    if not (
        -9 <= contrast <= 9
        and -9 <= saturation <= 9
        and -9 <= highlights <= 9
        and -9 <= shadows <= 9
        and 0 <= fade <= 9
        and 1 <= strength10 <= 20
    ):
        raise ValueError(f"default_adjust 参数越界: {default_adjust}")

    buf = bytearray(ZPLOOK_ENTRY_SIZE)
    buf[0:32] = _pack_fixed_utf8(look_id, 32, "look_id")
    buf[32:96] = _pack_fixed_utf8(name, 64, "name")
    buf[96:104] = _pack_fixed_utf8(short_name, 8, "short_name")
    struct.pack_into("<bbbbBB2B", buf, 104, contrast, saturation, highlights, shadows, fade, strength10, 0, 0)
    struct.pack_into("<II", buf, 112, f["ch_mask"], f["flags"])
    struct.pack_into("<9h", buf, 120, *f["photo_mat"])
    struct.pack_into("<9h", buf, 138, *f["live_mat"])
    struct.pack_into("<8h", buf, 156, *f["photo_coef"])
    struct.pack_into("<8h", buf, 172, *f["live_coef"])
    struct.pack_into("<4B", buf, 188, f["lut_blend_y"], f["lut_blend_c"], f["lut_mode_flag"], f["lut_bypass_hi"])
    struct.pack_into("<405I", buf, 192, *f["lut_words"])
    struct.pack_into("<96I", buf, 1812, *f["sub0_y96"])
    struct.pack_into("<96I", buf, 2196, *f["sub1_y96"])
    struct.pack_into("<9B9B2B", buf, 2580, *f["sub0_exps"], *f["sub1_exps"], 0, 0)

    entry_crc = zlib.crc32(buf[:2600]) & 0xFFFFFFFF
    struct.pack_into("<I", buf, 2600, entry_crc)
    return bytes(buf)


def pack_zplook_bundle(entries_spec: list[dict[str, Any]]) -> bytes:
    """将多条 {json_path, id, name, short_name, [adjust]} 规格打包为 .zplook 二进制集合包。"""
    if not (1 <= len(entries_spec) <= ZPLOOK_MAX_LOOKS):
        raise ValueError(f"条目数量必须介于 1..{ZPLOOK_MAX_LOOKS} 之间，当前={len(entries_spec)}")

    seen_ids: set[str] = set()
    body = bytearray()
    header = struct.pack(
        "<8sIIII",
        ZPLOOK_MAGIC,
        ZPLOOK_VERSION,
        len(entries_spec),
        ZPLOOK_ENTRY_SIZE,
        0,
    )
    assert len(header) == ZPLOOK_HEADER_SIZE
    body.extend(header)

    for item in entries_spec:
        lid = str(item["id"])
        if lid in seen_ids:
            raise ValueError(f"重复 look_id: {lid}")
        seen_ids.add(lid)
        recipe = json.loads(Path(item["json"]).read_text(encoding="utf-8"))
        name = str(item.get("name") or recipe.get("name") or lid)
        short_name = str(item.get("short") or name[:4])
        adj = tuple(item.get("adjust", [0, 0, 0, 0, 0, 10]))
        body.extend(pack_zplook_entry(recipe, lid, name, short_name, adj))  # type: ignore[arg-type]

    bundle_crc = zlib.crc32(body) & 0xFFFFFFFF
    body.extend(struct.pack("<I", bundle_crc))
    return bytes(body)


def format_c_array(name: str, data: bytes) -> str:
    lines = [f"#define {name.upper()}_SIZE {len(data)}u", f"static const uint8_t {name}[{len(data)}] = {{"]
    for off in range(0, len(data), 16):
        chunk = ", ".join(f"0x{b:02x}" for b in data[off : off + 16])
        lines.append(f"    {chunk},")
    lines.append("};")
    return "\n".join(lines)


def write_builtins_header(
    default_bytes: bytes,
    fuji12_bytes: bytes,
    out_h: Path,
    arri10_bytes: bytes | None = None,
) -> None:
    parts = [
        "#ifndef ZVP_ZPLOOK_BUILTINS_H",
        "#define ZVP_ZPLOOK_BUILTINS_H",
        "",
        "/* 自动生成文件 — 由 tools/pack_zplook.py 基于净室自研滤镜构建 (GPL-3.0) */",
        "#include <stdint.h>",
        "#include <stddef.h>",
        "",
        format_c_array("g_zvp_zplook_default_blob", default_bytes),
        "",
        format_c_array("g_zvp_zplook_fuji12_blob", fuji12_bytes),
    ]
    if arri10_bytes is not None:
        parts.extend(["", format_c_array("g_zvp_zplook_arri10_blob", arri10_bytes)])
    parts.extend(["", "#endif /* ZVP_ZPLOOK_BUILTINS_H */", ""])
    out_h.parent.mkdir(parents=True, exist_ok=True)
    out_h.write_text("\n".join(parts), encoding="utf-8", newline="\n")


def main() -> int:
    parser = argparse.ArgumentParser(description="ZV-E10 自主双格式滤镜打包工具 (.bank / .zplook)")
    sub = parser.add_subparsers(dest="cmd", required=True)

    p_bank = sub.add_parser("bank", help="将单个滤镜 JSON 打包为 2640B .bank")
    p_bank.add_argument("input_json", type=Path)
    p_bank.add_argument("--out", type=Path, required=True)
    p_bank.add_argument("--gen", type=int, default=1)

    p_bnd = sub.add_parser("bundle", help="按清单 JSON 打包 .zplook 集合包")
    p_bnd.add_argument("manifest", type=Path, help="包含 [{json, id, name, short, adjust?}] 列表的清单文件")
    p_bnd.add_argument("--out", type=Path, required=True)

    p_hdr = sub.add_parser("builtins-header", help="根据默认、富士12与阿莱10 .zplook 生成 C 头文件")
    p_hdr.add_argument("--default", type=Path, required=True)
    p_hdr.add_argument("--fuji12", type=Path, required=True)
    p_hdr.add_argument("--arri10", type=Path, default=None)
    p_hdr.add_argument("--out", type=Path, required=True)

    args = parser.parse_args()
    if args.cmd == "bank":
        recipe = json.loads(args.input_json.read_text(encoding="utf-8"))
        blob = pack_bank_bytes(recipe, generation=args.gen)
        args.out.parent.mkdir(parents=True, exist_ok=True)
        args.out.write_bytes(blob)
        print(f"OK packed bank: {args.out} ({len(blob)}B)")
        return 0

    if args.cmd == "bundle":
        spec = json.loads(args.manifest.read_text(encoding="utf-8"))
        blob = pack_zplook_bundle(spec)
        args.out.parent.mkdir(parents=True, exist_ok=True)
        args.out.write_bytes(blob)
        print(f"OK packed zplook: {args.out} ({len(spec)} looks, {len(blob)}B)")
        return 0

    if args.cmd == "builtins-header":
        d_bytes = args.default.read_bytes()
        f_bytes = args.fuji12.read_bytes()
        a_bytes = args.arri10.read_bytes() if args.arri10 else None
        write_builtins_header(d_bytes, f_bytes, args.out, arri10_bytes=a_bytes)
        print(
            f"OK generated C builtins header: {args.out} "
            f"(def={len(d_bytes)}B, fuji12={len(f_bytes)}B, arri10={len(a_bytes) if a_bytes else 0}B)"
        )
        return 0

    return 1


if __name__ == "__main__":
    raise SystemExit(main())
