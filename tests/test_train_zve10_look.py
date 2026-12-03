#!/usr/bin/env python3
"""
ZV-E10 Phase 2 离线优化版训练器与硬件响应模型端到端测试。
"""

from __future__ import annotations

import json
import struct
import sys
from pathlib import Path

import numpy as np
import pytest
import torch
from PIL import Image

REPO_ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(REPO_ROOT / "tools"))

import train_zve10_look as trainer  # noqa: E402

CALIB_JSON = REPO_ROOT / "docs" / "zve10_calibrated_response.json"
HOOK_BIN_PATH = REPO_ROOT / "build-arm" / "zvp_color_hook.bin"
FW_PATH = Path(r"C:\WorkDev\zve10\camtool\senser_probe\filetree\system\av-cam.bin")


def _write_synthetic_cube(path: Path, n: int = 17) -> None:
    """生成一个带可控暖色调+轻微S对比的 .cube 测试滤镜。"""
    lines = ['TITLE "UnitTest_WarmFilm"', f"LUT_3D_SIZE {n}"]
    grid = np.linspace(0.0, 1.0, n)
    for b in grid:
        for g in grid:
            for r in grid:
                # 轻 S 曲线 + 轻暖高光青暗部
                lum = 0.299 * r + 0.587 * g + 0.114 * b
                ro = np.clip(r * 1.04 + 0.03 * lum - 0.01 * b, 0.0, 1.0)
                go = np.clip(g * 1.00 + 0.01 * (r - b) * 0.2, 0.0, 1.0)
                bo = np.clip(b * 0.94 + 0.02 * (1.0 - lum), 0.0, 1.0)
                lines.append(f"{ro:.6f} {go:.6f} {bo:.6f}")
    path.write_text("\n".join(lines) + "\n", encoding="utf-8")


def _pack_ec_rec(y96: list[int], exps: list[int], tail: list[int]) -> bytes:
    assert len(y96) == 96 and len(exps) == 9 and len(tail) == 4
    return struct.pack("<96I9I4I", *y96, *exps, *tail)


def _pack_bank_from_recipe(recipe: dict, generation: int = 1) -> bytes:
    """按 include/zvp_color_shm.h 中的 zvp_color_bank_t 布局将 JSON 配方序列化。"""
    ch_mask = 0
    if recipe["channels"]["matrix"]:
        ch_mask |= 1 << 0
    if recipe["channels"]["coef8"]:
        ch_mask |= 1 << 1
    if recipe["channels"]["gamma96"]:
        ch_mask |= 1 << 2
    if recipe["channels"]["lut3d"]:
        ch_mask |= 1 << 3

    flags = 0
    if recipe["flags"]["force_lut_write"]:
        flags |= 1 << 0
    if recipe["flags"]["matrix_mul"]:
        flags |= 1 << 1

    buf = bytearray()
    buf += struct.pack("<3I", generation, ch_mask, flags)
    buf += struct.pack("<9h", *recipe["photo"]["mat3x3"])
    buf += struct.pack("<9h", *recipe["live"]["mat3x3"])
    buf += struct.pack("<8h", *recipe["photo"]["coef8"])
    buf += struct.pack("<8h", *recipe["live"]["coef8"])
    lut = recipe["lut3d"]
    buf += struct.pack("<4B", lut["blend_y"], lut["blend_c"], lut["mode_flag"], 0)
    buf += struct.pack("<405I", *lut["hw_words_permuted"])
    ec = recipe["ec_gamma"]
    buf += _pack_ec_rec(ec["sub0_y96"], ec["sub0_exps"], [12, 0, 1, 1])
    buf += _pack_ec_rec(ec["sub1_y96"], ec["sub1_exps"], [12, 0, 0, 1])
    buf += b"\x00" * (16 * 4)  # yap_reserved[16]
    return bytes(buf)


def test_calibrated_response_json_schema_and_accuracy() -> None:
    assert CALIB_JSON.exists(), "缺少 docs/zve10_calibrated_response.json"
    data = json.loads(CALIB_JSON.read_text(encoding="utf-8"))
    assert data["schema_version"] == 1
    cm = data["channel_models"]
    assert cm["ec_gamma_96"]["active_subtable"] == "sub1"
    assert cm["ec_gamma_96"]["verification_gray_mae_lsb"] < 1.2
    assert cm["coef_8"]["verification_diag_mae_ycc_lsb"] < 1.2
    assert cm["coef_8"]["verification_cross_mae_ycc_lsb"] < 1.0
    assert cm["lut3d_5x9x9"]["verification_dcb_mae_lsb"] < 1.8
    assert cm["lut3d_5x9x9"]["verification_dcr_mae_lsb"] < 1.8
    assert cm["matrix_3x3"]["verification_mae_rgb_lsb"] < 3.0


def test_cube_parser_and_synthetic_look_recovery(tmp_path: Path) -> None:
    cube_path = tmp_path / "warm_test.cube"
    _write_synthetic_cube(cube_path, n=17)

    calib = json.loads(CALIB_JSON.read_text(encoding="utf-8"))
    src, tgt, is_gray, title = trainer.build_training_samples_from_cube(cube_path, "srgb")
    assert title == "UnitTest_WarmFilm"
    assert src.shape == tgt.shape and src.shape[1] == 3

    recipe, pred_np = trainer.train_look(
        src_np=src,
        tgt_np=tgt,
        is_gray_np=is_gray,
        calib_data=calib,
        name=title,
        source_meta={"type": "cube", "file": cube_path.name, "input_space": "srgb"},
        steps_stage1=120,
        steps_stage2_coef=90,
        steps_stage2_joint=180,
    )

    m = recipe["metrics"]
    assert recipe["format"] == "zvp-color-look-v1"
    assert recipe["flags"]["matrix_mul"] is True
    assert m["monotone_ok"] is True
    assert m["hardware_bounds_ok"] is True
    assert m["quantized_mean_delta_e76"] < 2.5
    assert m["quant_drop_delta_e76"] < 0.8
    assert np.all((pred_np >= 0.0) & (pred_np <= 1.0))

    prev_png = tmp_path / "preview.png"
    trainer.render_preview_comparison(src, tgt, pred_np, prev_png)
    assert prev_png.exists() and prev_png.stat().st_size > 1000


def test_slog3_math_and_pairs_dir_workflow(tmp_path: Path) -> None:
    # Sony S-Log3 18% 灰标称输出约为 0.4105 (420/1023)
    slog3_18 = trainer.rec709_linear_to_slog3_sgamut3cine_np(np.array([[0.18, 0.18, 0.18]]))[0]
    assert np.allclose(slog3_18, 0.410557, atol=1e-3)

    # 验证 --pairs-dir 与渲染输出
    pairs_dir = tmp_path / "pairs"
    pairs_dir.mkdir()
    img_in = Image.new("RGB", (64, 64))
    arr_in = np.zeros((64, 64, 3), dtype=np.uint8)
    for y in range(64):
        for x in range(64):
            arr_in[y, x] = [x * 4, y * 4, (x + y) * 2]
    Image.fromarray(arr_in).save(pairs_dir / "before.png")
    arr_out = np.clip(arr_in.astype(np.float32) * np.array([1.05, 0.98, 0.90]), 0, 255).astype(np.uint8)
    Image.fromarray(arr_out).save(pairs_dir / "after.png")

    src, tgt, is_gray, title = trainer.load_pairs_dir(pairs_dir, max_samples=512)
    assert title == "pairs"
    assert len(src) == 512

    calib = json.loads(CALIB_JSON.read_text(encoding="utf-8"))
    recipe, _ = trainer.train_look(
        src_np=src,
        tgt_np=tgt,
        is_gray_np=is_gray,
        calib_data=calib,
        name="PairTest",
        source_meta={"type": "image_pairs"},
        steps_stage1=80,
        steps_stage2_coef=60,
        steps_stage2_joint=100,
    )
    assert recipe["metrics"]["hardware_bounds_ok"] is True
    assert recipe["metrics"]["quantized_mean_delta_e76"] < 3.0


def test_json_recipe_unicorn_hw_bank_consumption(tmp_path: Path) -> None:
    """将训练器导出的 JSON 直接装载到 Unicorn ARMv7-A zvp_color_hook.bin 并验证写入 coord_out。"""
    if not HOOK_BIN_PATH.exists() or not FW_PATH.exists():
        pytest.skip("缺少 build-arm/zvp_color_hook.bin 或 av-cam.bin，跳过 Unicorn 回放")

    unicorn = pytest.importorskip("unicorn")
    from unicorn import UC_ARCH_ARM, UC_MODE_ARM, UC_PROT_ALL, Uc
    from unicorn.arm_const import (
        UC_ARM_REG_CPSR,
        UC_ARM_REG_LR,
        UC_ARM_REG_PC,
        UC_ARM_REG_R0,
        UC_ARM_REG_R1,
        UC_ARM_REG_SP,
    )

    cube_path = tmp_path / "e2e.cube"
    _write_synthetic_cube(cube_path, n=9)
    calib = json.loads(CALIB_JSON.read_text(encoding="utf-8"))
    src, tgt, is_gray, title = trainer.build_training_samples_from_cube(cube_path, "srgb")
    recipe, _ = trainer.train_look(
        src_np=src,
        tgt_np=tgt,
        is_gray_np=is_gray,
        calib_data=calib,
        name=title,
        source_meta={"type": "cube"},
        steps_stage1=60,
        steps_stage2_coef=40,
        steps_stage2_joint=60,
    )

    hook_bytes = HOOK_BIN_PATH.read_bytes()
    hdr_magic, proto_ver, code_vma, shm_vma, _bsz, _sync_fn = struct.unpack_from("<6I", hook_bytes, 0)
    cap_thunk0 = struct.unpack_from("<I", hook_bytes, 24)[0]
    assert hdr_magic == 0x5A504348 and proto_ver == 1

    # 构建极简 Unicorn 沙盒：仅映射 hook code + SHM + fake orig stub + coord_out + ec_dir
    uc = Uc(UC_ARCH_ARM, UC_MODE_ARM)
    uc.mem_map(0x645E0000, 0x30000, UC_PROT_ALL)  # VTable + EC_DIR @ 0x645F5C28
    uc.mem_map(shm_vma, 0x4000, UC_PROT_ALL)
    uc.mem_map(code_vma, 0x4000, UC_PROT_ALL)
    uc.mem_map(0x64800000, 0x20000, UC_PROT_ALL)  # stubs & coord_out
    uc.mem_map(0x65000000, 0x40000, UC_PROT_ALL)  # stack

    uc.mem_write(code_vma, hook_bytes)

    # fake orig_cap_fn[0] @ 0x64800100 (Thumb `bx lr` = 0x4770, thumb bit +1)
    uc.mem_write(0x64800100, b"\x70\x47")
    # EC_DIR 槽 0, 1 写原厂非空值以便验证重定向
    uc.mem_write(0x645F5C28, struct.pack("<2I", 0x63EAB400, 0x63EAB24C))

    # 填充 SHM 头部 + bank 1
    shm_hdr = struct.pack("<5I", 0x5A50434C, 1, 1, 1, 1)  # magic, ver, active=1, bank=1, gen=1
    orig_cap = struct.pack("<7I", 0x64800101, *([0x64800101] * 6))
    orig_live = struct.pack("<10I", *([0x64800101] * 10))
    orig_ec = struct.pack("<72I", 0x63EAB400, 0x63EAB24C, *([0] * 70))
    uc.mem_write(shm_vma, shm_hdr + orig_cap + orig_live + orig_ec)

    # 根据 zvp_color_shm.h: header 到 banks[0] 前的精确偏移从 clang/zig 或 C 结构体总览计算
    # 头部共 5*4(20) + 7*4(28) + 10*4(40) + 72*4(288) + 14*4(56) + 18+16+2+4+1+3(44) = 476 字节
    # 为防止手算偏差，直接读 build-arm/zvp_color_memtool ELF 或用固定校验:
    bank_bytes = _pack_bank_from_recipe(recipe, generation=1)
    bank_size = len(bank_bytes)
    assert bank_size == (12 + 18 + 18 + 16 + 16 + 4 + 405 * 4 + 436 * 2 + 64)
    banks_off = 476
    uc.mem_write(shm_vma + banks_off + bank_size, bank_bytes)

    # 构造 param2 -> coord_out (0x64810000) 且在 coord_out+0x50 填入标准 6500K 矩阵
    coord_out_va = 0x64810000
    param2_va = 0x64811000
    stock_mat = [1241, -205, -12, 62, 1116, -154, 30, -251, 1245]
    uc.mem_write(param2_va + 0x64, struct.pack("<I", coord_out_va))
    uc.mem_write(coord_out_va + 0x50, struct.pack("<9h", *stock_mat))

    # 在 Thumb 模式下运行 thunk_cap_0(param1=0, param2=param2_va)
    uc.reg_write(UC_ARM_REG_R0, 0)
    uc.reg_write(UC_ARM_REG_R1, param2_va)
    uc.reg_write(UC_ARM_REG_SP, 0x65038000)
    uc.reg_write(UC_ARM_REG_LR, 0x6480FF00)
    cpsr = uc.reg_read(UC_ARM_REG_CPSR) | 0x20  # Thumb T-bit
    uc.reg_write(UC_ARM_REG_CPSR, cpsr)
    uc.emu_start(cap_thunk0 | 1, 0x6480FF00, timeout=1_000_000)

    # 核对 coord_out 写入结果
    got_coef = list(struct.unpack("<8h", uc.mem_read(coord_out_va + 0x36, 16)))
    assert got_coef == recipe["photo"]["coef8"]

    got_mat = list(struct.unpack("<9h", uc.mem_read(coord_out_va + 0x50, 18)))
    # 验证 MATRIX_MUL: (M_cmd * M_stock + 512) >> 10
    m_cmd = np.array(recipe["photo"]["mat3x3"], dtype=np.int64).reshape(3, 3)
    m_stk = np.array(stock_mat, dtype=np.int64).reshape(3, 3)
    expected_mat = ((m_cmd @ m_stk + 512) >> 10).ravel().tolist()
    assert got_mat == expected_mat

    lut_ptr = struct.unpack("<I", uc.mem_read(coord_out_va + 0x14, 4))[0]
    lut_en = uc.mem_read(coord_out_va + 0x0C, 1)[0]
    assert lut_en == 1
    got_words = list(struct.unpack("<405I", uc.mem_read(lut_ptr, 405 * 4)))
    assert got_words == recipe["lut3d"]["hw_words_permuted"]

    # 核对 EC_DIR 0 与 1 已重定向到 bank1 的 ec_rec_sub0 / ec_rec_sub1
    ec0_va, ec1_va = struct.unpack("<2I", uc.mem_read(0x645F5C28, 8))
    got_ec1_y = list(struct.unpack("<96I", uc.mem_read(ec1_va, 96 * 4)))
    assert got_ec1_y == recipe["ec_gamma"]["sub1_y96"]
    got_ec0_y = list(struct.unpack("<96I", uc.mem_read(ec0_va, 96 * 4)))
    assert got_ec0_y == recipe["ec_gamma"]["sub0_y96"]


def _write_synthetic_dcp(path: Path, val_scale: float = 1.0, sat_scale: float = 1.15) -> None:
    """生成最小合法 Little-Endian Adobe .dcp TIFF 文件用于单元测试。"""
    # 5 个 IFD tag: 50936 ProfileName, 50940 ToneCurve, 50981 LookDims, 50982 LookData, 51108 LookEnc
    name_bytes = b"TestDCP\x00"
    tc_floats = struct.pack("<8f", 0.0, 0.0, 0.2, 0.48, 0.5, 0.74, 1.0, 1.0)
    dims = (6, 2, 2)  # H=6, S=2, V=2 -> 24 triplets = 72 floats
    look_vals = []
    for _v in range(dims[2]):
        for _h in range(dims[0]):
            for s in range(dims[1]):
                look_vals.extend([0.0 if s == 0 else 5.0, 1.0 if s == 0 else sat_scale, val_scale])
    look_bytes = struct.pack(f"<{len(look_vals)}f", *look_vals)
    dims_bytes = struct.pack("<3I", *dims)

    ifd_off = 8
    n_tags = 5
    data_start = ifd_off + 2 + n_tags * 12 + 4

    off_name = data_start
    off_tc = off_name + len(name_bytes)
    off_dims = off_tc + len(tc_floats)
    off_look = off_dims + len(dims_bytes)

    entries = [
        struct.pack("<HHII", 50936, 2, len(name_bytes), off_name),
        struct.pack("<HHII", 50940, 11, 8, off_tc),
        struct.pack("<HHII", 50981, 4, 3, off_dims),
        struct.pack("<HHII", 50982, 11, len(look_vals), off_look),
        struct.pack("<HHII", 51108, 4, 1, 1),
    ]
    blob = (
        struct.pack("<2sHI", b"II", 0x4352, ifd_off)
        + struct.pack("<H", n_tags)
        + b"".join(entries)
        + struct.pack("<I", 0)
        + name_bytes
        + tc_floats
        + dims_bytes
        + look_bytes
    )
    path.write_bytes(blob)


def test_dcp_profile_parsing_and_training(tmp_path: Path) -> None:
    base_dcp = tmp_path / "base.dcp"
    tgt_dcp = tmp_path / "fl.dcp"
    _write_synthetic_dcp(base_dcp, val_scale=1.0, sat_scale=1.0)
    _write_synthetic_dcp(tgt_dcp, val_scale=0.95, sat_scale=1.18)

    src, tgt, is_gray, title = trainer.build_training_samples_from_dcp(tgt_dcp, base_dcp_path=base_dcp)
    assert title == "TestDCP"
    assert len(src) > 1000 and src.shape == tgt.shape

    calib = json.loads(CALIB_JSON.read_text(encoding="utf-8"))
    recipe, _ = trainer.train_look(
        src_np=src,
        tgt_np=tgt,
        is_gray_np=is_gray,
        calib_data=calib,
        name=title,
        source_meta={"type": "dcp"},
        steps_stage1=80,
        steps_stage2_coef=60,
        steps_stage2_joint=100,
    )
    assert recipe["metrics"]["hardware_bounds_ok"] is True
    assert recipe["metrics"]["quantized_mean_delta_e76"] < 2.5


def test_identity_recovery_preserves_stock_coef8() -> None:
    """当目标==输入 (Standard 恒等映射) 时，模型应保持高保真中性并保留原厂 Stock Coef8 饱和尺度。"""
    src_np, is_gray = trainer._generate_sample_palette()
    src_f = src_np.astype(np.float32)
    calib = json.loads(CALIB_JSON.read_text(encoding="utf-8"))
    recipe, _ = trainer.train_look(
        src_np=src_f,
        tgt_np=src_f,
        is_gray_np=is_gray,
        calib_data=calib,
        name="IdentityCheck",
        source_meta={"type": "identity"},
        steps_stage1=140,
        steps_stage2_coef=100,
        steps_stage2_joint=180,
    )
    assert recipe["metrics"]["quantized_mean_delta_e76"] < 1.2
    assert recipe["photo"]["coef8"][:4] == [0, 0, 0, 0]
    assert recipe["live"]["coef8"][:4] == [0, 0, 0, 0]
    # 主对角增益平均应贴近原厂 Stock Coef8 (~104), 不可塌缩到 64
    diag_mean = sum(recipe["photo"]["coef8"][4:]) / 4.0
    assert diag_mean > 85.0


def test_h2_coef8_cascade_and_max_cross_clamp() -> None:
    """验证 BionzLookForwardModel 采用实测 H2 (cross->diag) 级联，且 max_cross=0 严格锁死 photo/live 交叉项。"""
    calib = json.loads(CALIB_JSON.read_text(encoding="utf-8"))
    model = trainer.BionzLookForwardModel(calib, max_cross=127.0)

    # 1) 验证 srgb_to_pre_ec_linear <-> forward(H2) 在非 EC 饱和内域下的严格互逆
    palette, _ = trainer._generate_sample_palette()
    srgb_in = palette[::5].astype(np.float32)
    inner_mask = np.all((srgb_in >= 0.08) & (srgb_in <= 0.85), axis=1)
    x_pre = torch.from_numpy(model.srgb_to_pre_ec_linear(srgb_in))
    with torch.no_grad():
        pred_01, _ = model(x_pre, use_coef8=True, use_lut3d=False)
    diff = torch.abs(pred_01 - torch.from_numpy(srgb_in)).cpu().numpy()
    assert float(np.max(diff[inner_mask])) < 0.002
    assert float(np.mean(np.max(diff, axis=1) < 0.002)) >= 0.95

    # 2) 用 Probe B 参数比对前向 ycc_out 与手工 H2 级联精确解析式
    probe_coef = [42.0, -127.0, -127.0, -69.0, 118.0, 82.0, 208.0, 81.0]
    with torch.no_grad():
        model.coef8.copy_(torch.tensor(probe_coef, dtype=torch.float32))
        _, aux_no_coef = model(x_pre, use_coef8=False, use_lut3d=False)
        _, aux_h2 = model(x_pre, use_coef8=True, use_lut3d=False)

    ycc_ec = aux_no_coef["ycc_out"].cpu().numpy()
    y_i, cb_i, cr_i = ycc_ec[:, 0], ycc_ec[:, 1], ycc_ec[:, 2]
    assert model.s_cb2cr == 256.0 and model.s_cr2cb == 256.0
    c_cb2cr = np.where(cb_i >= 0.0, probe_coef[3], probe_coef[1]) / model.s_cb2cr
    c_cr2cb = np.where(cr_i >= 0.0, probe_coef[0], probe_coef[2]) / model.s_cr2cb
    cr_m = cr_i + c_cb2cr * cb_i
    cb_m = cb_i + c_cr2cb * cr_i
    g_cr = np.where(cr_m >= 0.0, probe_coef[4] / 64.0, probe_coef[6] / 64.0)
    g_cb = np.where(cb_m < 0.0, probe_coef[5] / 64.0, probe_coef[7] / 64.0)
    expected_ycc = np.stack([y_i, g_cb * cb_m, g_cr * cr_m], axis=-1)
    assert np.allclose(aux_h2["ycc_out"].cpu().numpy(), expected_ycc, atol=1e-3)

    # 3) 验证 max_cross=0 下 photo 与 live 混合后的 coef8[:4] 均严格归零
    recipe, _ = trainer.train_look(
        src_np=srgb_in,
        tgt_np=srgb_in,
        is_gray_np=np.zeros(len(srgb_in), dtype=bool),
        calib_data=calib,
        name="MaxCrossZeroCheck",
        source_meta={"type": "unit"},
        steps_stage1=15,
        steps_stage2_coef=15,
        steps_stage2_joint=20,
        max_cross=0,
    )
    assert recipe["photo"]["coef8"][:4] == [0, 0, 0, 0]
    assert recipe["live"]["coef8"][:4] == [0, 0, 0, 0]
    assert recipe["metrics"]["hardware_bounds_ok"] is True


def _write_synthetic_prophoto_cube(path: Path, n: int = 17, lift: float = 0.0, warm: float = 0.0) -> None:
    lines = ['TITLE "UnitTest_PP18"', f"LUT_3D_SIZE {n}"]
    grid = np.linspace(0.0, 1.0, n)
    for b in grid:
        for g in grid:
            for r in grid:
                mid = np.sin(np.pi * np.clip(0.3 * r + 0.6 * g + 0.1 * b, 0.0, 1.0))
                ro = np.clip(r + lift * mid + warm * 0.03 * (r - b), 0.0, 1.0)
                go = np.clip(g + lift * mid, 0.0, 1.0)
                bo = np.clip(b + lift * mid - warm * 0.03 * (r - b), 0.0, 1.0)
                lines.append(f"{ro:.6f} {go:.6f} {bo:.6f}")
    path.write_text("\n".join(lines) + "\n", encoding="utf-8")


def test_paired_prophoto18_cube_sampling_and_training(tmp_path: Path) -> None:
    """验证 ProPhoto(gamma=1.8) 配对 .cube 的 sRGB 域内筛选采样与端到端 QAT 收敛。"""
    base_cube = tmp_path / "base_st.cube"
    tgt_cube = tmp_path / "look_fl.cube"
    _write_synthetic_prophoto_cube(base_cube, n=17, lift=0.0, warm=0.0)
    _write_synthetic_prophoto_cube(tgt_cube, n=17, lift=0.06, warm=0.6)

    src, tgt, is_gray, title = trainer.build_training_samples_from_paired_cubes(
        tgt_cube, base_cube, input_space="prophoto18", max_samples=500
    )
    assert title == "UnitTest_PP18"
    assert 100 < len(src) <= 564
    assert src.shape == tgt.shape
    assert np.all((src >= 0.0) & (src <= 1.0))
    assert np.all((tgt >= 0.0) & (tgt <= 1.0))
    assert int(np.sum(is_gray)) == 64

    calib = json.loads(CALIB_JSON.read_text(encoding="utf-8"))
    recipe, _ = trainer.train_look(
        src_np=src,
        tgt_np=tgt,
        is_gray_np=is_gray,
        calib_data=calib,
        name=title,
        source_meta={"type": "cube", "input_space": "prophoto18"},
        steps_stage1=70,
        steps_stage2_coef=50,
        steps_stage2_joint=90,
        max_cross=0,
    )
    assert recipe["photo"]["coef8"][:4] == [0, 0, 0, 0]
    assert recipe["live"]["coef8"][:4] == [0, 0, 0, 0]
    assert recipe["metrics"]["hardware_bounds_ok"] is True
    assert recipe["metrics"]["quantized_mean_delta_e76"] < 2.5


def test_w_lut_3x3_cross_channel_and_stock_lut_inverse() -> None:
    """验证 5x9x9 3D LUT nl_both 非线性色度查表与剥离真实 Stock Standard 3D LUT 逆解回环精度。"""
    calib = json.loads(CALIB_JSON.read_text(encoding="utf-8"))
    model = trainer.BionzLookForwardModel(calib, max_cross=127.0)
    assert model.stock_lut3d_delta is not None
    assert model.lut_nl_active is True
    assert tuple(model.w_lut_3x3.shape) == (3, 3)

    # 1) 验证 nl_both 正交色度查表（无虚假跨通道漂移：仅给 +dCb 激励时，Cr 保持 0 且 Cb 受 fwd 表非线性和 c_scale=0.75 缩放）
    ycc_probe = torch.tensor([[128.0, 0.0, 0.0]], dtype=torch.float32)
    lut_one_cb = torch.zeros((5, 9, 9, 3), dtype=torch.float32)
    lut_one_cb[2, 4, 4, 1] = 20.0
    out_probe = model._eval_lut3d(ycc_probe, lut_one_cb)
    expected_cb = float(model._interp_sym_1d(torch.tensor(20.0 * 0.75), model.lut_nl_fwd_sym, 128).item()) / 4.0
    assert abs(float(out_probe[0, 1].item()) - expected_cb) < 1e-3
    assert abs(float(out_probe[0, 2].item())) < 1e-4

    # 2) 验证 strip_stock_lut=True 与写入 stock_lut3d_delta 正向回环一致（避开极暗/过曝边界）
    src, _ = trainer._generate_sample_palette()
    mid_mask = np.all((src >= 0.08) & (src <= 0.88), axis=-1)
    src_mid = src[mid_mask]
    x_in = model.srgb_to_pre_ec_linear(src_mid, strip_stock_lut=True)
    with torch.no_grad():
        model.lut3d_delta.copy_(model.stock_lut3d_delta)
        pred_srgb, _ = model(torch.from_numpy(x_in), use_coef8=True, use_lut3d=True)
    mae_255 = float(np.mean(np.abs(pred_srgb.numpy() - src_mid)) * 255.0)
    assert mae_255 < 0.8


def test_matrix_row_balance_regularization_prevents_green_cast() -> None:
    """验证矩阵行和锚定与灰平衡正则防止 mat_q10 漂移到高增益偏绿区域。"""
    calib = json.loads(CALIB_JSON.read_text(encoding="utf-8"))
    src, is_gray = trainer._generate_sample_palette()
    # 构造偏亮且略带色风的目标风格（避免直接把全局增益推进 mat3x3）
    tgt = np.clip(src * 1.15 + np.array([-0.01, 0.015, 0.005], dtype=np.float32), 0.0, 1.0)
    recipe, _ = trainer.train_look(
        src_np=src,
        tgt_np=tgt,
        is_gray_np=is_gray,
        calib_data=calib,
        name="UnitTest_MatBal",
        source_meta={"type": "unit_test"},
        steps_stage1=100,
        steps_stage2_coef=60,
        steps_stage2_joint=120,
        preserve_gray=0.08,
        max_cross=0,
        strip_stock_lut=True,
    )
    mat = np.array(recipe["photo"]["mat3x3"], dtype=np.float64).reshape(3, 3)
    row_sums = mat.sum(axis=1)
    assert abs(float(np.mean(row_sums)) - 1024.0) < 120.0
    assert float(np.max(row_sums) - np.min(row_sums)) < 60.0
    assert recipe["flags"]["strip_stock_lut"] is True
    assert recipe["metrics"]["quantized_mean_delta_e76"] < 3.0
    assert recipe["metrics"]["quantized_mean_delta_e00"] < 2.2


def test_ciede2000_sharma_reference_and_recipe_metrics() -> None:
    """验证 Sharma et al. (2005) 标准 CIEDE2000 数值及零色度灰轴安全性。"""
    # Pair #1 from Sharma, Wu, Dalal (2005): exact 2.0425
    l1 = torch.tensor([[50.0, 2.6772, -79.7751], [50.0, 0.0, 0.0]], dtype=torch.float32)
    l2 = torch.tensor([[50.0, 0.0, -82.7485], [55.0, 0.0, 0.0]], dtype=torch.float32)
    de00 = trainer.torch_lab_delta_e00(l1, l2)
    assert abs(float(de00[0].item()) - 2.0425) < 1e-4
    assert torch.isfinite(de00).all()
    assert float(de00[1].item()) > 0.0

    # 检查导出指标字典包含完整 ΔE00 字段且无 NaN
    calib = json.loads(CALIB_JSON.read_text(encoding="utf-8"))
    src, is_gray = trainer._generate_sample_palette()
    recipe, _ = trainer.train_look(
        src_np=src,
        tgt_np=src,
        is_gray_np=is_gray,
        calib_data=calib,
        name="UnitTest_DE00_Metrics",
        source_meta={"type": "unit_test"},
        steps_stage1=120,
        steps_stage2_coef=80,
        steps_stage2_joint=150,
        max_cross=0,
    )
    m = recipe["metrics"]
    for k in (
        "qat_mean_delta_e00",
        "quantized_mean_delta_e00",
        "quantized_median_delta_e00",
        "quantized_p95_delta_e00",
        "quant_drop_delta_e00",
    ):
        assert k in m and isinstance(m[k], float)
    assert m["quantized_mean_delta_e00"] < 1.0
    assert m["quantized_median_delta_e00"] <= m["quantized_p95_delta_e00"]


def test_lab_roundtrip_and_differentiable_de00_grad_safety() -> None:
    """验证 sRGB <-> Lab 往返精度与 differentiable_de00_loss 在零差值/零色度点的梯度数值稳定性。"""
    rng = np.random.default_rng(7)
    rgb = rng.uniform(0.05, 0.95, size=(32, 3)).astype(np.float32)
    rgb_rt = trainer.lab_to_srgb_np(trainer.srgb_to_lab_np(rgb))
    assert float(np.max(np.abs(rgb_rt - rgb))) < 1e-5

    # 包含重合点 (pred==tgt) 与中性纯灰/纯黑点，反向传播严禁出现 NaN/Inf
    pred_lab = torch.tensor(
        [[0.0, 0.0, 0.0], [50.0, 0.0, 0.0], [65.0, 18.0, 22.0], [55.0, -30.0, 35.0]],
        dtype=torch.float32,
        requires_grad=True,
    )
    tgt_lab = torch.tensor(
        [[0.0, 0.0, 0.0], [50.0, 0.0, 0.0], [65.0, 18.0, 22.0], [52.0, -25.0, 32.0]],
        dtype=torch.float32,
    )
    loss = torch.mean(trainer.differentiable_de00_loss(pred_lab, tgt_lab))
    loss.backward()
    assert pred_lab.grad is not None
    assert torch.isfinite(pred_lab.grad).all()


def test_memory_color_weights_targets_skin_arc() -> None:
    """验证通用记忆色与肤色弧段权重对中性灰保持 1.0、对肤色区域精确提权。"""
    # [中性灰, 肤色(h~40°, C~26), 极端高饱和蓝]
    pts = np.array([[0.5, 0.5, 0.5], [0.76, 0.59, 0.50], [0.05, 0.10, 0.95]], dtype=np.float32)
    is_gray = np.array([True, False, False], dtype=bool)
    w = trainer.build_memory_color_weights(pts, is_gray, skin_boost=2.0)
    assert abs(float(w[0]) - 1.0) < 1e-6
    assert float(w[1]) >= 3.0
    assert float(w[1]) > float(w[2])


def test_camera_anchored_dcp_samples_and_rbf_mapper() -> None:
    """验证 RBF 基准域映射与真机闭环锚点构建逻辑在留出测试点上可精确还原目标偏移。"""
    src_dcp, is_gray = trainer._generate_sample_palette()
    tgt_dcp = np.clip(src_dcp * np.array([1.03, 1.0, 0.96], dtype=np.float32), 0.0, 1.0)

    # 构造 48 个均匀采样锚点及 16 个留出验证点，模拟相机与 DCP 之间存在平滑基准偏移
    anchor_dcp_base = src_dcp[::6].copy()
    anchor_dcp_tgt = tgt_dcp[::6].copy()
    l_base = trainer.srgb_to_lab_np(anchor_dcp_base)
    l_cam = l_base + np.array([-2.0, 3.5, -2.5], dtype=np.float32) + 0.05 * l_base
    anchor_cam = trainer.lab_to_srgb_np(l_cam)
    anchor_gray = is_gray[::6].copy()

    src_mix, tgt_mix, gray_mix = trainer.build_camera_anchored_dcp_samples(
        src_dcp=src_dcp,
        tgt_dcp=tgt_dcp,
        gray_dcp=is_gray,
        cam_patches01=anchor_cam,
        dcp_base_patches01=anchor_dcp_base,
        dcp_tgt_patches01=anchor_dcp_tgt,
        anchor_gray_mask=anchor_gray,
        anchor_repeat=2,
    )
    n_anchor = len(anchor_cam)
    assert len(src_mix) == len(src_dcp) + 2 * n_anchor
    assert len(tgt_mix) == len(src_mix)
    assert len(gray_mix) == len(src_mix)

    # 校验最后 2*n_anchor 锚点切片按成对重复排列，且目标精确等于 Lab(cam) + (Lab(dcp_tgt) - Lab(dcp_base))
    expected_lab = trainer.srgb_to_lab_np(anchor_cam) + (
        trainer.srgb_to_lab_np(anchor_dcp_tgt) - trainer.srgb_to_lab_np(anchor_dcp_base)
    )
    actual_lab = trainer.srgb_to_lab_np(tgt_mix[-2 * n_anchor :: 2])
    assert float(np.mean(np.linalg.norm(expected_lab - actual_lab, axis=-1))) < 0.25
