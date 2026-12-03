#!/usr/bin/env python3
"""pack_zplook.py 单元测试：校验 .bank (2640B) 与 ZPLOOK01 (.zplook) 打包、校验和边界保护。"""

from __future__ import annotations

import json
import struct
import sys
import zlib
from pathlib import Path

import pytest

ROOT_DIR = Path(__file__).resolve().parents[1]
TOOLS_DIR = ROOT_DIR / "tools"
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

import pack_zplook as pz  # noqa: E402


def _make_valid_recipe(name: str = "TestLook") -> dict:
    sub0_y = [min(65500, i * 680) for i in range(96)]
    sub1_y = [min(65500, i * 690) for i in range(96)]
    exps = [2, 2, 3, 4, 4, 4, 4, 3, 3]
    assert sum(1 << e for e in exps) == 96
    return {
        "format": "zvp-color-look-v1",
        "name": name,
        "channels": {"matrix": True, "coef8": True, "gamma96": True, "lut3d": True},
        "flags": {"matrix_mul": True, "force_lut_write": False},
        "photo": {
            "mat3x3": [1024, 12, -8, -5, 1030, 4, 2, -6, 1018],
            "coef8": [-30, -45, -107, 11, 95, 90, 141, 89],
        },
        "live": {
            "mat3x3": [1020, 10, -6, -4, 1028, 3, 1, -5, 1016],
            "coef8": [-28, -42, -100, 10, 92, 88, 138, 87],
        },
        "lut3d": {
            "blend_y": 32,
            "blend_c": 28,
            "mode_flag": 1,
            "bypass_hi": 0,
            "hw_words_permuted": [0x00010203 for _ in range(405)],
        },
        "ec_gamma": {
            "sub0_y96": sub0_y,
            "sub1_y96": sub1_y,
            "sub0_exps": exps,
            "sub1_exps": [2, 2, 3, 4, 4, 4, 3, 3, 4],
        },
    }


def test_pack_bank_round_trip() -> None:
    recipe = _make_valid_recipe()
    bank = pz.pack_bank_bytes(recipe, generation=7)
    assert len(bank) == pz.ZVP_BANK_SIZE == 2640

    gen, ch_mask, flags = struct.unpack_from("<III", bank, 0)
    assert gen == 7
    assert ch_mask == (pz.CH_MATRIX | pz.CH_COEF8 | pz.CH_GAMMA96 | pz.CH_LUT3D)
    assert flags == pz.FLAG_MATRIX_MUL

    p_mat = list(struct.unpack_from("<9h", bank, 12))
    l_mat = list(struct.unpack_from("<9h", bank, 30))
    p_coef = list(struct.unpack_from("<8h", bank, 48))
    l_coef = list(struct.unpack_from("<8h", bank, 64))
    by, bc, mf, bh = struct.unpack_from("<4B", bank, 80)
    lut_words = list(struct.unpack_from("<405I", bank, 84))
    sub0_y = list(struct.unpack_from("<96I", bank, 1704))
    sub0_meta = struct.unpack_from("<9I4I", bank, 1704 + 384)
    sub1_y = list(struct.unpack_from("<96I", bank, 2140))
    sub1_meta = struct.unpack_from("<9I4I", bank, 2140 + 384)

    assert p_mat == recipe["photo"]["mat3x3"]
    assert l_mat == recipe["live"]["mat3x3"]
    assert p_coef == recipe["photo"]["coef8"]
    assert l_coef == recipe["live"]["coef8"]
    assert (by, bc, mf, bh) == (32, 28, 1, 0)
    assert lut_words == recipe["lut3d"]["hw_words_permuted"]
    assert sub0_y == recipe["ec_gamma"]["sub0_y96"]
    assert list(sub0_meta[:9]) == recipe["ec_gamma"]["sub0_exps"]
    assert sub0_meta[9:] == (12, 0, 1, 1)
    assert sub1_y == recipe["ec_gamma"]["sub1_y96"]
    assert list(sub1_meta[:9]) == recipe["ec_gamma"]["sub1_exps"]
    assert sub1_meta[9:] == (12, 0, 0, 1)


def test_pack_zplook_bundle_and_crc(tmp_path: Path) -> None:
    r1_path = tmp_path / "r1.json"
    r2_path = tmp_path / "r2.json"
    r1_path.write_text(json.dumps(_make_valid_recipe("R1")), encoding="utf-8")
    r2_path.write_text(json.dumps(_make_valid_recipe("R2")), encoding="utf-8")

    spec = [
        {"json": str(r1_path), "id": "look-one", "name": "LookOne", "short": "L1", "adjust": [1, -2, 0, 3, 1, 8]},
        {"json": str(r2_path), "id": "look-two", "name": "LookTwo", "short": "L2"},
    ]
    blob = pz.pack_zplook_bundle(spec)
    assert len(blob) == 24 + 2 * 2604 + 4

    magic, ver, count, entry_sz, flags = struct.unpack_from("<8sIIII", blob, 0)
    assert magic == b"ZPLOOK01"
    assert ver == 1 and count == 2 and entry_sz == 2604 and flags == 0
    assert struct.unpack_from("<I", blob, len(blob) - 4)[0] == (zlib.crc32(blob[:-4]) & 0xFFFFFFFF)

    for idx in range(count):
        e = blob[24 + idx * 2604 : 24 + (idx + 1) * 2604]
        assert struct.unpack_from("<I", e, 2600)[0] == (zlib.crc32(e[:2600]) & 0xFFFFFFFF)


def test_builtin_zplook_assets_valid() -> None:
    for rel, expect_cnt in (
        ("assets/lut/zvp_default.zplook", 56),
        ("assets/lut/zvp_fuji12.zplook", 12),
        ("assets/lut/zvp_arri10.zplook", 10),
    ):
        path = ROOT_DIR / rel
        assert path.exists(), f"缺少内置资源: {path}"
        blob = path.read_bytes()
        magic, ver, cnt, entry_sz, _ = struct.unpack_from("<8sIIII", blob, 0)
        assert magic == b"ZPLOOK01"
        assert ver == 1
        assert cnt == expect_cnt
        assert entry_sz == 2604
        assert len(blob) == 24 + expect_cnt * 2604 + 4
        assert struct.unpack_from("<I", blob, len(blob) - 4)[0] == (zlib.crc32(blob[:-4]) & 0xFFFFFFFF)
        for i in range(cnt):
            e = blob[24 + i * 2604 : 24 + (i + 1) * 2604]
            assert struct.unpack_from("<I", e, 2600)[0] == (zlib.crc32(e[:2600]) & 0xFFFFFFFF)


def test_reject_invalid_recipes_and_specs(tmp_path: Path) -> None:
    bad_mono = _make_valid_recipe()
    bad_mono["ec_gamma"]["sub0_y96"][5] = bad_mono["ec_gamma"]["sub0_y96"][4] - 1
    with pytest.raises(ValueError, match="单调"):
        pz.pack_bank_bytes(bad_mono)

    bad_mat = _make_valid_recipe()
    bad_mat["photo"]["mat3x3"][0] = 5000
    with pytest.raises(ValueError, match="mat3x3"):
        pz.pack_bank_bytes(bad_mat)

    bad_coef = _make_valid_recipe()
    bad_coef["live"]["coef8"][5] = -1
    with pytest.raises(ValueError, match="coef8"):
        pz.pack_bank_bytes(bad_coef)

    bad_lut = _make_valid_recipe()
    bad_lut["lut3d"]["hw_words_permuted"][0] = 0x800000
    with pytest.raises(ValueError, match="lut3d"):
        pz.pack_bank_bytes(bad_lut)

    valid_json = tmp_path / "valid.json"
    valid_json.write_text(json.dumps(_make_valid_recipe()), encoding="utf-8")

    with pytest.raises(ValueError, match="重复"):
        pz.pack_zplook_bundle([
            {"json": str(valid_json), "id": "dup", "name": "A", "short": "A"},
            {"json": str(valid_json), "id": "dup", "name": "B", "short": "B"},
        ])

    with pytest.raises(ValueError, match="条目数量"):
        pz.pack_zplook_bundle([
            {"json": str(valid_json), "id": f"id-{i}", "name": f"N{i}", "short": f"S{i}"}
            for i in range(pz.ZPLOOK_MAX_LOOKS + 1)
        ])

    with pytest.raises(ValueError, match="default_adjust"):
        pz.pack_zplook_entry(_make_valid_recipe(), "bad-adj", "BadAdj", "BA", (0, 0, 0, 0, 0, 0))
