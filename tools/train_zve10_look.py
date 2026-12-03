#!/usr/bin/env python3
"""
ZV-E10 Phase 2 净室离线色彩滤镜训练器（5 项优化完全体）。

基于实测硬件标定模型 (docs/zve10_calibrated_response.json)，通过 PyTorch 可微物理管道与
QAT/STE 量化感知训练，将外部 `.cube` 3D LUT（支持 sRGB / S-Log3 / Linear 输入域）或
成对参考图目录拟合为 ZV-E10 原生四通道参数，并导出自主单滤镜 JSON 配方 (zvp-color-look-v1)。

核心优化：
  1. 实机标定可微前向引擎 (Linear -> Q10 Matrix -> 96-knot EC sub1 -> BT.601 -> 8-Coef -> 5x9x9 3D LUT)
  2. 两阶段求解 (Stage 1 全局 Matrix+Gamma 初始化 -> Stage 2 8-Coef+3D LUT 联合精细拟合)
  3. CIELAB ΔE 感知损失 + 灰轴中性正则 + 严格单调增惩罚 + 3D LUT 三维拉普拉斯平滑 + 能量前置惩罚
  4. QAT + Straight-Through Estimator (STE) 整型量化与硬件上下界钳位感知训练
  5. 分离 photo/live 输出、0x63ED54FE 硬件字预置换及离线前后对比图生成
"""

from __future__ import annotations

import argparse
import colorsys
import json
import math
import struct
from pathlib import Path
from typing import Any

import numpy as np
import torch
import torch.nn as nn
import torch.nn.functional as F
from PIL import Image, ImageDraw

REPO_ROOT = Path(__file__).resolve().parent.parent
DEFAULT_CALIB_JSON = REPO_ROOT / "docs" / "zve10_calibrated_response.json"


# ============================================================================
# 1. 辅助函数：颜色空间、S-Log3、CIELAB、Cube 读取与采样
# ============================================================================

def ste_round_clamp(x: torch.Tensor, vmin: float, vmax: float) -> torch.Tensor:
    """量化感知 STE：前向执行严格 clamp + round，反向梯度直通。"""
    xc = torch.clamp(x, vmin, vmax)
    xq = torch.round(xc)
    return xc + (xq - xc).detach()


def srgb_to_linear_np(u: np.ndarray) -> np.ndarray:
    u = np.clip(u, 0.0, 1.0)
    return np.where(u <= 0.04045, u / 12.92, ((u + 0.055) / 1.055) ** 2.4)


def linear_to_srgb_np(lin: np.ndarray) -> np.ndarray:
    lin = np.clip(lin, 0.0, 1.0)
    return np.where(lin <= 0.0031308, lin * 12.92, 1.055 * (lin ** (1.0 / 2.4)) - 0.055)


def rec709_linear_to_slog3_sgamut3cine_np(lin_709: np.ndarray, ev_shift: float = 0.0) -> np.ndarray:
    """Sony 官方 Rec.709(Linear) -> S-Gamut3.Cine -> S-Log3 转换（用于直接吃 S-Log3 电影 LUT）。"""
    # Rec.709(D65) -> S-Gamut3.Cine(D65) 线性色域矩阵 (官方 S-Gamut3.Cine / Rec709 CIE 基色推导)
    mat_709_to_sg3c = np.array(
        [
            [0.640693, 0.273828, 0.085479],
            [0.068808, 0.875842, 0.055350],
            [0.015678, 0.097727, 0.886595],
        ],
        dtype=np.float64,
    )
    scaled = lin_709 * (2.0 ** ev_shift)
    sg3c = np.clip(scaled @ mat_709_to_sg3c.T, 0.0, None)
    # Sony S-Log3 官方 OETF: 0.18 -> ~0.4105
    cut = 0.01125000
    low = (sg3c * (171.2102946929 - 95.0) / 0.01125000 + 95.0) / 1023.0
    high = (420.0 + np.log10((np.maximum(sg3c, cut) + 0.01) / (0.18 + 0.01)) * 261.5) / 1023.0
    return np.clip(np.where(sg3c >= cut, high, low), 0.0, 1.0)


_MAT_LIN_SRGB_TO_XYZ = np.array(
    [
        [0.4124564, 0.3575761, 0.1804375],
        [0.2126729, 0.7151522, 0.0721750],
        [0.0193339, 0.1191920, 0.9503041],
    ],
    dtype=np.float64,
)
_MAT_XYZ_TO_LIN_SRGB = np.linalg.inv(_MAT_LIN_SRGB_TO_XYZ)
_XYZ_D65_WHITE = np.array([0.95047, 1.00000, 1.08883], dtype=np.float64)


def torch_srgb_to_lab(rgb: torch.Tensor) -> torch.Tensor:
    """可微 [0, 1] sRGB -> CIELAB (D65)，用于感知色彩损失。"""
    u = torch.clamp(rgb, 0.0, 1.0)
    lin = torch.where(u <= 0.04045, u / 12.92, torch.pow((u + 0.055) / 1.055, 2.4))
    m_xyz = rgb.new_tensor(_MAT_LIN_SRGB_TO_XYZ)
    xyz = lin @ m_xyz.T
    # D65 白点归一化
    xn = xyz / xyz.new_tensor(_XYZ_D65_WHITE)
    delta = 6.0 / 29.0
    thr = delta ** 3
    f = torch.where(
        xn > thr,
        torch.pow(torch.clamp(xn, min=1e-6), 1.0 / 3.0),
        xn / (3.0 * (delta ** 2)) + (4.0 / 29.0),
    )
    L = 116.0 * f[..., 1] - 16.0
    a = 500.0 * (f[..., 0] - f[..., 1])
    b = 200.0 * (f[..., 1] - f[..., 2])
    return torch.stack([L, a, b], dim=-1)


def srgb_to_lab_np(rgb01: np.ndarray) -> np.ndarray:
    """将 [0, 1] sRGB NumPy 数组转为 CIELAB (D65)。"""
    with torch.no_grad():
        return torch_srgb_to_lab(torch.as_tensor(np.clip(rgb01, 0.0, 1.0), dtype=torch.float32)).cpu().numpy()


def lab_to_srgb_np(lab: np.ndarray) -> np.ndarray:
    """将 CIELAB (D65) 转回 [0, 1] sRGB（与 torch_srgb_to_lab 严格互逆）。"""
    fy = (lab[..., 0] + 16.0) / 116.0
    fx = lab[..., 1] / 500.0 + fy
    fz = fy - lab[..., 2] / 200.0
    f = np.stack([fx, fy, fz], axis=-1)
    delta = 6.0 / 29.0
    xn = np.where(f > delta, f ** 3, 3.0 * (delta ** 2) * (f - 4.0 / 29.0))
    xyz = xn * _XYZ_D65_WHITE
    lin = np.clip(xyz @ _MAT_XYZ_TO_LIN_SRGB.T, 0.0, 1.0)
    return linear_to_srgb_np(lin)


def differentiable_de00_loss(lab_p: torch.Tensor, lab_t: torch.Tensor) -> torch.Tensor:
    """无奇异点的一阶 CIEDE2000 可微感知损失（基于目标色局部正交标架与 SL/SC/SH）。"""
    d_lab = lab_p - lab_t
    dl, da, db = d_lab[..., 0], d_lab[..., 1], d_lab[..., 2]
    with torch.no_grad():
        lt, at, bt = lab_t[..., 0], lab_t[..., 1], lab_t[..., 2]
        ct = torch.sqrt(at * at + bt * bt + 1e-8)
        ht_deg = torch.remainder(torch.atan2(bt, at) * (180.0 / math.pi), 360.0)
        deg2rad = math.pi / 180.0
        t_val = (
            1.0
            - 0.17 * torch.cos((ht_deg - 30.0) * deg2rad)
            + 0.24 * torch.cos((2.0 * ht_deg) * deg2rad)
            + 0.32 * torch.cos((3.0 * ht_deg + 6.0) * deg2rad)
            - 0.20 * torch.cos((4.0 * ht_deg - 63.0) * deg2rad)
        )
        lt50_2 = (lt - 50.0) ** 2
        s_l = 1.0 + (0.015 * lt50_2) / torch.sqrt(20.0 + lt50_2)
        s_c = 1.0 + 0.045 * ct
        s_h = 1.0 + 0.015 * ct * t_val

        inv_ct = 1.0 / ct
        ec_a, ec_b = at * inv_ct, bt * inv_ct
        eh_a, eh_b = -ec_b, ec_a
        is_chroma = ct > 1e-2

    dc_proj = torch.where(is_chroma, da * ec_a + db * ec_b, da)
    dh_proj = torch.where(is_chroma, da * eh_a + db * eh_b, db)
    de_sq = (dl / s_l) ** 2 + (dc_proj / s_c) ** 2 + (dh_proj / s_h) ** 2
    return torch.sqrt(de_sq + 1e-6)


def build_memory_color_weights(
    rgb01: np.ndarray, is_gray_np: np.ndarray, skin_boost: float = 2.0
) -> np.ndarray:
    """按 CIELAB 感知区间为中低饱和记忆色与肤色弧段施加平滑加权。"""
    w = np.ones(len(rgb01), dtype=np.float32)
    if skin_boost <= 0.0:
        return w
    lab = srgb_to_lab_np(rgb01)
    L, a, b = lab[:, 0], lab[:, 1], lab[:, 2]
    C = np.hypot(a, b)
    h = np.degrees(np.arctan2(b, a))
    mid_mask = (~is_gray_np) & (C >= 6.0) & (C <= 55.0)
    w[mid_mask] += 0.25 * float(skin_boost)
    skin_mask = (
        (~is_gray_np)
        & (h >= 15.0)
        & (h <= 75.0)
        & (L >= 25.0)
        & (L <= 85.0)
        & (C >= 8.0)
        & (C <= 48.0)
    )
    w[skin_mask] += float(skin_boost)
    return w


def torch_lab_delta_e00(lab1: torch.Tensor, lab2: torch.Tensor) -> torch.Tensor:
    """标准 Sharma et al. (2005) CIEDE2000 (ΔE00) 向量化实现（k_L=k_C=k_H=1）。"""
    l1, a1, b1 = lab1[..., 0].double(), lab1[..., 1].double(), lab1[..., 2].double()
    l2, a2, b2 = lab2[..., 0].double(), lab2[..., 1].double(), lab2[..., 2].double()
    rad2deg = 180.0 / math.pi
    deg2rad = math.pi / 180.0

    c1 = torch.sqrt(a1 * a1 + b1 * b1)
    c2 = torch.sqrt(a2 * a2 + b2 * b2)
    c_bar = 0.5 * (c1 + c2)
    c_bar7 = torch.pow(c_bar, 7)
    pow25_7 = 25.0 ** 7
    g = 0.5 * (1.0 - torch.sqrt(c_bar7 / (c_bar7 + pow25_7 + 1e-30)))

    a1p = (1.0 + g) * a1
    a2p = (1.0 + g) * a2
    c1p = torch.sqrt(a1p * a1p + b1 * b1)
    c2p = torch.sqrt(a2p * a2p + b2 * b2)

    h1p = torch.remainder(torch.atan2(b1, a1p) * rad2deg, 360.0)
    h2p = torch.remainder(torch.atan2(b2, a2p) * rad2deg, 360.0)
    h1p = torch.where(c1p > 1e-12, h1p, torch.zeros_like(h1p))
    h2p = torch.where(c2p > 1e-12, h2p, torch.zeros_like(h2p))

    d_lp = l2 - l1
    d_cp = c2p - c1p

    nz = (c1p * c2p) > 1e-12
    diff_h = h2p - h1p
    dhp_nz = torch.where(
        torch.abs(diff_h) <= 180.0,
        diff_h,
        torch.where(diff_h > 180.0, diff_h - 360.0, diff_h + 360.0),
    )
    dhp = torch.where(nz, dhp_nz, torch.zeros_like(dhp_nz))
    d_hp = 2.0 * torch.sqrt(c1p * c2p + 1e-30) * torch.sin(0.5 * dhp * deg2rad)

    lp_bar = 0.5 * (l1 + l2)
    cp_bar = 0.5 * (c1p + c2p)
    hsum = h1p + h2p
    hp_nz = torch.where(
        torch.abs(diff_h) <= 180.0,
        0.5 * hsum,
        torch.where(hsum < 360.0, 0.5 * (hsum + 360.0), 0.5 * (hsum - 360.0)),
    )
    hp_bar = torch.where(nz, hp_nz, hsum)

    t = (
        1.0
        - 0.17 * torch.cos((hp_bar - 30.0) * deg2rad)
        + 0.24 * torch.cos((2.0 * hp_bar) * deg2rad)
        + 0.32 * torch.cos((3.0 * hp_bar + 6.0) * deg2rad)
        - 0.20 * torch.cos((4.0 * hp_bar - 63.0) * deg2rad)
    )
    d_theta = 30.0 * torch.exp(-(((hp_bar - 275.0) / 25.0) ** 2))
    cp_bar7 = torch.pow(cp_bar, 7)
    r_c = 2.0 * torch.sqrt(cp_bar7 / (cp_bar7 + pow25_7 + 1e-30))
    lp_diff2 = (lp_bar - 50.0) ** 2
    s_l = 1.0 + (0.015 * lp_diff2) / torch.sqrt(20.0 + lp_diff2)
    s_c = 1.0 + 0.045 * cp_bar
    s_h = 1.0 + 0.015 * cp_bar * t
    r_t = -torch.sin(2.0 * d_theta * deg2rad) * r_c

    de00_sq = (
        (d_lp / s_l) ** 2
        + (d_cp / s_c) ** 2
        + (d_hp / s_h) ** 2
        + r_t * (d_cp / s_c) * (d_hp / s_h)
    )
    return torch.sqrt(torch.clamp(de00_sq, min=0.0)).float()


def compute_delta_e_metrics(pred_01: torch.Tensor, tgt_01: torch.Tensor) -> dict[str, float]:
    """同时计算 CIELAB ΔE76 与 CIEDE2000 (ΔE00) 均值/中位数/P95 指标。"""
    lab_p = torch_srgb_to_lab(pred_01)
    lab_t = torch_srgb_to_lab(tgt_01)
    de76 = torch.sqrt(torch.sum((lab_p - lab_t) ** 2, dim=-1) + 1e-6)
    de00 = torch_lab_delta_e00(lab_p, lab_t)
    return {
        "de76_mean": float(torch.mean(de76).item()),
        "de00_mean": float(torch.mean(de00).item()),
        "de00_median": float(torch.median(de00).item()),
        "de00_p95": float(torch.quantile(de00, 0.95).item()),
    }


def torch_rgb255_to_ycbcr601(rgb255: torch.Tensor) -> torch.Tensor:
    """JPEG Full-range BT.601: RGB[0..255] -> (Y[0..255], Cb[-128..128], Cr[-128..128])."""
    r, g, b = rgb255[..., 0], rgb255[..., 1], rgb255[..., 2]
    y = 0.299 * r + 0.587 * g + 0.114 * b
    cb = -0.168736 * r - 0.331264 * g + 0.5 * b
    cr = 0.5 * r - 0.418688 * g - 0.081312 * b
    return torch.stack([y, cb, cr], dim=-1)


def torch_ycbcr601_to_rgb255(ycc: torch.Tensor) -> torch.Tensor:
    y, cb, cr = ycc[..., 0], ycc[..., 1], ycc[..., 2]
    r = y + 1.402 * cr
    g = y - 0.344136 * cb - 0.714136 * cr
    b = y + 1.772 * cb
    return torch.stack([r, g, b], dim=-1)


def load_cube_lut(cube_path: Path) -> tuple[np.ndarray, np.ndarray, np.ndarray, str]:
    """解析标准 .cube 3D LUT，返回 (table[N,N,N,3] 以 R/G/B 顺序, domain_min, domain_max, title)。"""
    size = None
    dmin = np.array([0.0, 0.0, 0.0], dtype=np.float64)
    dmax = np.array([1.0, 1.0, 1.0], dtype=np.float64)
    title = cube_path.stem
    rows: list[list[float]] = []

    for raw in cube_path.read_text(encoding="utf-8", errors="replace").splitlines():
        line = raw.strip()
        if not line or line.startswith("#"):
            continue
        up = line.upper()
        if up.startswith("TITLE"):
            title = line.split(None, 1)[1].strip().strip('"') if " " in line else title
            continue
        if up.startswith("LUT_3D_SIZE"):
            size = int(line.split()[1])
            continue
        if up.startswith("DOMAIN_MIN"):
            dmin = np.array([float(x) for x in line.split()[1:4]], dtype=np.float64)
            continue
        if up.startswith("DOMAIN_MAX"):
            dmax = np.array([float(x) for x in line.split()[1:4]], dtype=np.float64)
            continue
        if up.startswith(("LUT_1D_SIZE", "LUT_1D_INPUT_RANGE", "LUT_3D_INPUT_RANGE")):
            raise ValueError(f"暂不支持 1D LUT 格式: {line}")
        parts = line.split()
        if len(parts) == 3:
            rows.append([float(parts[0]), float(parts[1]), float(parts[2])])

    if size is None:
        n = round(len(rows) ** (1.0 / 3.0))
        if n ** 3 != len(rows):
            raise ValueError(f"无法推算 LUT_3D_SIZE (行数={len(rows)})")
        size = n
    if len(rows) != size ** 3:
        raise ValueError(f".cube 行数不匹配: expected {size**3}, got {len(rows)}")

    # Adobe .cube 规范：R 最内层变化（C-order 中 axis=(B, G, R)）
    arr_bgr = np.array(rows, dtype=np.float64).reshape((size, size, size, 3))
    table_rgb = np.transpose(arr_bgr, (2, 1, 0, 3)).copy()
    return table_rgb, dmin, dmax, title


def eval_cube_trilinear(
    rgb01: np.ndarray, table_rgb: np.ndarray, dmin: np.ndarray, dmax: np.ndarray
) -> np.ndarray:
    """对输入 Nx3 RGB 执行 .cube 三线性插值。"""
    n = table_rgb.shape[0]
    u = (rgb01 - dmin[None, :]) / np.maximum(dmax[None, :] - dmin[None, :], 1e-8)
    u = np.clip(u, 0.0, 1.0) * (n - 1)
    i0 = np.clip(np.floor(u).astype(np.int64), 0, n - 2)
    f = u - i0
    r0, g0, b0 = i0[:, 0], i0[:, 1], i0[:, 2]
    fr, fg, fb = f[:, 0:1], f[:, 1:2], f[:, 2:3]

    c000 = table_rgb[r0, g0, b0]
    c100 = table_rgb[r0 + 1, g0, b0]
    c010 = table_rgb[r0, g0 + 1, b0]
    c110 = table_rgb[r0 + 1, g0 + 1, b0]
    c001 = table_rgb[r0, g0, b0 + 1]
    c101 = table_rgb[r0 + 1, g0, b0 + 1]
    c011 = table_rgb[r0, g0 + 1, b0 + 1]
    c111 = table_rgb[r0 + 1, g0 + 1, b0 + 1]

    c00 = c000 * (1 - fr) + c100 * fr
    c10 = c010 * (1 - fr) + c110 * fr
    c01 = c001 * (1 - fr) + c101 * fr
    c11 = c011 * (1 - fr) + c111 * fr

    c0 = c00 * (1 - fg) + c10 * fg
    c1 = c01 * (1 - fg) + c11 * fg
    return np.clip(c0 * (1 - fb) + c1 * fb, 0.0, 1.0)


def _generate_sample_palette() -> tuple[np.ndarray, np.ndarray]:
    """构建标准高覆盖率 sRGB [0..1] 样片（11^3 立体网格 + 33 灰阶 + 48 色相环 + 6 肤色）。"""
    g11 = np.linspace(0.02, 0.98, 11)
    rr, gg, bb = np.meshgrid(g11, g11, g11, indexing="ij")
    grid_pts = np.stack([rr.ravel(), gg.ravel(), bb.ravel()], axis=1)
    grays = np.repeat(np.linspace(0.01, 0.98, 33)[:, None], 3, axis=1)

    hues = np.linspace(0.0, 1.0, 24, endpoint=False)
    vivid = []
    for h in hues:
        for s in (0.45, 0.85):
            vivid.append(colorsys.hsv_to_rgb(float(h), s, 0.78))
    skin = [
        (0.75, 0.54, 0.45), (0.86, 0.68, 0.58), (0.58, 0.41, 0.34),
        (0.91, 0.77, 0.66), (0.45, 0.31, 0.25), (0.72, 0.56, 0.48),
    ]
    all_src = np.vstack([grid_pts, grays, np.array(vivid), np.array(skin)])
    is_gray = np.zeros(len(all_src), dtype=bool)
    is_gray[len(grid_pts) : len(grid_pts) + len(grays)] = True
    is_gray |= np.max(np.abs(all_src - all_src.mean(axis=1, keepdims=True)), axis=1) < 1e-4
    return all_src.astype(np.float64), is_gray


def _convert_srgb_to_cube_input(
    all_src: np.ndarray, input_space: str, ev_shift: float = 0.0
) -> np.ndarray:
    """将 sRGB [0..1] 样片转换到标准 .cube LUT 期望的输入空间。"""
    if input_space == "srgb":
        return all_src
    if input_space == "linear":
        return srgb_to_linear_np(all_src)
    if input_space == "slog3":
        lin709 = srgb_to_linear_np(all_src)
        return rec709_linear_to_slog3_sgamut3cine_np(lin709, ev_shift=ev_shift)
    raise ValueError(f"未知 input_space: {input_space}")


def build_training_samples_from_cube(
    cube_path: Path, input_space: str, ev_shift: float = 0.0
) -> tuple[np.ndarray, np.ndarray, np.ndarray, str]:
    """生成高覆盖率训练集 (src_srgb01, tgt_srgb01, is_gray_mask, title)。"""
    if input_space == "prophoto18":
        return build_training_samples_from_paired_cubes(
            cube_path, base_cube_path=None, input_space="prophoto18", ev_shift=ev_shift
        )

    table_rgb, dmin, dmax, title = load_cube_lut(cube_path)
    all_src, is_gray = _generate_sample_palette()
    lut_in = _convert_srgb_to_cube_input(all_src, input_space, ev_shift=ev_shift)
    tgt = eval_cube_trilinear(lut_in, table_rgb, dmin, dmax)
    return all_src.astype(np.float32), tgt.astype(np.float32), is_gray, title


# ============================================================================
# 1b. Adobe DNG Camera Profile (.dcp) 解析与 LookTable/ToneCurve 渲染
# ============================================================================

# Linear sRGB (D65) <-> Linear ProPhoto/ROMM RGB (D50) via Bradford chromatic adaptation
_MAT_LIN_SRGB_TO_PROPHOTO = np.array(
    [
        [0.529317, 0.330092, 0.140591],
        [0.098368, 0.873465, 0.028167],
        [0.016879, 0.117663, 0.865458],
    ],
    dtype=np.float64,
)
_MAT_LIN_PROPHOTO_TO_SRGB = np.linalg.inv(_MAT_LIN_SRGB_TO_PROPHOTO)


def prophoto18_to_linear_srgb_np(pp: np.ndarray) -> np.ndarray:
    """将 ProPhoto/ROMM RGB (gamma=1.8) 转换到 Linear sRGB (D65)（不裁剪，供域内判定）。"""
    u = np.clip(pp, 0.0, 1.0)
    lin_pp = np.where(u < (16.0 / 512.0), u / 16.0, np.power(u, 1.8))
    return lin_pp @ _MAT_LIN_PROPHOTO_TO_SRGB.T


def prophoto18_to_srgb_np(pp: np.ndarray) -> np.ndarray:
    """将 ProPhoto/ROMM RGB (gamma=1.8) 转换到裁剪后的 sRGB [0..1]。"""
    return linear_to_srgb_np(np.clip(prophoto18_to_linear_srgb_np(pp), 0.0, 1.0))


def build_training_samples_from_paired_cubes(
    cube_path: Path,
    base_cube_path: Path | None,
    input_space: str = "prophoto18",
    ev_shift: float = 0.0,
    max_samples: int = 1200,
) -> tuple[np.ndarray, np.ndarray, np.ndarray, str]:
    """从成对基准/目标 .cube 提取 sRGB [0..1] 训练集，支持 ProPhoto(gamma=1.8) 域内格点筛采样。"""
    tgt_table, tmin, tmax, title = load_cube_lut(cube_path)

    if input_space != "prophoto18":
        all_src, is_gray = _generate_sample_palette()
        lut_in = _convert_srgb_to_cube_input(all_src, input_space, ev_shift=ev_shift)
        if base_cube_path is not None:
            base_table, bmin, bmax, _ = load_cube_lut(base_cube_path)
            src_out = eval_cube_trilinear(lut_in, base_table, bmin, bmax)
        else:
            src_out = all_src
        tgt_out = eval_cube_trilinear(lut_in, tgt_table, tmin, tmax)
        return src_out.astype(np.float32), tgt_out.astype(np.float32), is_gray, title

    # ProPhoto(1.8) 工作空间：全网格直接筛选严格落在 sRGB [0.002, 0.995] 内的有效点，避免广色域截断
    n0, n1, n2, _ = tgt_table.shape
    g0 = np.linspace(float(tmin[0]), float(tmax[0]), n0)
    g1 = np.linspace(float(tmin[1]), float(tmax[1]), n1)
    g2 = np.linspace(float(tmin[2]), float(tmax[2]), n2)
    rr, gg, bb = np.meshgrid(g0, g1, g2, indexing="ij")
    grid_pts = np.stack([rr.ravel(), gg.ravel(), bb.ravel()], axis=1)

    if base_cube_path is not None:
        base_table, bmin, bmax, _ = load_cube_lut(base_cube_path)
        if (
            base_table.shape == tgt_table.shape
            and np.allclose(bmin, tmin)
            and np.allclose(bmax, tmax)
        ):
            base_pp = base_table.reshape(-1, 3)
            tgt_pp = tgt_table.reshape(-1, 3)
        else:
            base_pp = eval_cube_trilinear(grid_pts, base_table, bmin, bmax)
            tgt_pp = tgt_table.reshape(-1, 3)
    else:
        base_pp = grid_pts
        tgt_pp = tgt_table.reshape(-1, 3)

    src_lin = prophoto18_to_linear_srgb_np(base_pp)
    src_srgb = linear_to_srgb_np(np.clip(src_lin, 0.0, 1.0))
    in_gamut = (
        np.all((src_lin >= 0.0) & (src_lin <= 1.0), axis=-1)
        & np.all((src_srgb >= 0.002) & (src_srgb <= 0.995), axis=-1)
    )
    src_valid = src_srgb[in_gamut]
    tgt_valid = prophoto18_to_srgb_np(tgt_pp[in_gamut])
    if len(src_valid) == 0:
        raise ValueError(f"配对 ProPhoto18 .cube 在 sRGB 域内无有效采样点: {cube_path}")

    if len(src_valid) > max_samples:
        pick = np.linspace(0, len(src_valid) - 1, max_samples, dtype=np.int64)
        src_color = src_valid[pick]
        tgt_color = tgt_valid[pick]
    else:
        src_color = src_valid
        tgt_color = tgt_valid

    # 补充 64 级主对角线中性灰样本，确保灰轴阶调与色度偏差约束稳定生效
    diag_u = np.linspace(
        max(0.02, float(np.max(tmin))), min(0.98, float(np.min(tmax))), 64
    )
    gray_in = np.repeat(diag_u[:, None], 3, axis=1)
    if base_cube_path is not None:
        gray_base_pp = eval_cube_trilinear(gray_in, base_table, bmin, bmax)
    else:
        gray_base_pp = gray_in
    gray_tgt_pp = eval_cube_trilinear(gray_in, tgt_table, tmin, tmax)
    src_gray = prophoto18_to_srgb_np(gray_base_pp)
    tgt_gray = prophoto18_to_srgb_np(gray_tgt_pp)

    all_src = np.vstack([src_color, src_gray])
    all_tgt = np.vstack([tgt_color, tgt_gray])
    is_gray = np.zeros(len(all_src), dtype=bool)
    is_gray[len(src_color) :] = True
    return all_src.astype(np.float32), all_tgt.astype(np.float32), is_gray, title


def _rgb_to_hsv_np(rgb: np.ndarray) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
    """向量化 RGB [0..1] -> (H_deg [0..360), S [0..1], V [0..1])."""
    r, g, b = rgb[..., 0], rgb[..., 1], rgb[..., 2]
    cmax = np.maximum(np.maximum(r, g), b)
    cmin = np.minimum(np.minimum(r, g), b)
    delta = cmax - cmin

    h = np.zeros_like(cmax)
    nz = delta > 1e-8
    mr = nz & (cmax == r)
    mg = nz & (cmax == g) & (~mr)
    mb = nz & (~mr) & (~mg)
    h[mr] = 60.0 * (((g[mr] - b[mr]) / delta[mr]) % 6.0)
    h[mg] = 60.0 * (((b[mg] - r[mg]) / delta[mg]) + 2.0)
    h[mb] = 60.0 * (((r[mb] - g[mb]) / delta[mb]) + 4.0)
    h = h % 360.0

    s = np.where(cmax > 1e-8, delta / np.maximum(cmax, 1e-8), 0.0)
    return h, s, cmax


def _hsv_to_rgb_np(h_deg: np.ndarray, s: np.ndarray, v: np.ndarray) -> np.ndarray:
    h = (h_deg % 360.0) / 60.0
    i = np.floor(h).astype(np.int64) % 6
    f = h - np.floor(h)
    p = v * (1.0 - s)
    q = v * (1.0 - f * s)
    t = v * (1.0 - (1.0 - f) * s)
    out = np.zeros(h.shape + (3,), dtype=np.float64)
    for k, (rc, gc, bc) in enumerate(
        [(v, t, p), (q, v, p), (p, v, t), (p, q, v), (t, p, v), (v, p, q)]
    ):
        m = i == k
        out[m, 0], out[m, 1], out[m, 2] = rc[m], gc[m], bc[m]
    return out


def parse_dcp_profile(dcp_path: Path) -> dict[str, Any]:
    """解析标准 Adobe .dcp TIFF IFD，提取 ProfileName、LookTable、HueSatMap 与 ToneCurve。"""
    data = dcp_path.read_bytes()
    endian = "<" if data[:2] == b"II" else ">"
    _magic, ifd_off = struct.unpack_from(endian + "HI", data, 2)
    cnt = struct.unpack_from(endian + "H", data, ifd_off)[0]
    type_sizes = {1: 1, 2: 1, 3: 2, 4: 4, 5: 8, 6: 1, 7: 1, 8: 2, 9: 4, 10: 8, 11: 4, 12: 8}

    tags: dict[int, tuple[int, int, bytes]] = {}
    for i in range(cnt):
        eoff = ifd_off + 2 + i * 12
        tag, typ, nval, vo = struct.unpack_from(endian + "HHII", data, eoff)
        sz = type_sizes.get(typ, 1) * nval
        raw = data[eoff + 8 : eoff + 12] if sz <= 4 else data[vo : vo + sz]
        tags[tag] = (typ, nval, raw)

    def read_floats(t: int) -> np.ndarray | None:
        if t not in tags:
            return None
        _tp, nv, raw = tags[t]
        return np.array(struct.unpack_from(endian + f"{nv}f", raw, 0), dtype=np.float64)

    def read_u32s(t: int) -> tuple[int, ...] | None:
        if t not in tags:
            return None
        _tp, nv, raw = tags[t]
        return struct.unpack_from(endian + f"{nv}I", raw, 0)

    name = dcp_path.stem
    if 50936 in tags:
        name = tags[50936][2].rstrip(b"\x00").decode("utf-8", errors="replace")

    look_dims = read_u32s(50981)
    look_raw = read_floats(50982)
    look_table = None
    if look_dims is not None and look_raw is not None:
        hd, sd, vd = look_dims
        # DNG Spec: (Val, Hue, Sat, 3)
        look_table = look_raw.reshape((vd, hd, sd, 3))

    hs_dims = read_u32s(50937)
    hs_raw = read_floats(50938)
    hs_table = None
    if hs_dims is not None and hs_raw is not None:
        hd, sd, vd = hs_dims
        hs_table = hs_raw.reshape((vd, hd, sd, 3))

    tone_raw = read_floats(50940)
    tone_curve = tone_raw.reshape((-1, 2)) if tone_raw is not None else None

    look_enc = (read_u32s(51108) or (0,))[0]
    exp_offset = 0.0
    if 51109 in tags:
        num, den = struct.unpack_from(endian + "2i", tags[51109][2], 0)
        if den != 0:
            exp_offset = num / den

    return {
        "name": name,
        "look_table": look_table,
        "look_encoding": int(look_enc),
        "hue_sat_table": hs_table,
        "tone_curve": tone_curve,
        "baseline_exposure_offset": float(exp_offset),
    }


def _eval_dng_hsv_table(rgb01: np.ndarray, table_vhsc: np.ndarray) -> np.ndarray:
    """对 RGB [0..1] 按 DNG Spec (Val, Hue, Sat, 3) 执行三线性 HSV 查找。"""
    vd, hd, sd, _ = table_vhsc.shape
    h, s, v = _rgb_to_hsv_np(rgb01)

    fh = (h / 360.0) * hd
    ih0 = np.floor(fh).astype(np.int64) % hd
    ih1 = (ih0 + 1) % hd
    th = fh - np.floor(fh)

    fs = np.clip(s, 0.0, 1.0) * (sd - 1)
    is0 = np.clip(np.floor(fs).astype(np.int64), 0, max(0, sd - 2))
    is1 = np.minimum(is0 + 1, sd - 1)
    ts = fs - is0

    if vd > 1:
        fv = np.clip(v, 0.0, 1.0) * (vd - 1)
        iv0 = np.clip(np.floor(fv).astype(np.int64), 0, vd - 2)
        iv1 = np.minimum(iv0 + 1, vd - 1)
        tv = fv - iv0
    else:
        iv0 = np.zeros_like(ih0)
        iv1 = iv0
        tv = np.zeros_like(th)

    # 三线性 8 角点插值
    def g(vi, hi, si):
        return table_vhsc[vi, hi, si]

    c00 = g(iv0, ih0, is0) * (1 - ts[:, None]) + g(iv0, ih0, is1) * ts[:, None]
    c01 = g(iv0, ih1, is0) * (1 - ts[:, None]) + g(iv0, ih1, is1) * ts[:, None]
    c10 = g(iv1, ih0, is0) * (1 - ts[:, None]) + g(iv1, ih0, is1) * ts[:, None]
    c11 = g(iv1, ih1, is0) * (1 - ts[:, None]) + g(iv1, ih1, is1) * ts[:, None]

    c0 = c00 * (1 - th[:, None]) + c01 * th[:, None]
    c1 = c10 * (1 - th[:, None]) + c11 * th[:, None]
    dhsv = c0 * (1 - tv[:, None]) + c1 * tv[:, None]

    h_out = (h + dhsv[:, 0]) % 360.0
    s_out = np.clip(s * dhsv[:, 1], 0.0, 1.0)
    v_out = np.clip(v * dhsv[:, 2], 0.0, 1.0)
    return _hsv_to_rgb_np(h_out, s_out, v_out)


def _apply_dng_rgb_tone_curve(rgb_srgb01: np.ndarray, tc: np.ndarray) -> np.ndarray:
    """Adobe Camera Raw / DNG Spec 通道排序保色度 1D ToneCurve 应用。"""
    tx, ty = tc[:, 0], tc[:, 1]
    u = np.clip(rgb_srgb01, 0.0, 1.0)
    order = np.argsort(u, axis=-1)
    sorted_u = np.take_along_axis(u, order, axis=-1)
    s0, s1, s2 = sorted_u[:, 0], sorted_u[:, 1], sorted_u[:, 2]

    t0 = np.interp(s0, tx, ty)
    t2 = np.interp(s2, tx, ty)
    denom = s2 - s0
    t1 = np.where(denom > 1e-7, t0 + (t2 - t0) * ((s1 - s0) / np.maximum(denom, 1e-7)), t0)

    mapped_sorted = np.stack([t0, t1, t2], axis=-1)
    out = np.empty_like(u)
    np.put_along_axis(out, order, mapped_sorted, axis=-1)
    return np.clip(out, 0.0, 1.0)


def render_dcp_srgb(prophoto_lin01: np.ndarray, dcp: dict[str, Any], ev_adj: float = 0.0) -> np.ndarray:
    """在 Linear ProPhoto 场景下应用单个 DCP Profile 并转回 sRGB [0..1]。"""
    pp = np.clip(prophoto_lin01 * (2.0 ** ev_adj), 0.0, 1.0)
    if dcp["hue_sat_table"] is not None:
        pp = _eval_dng_hsv_table(pp, dcp["hue_sat_table"])

    if dcp["look_table"] is not None:
        if dcp["look_encoding"] == 1:
            pp_enc = linear_to_srgb_np(pp)
            pp_enc = _eval_dng_hsv_table(pp_enc, dcp["look_table"])
            pp = srgb_to_linear_np(pp_enc)
        else:
            pp = _eval_dng_hsv_table(pp, dcp["look_table"])

    if dcp["tone_curve"] is not None:
        # DNG Spec: ProfileToneCurve 接收线性 ProPhoto 输入，直接输出 Gamma/显示编码域 [0..1]
        pp_enc = _apply_dng_rgb_tone_curve(pp, dcp["tone_curve"])
        pp = srgb_to_linear_np(pp_enc)

    lin_srgb = np.clip(pp @ _MAT_LIN_PROPHOTO_TO_SRGB.T, 0.0, 1.0)
    return np.clip(linear_to_srgb_np(lin_srgb), 0.0, 1.0)


def _solve_dcp_midtone_ev(base_dcp: dict[str, Any], target_dcp: dict[str, Any]) -> float:
    """二分求解使 target_dcp 与 base_dcp 在 18% 中灰亮度一致的 EV 补偿值。"""
    g18 = np.array([[0.46, 0.46, 0.46]], dtype=np.float64)
    pp18 = srgb_to_linear_np(g18) @ _MAT_LIN_SRGB_TO_PROPHOTO.T
    y_base = float(render_dcp_srgb(pp18, base_dcp, ev_adj=0.0)[0, 1])
    lo, hi = -2.5, 2.5
    for _ in range(28):
        mid = 0.5 * (lo + hi)
        ym = float(render_dcp_srgb(pp18, target_dcp, ev_adj=mid)[0, 1])
        if ym > y_base:
            hi = mid
        else:
            lo = mid
    return 0.5 * (lo + hi)


def build_training_samples_from_dcp(
    dcp_path: Path, base_dcp_path: Path | None = None, match_exposure: bool = True
) -> tuple[np.ndarray, np.ndarray, np.ndarray, str]:
    """从 Adobe .dcp 构建 ZV-E10 训练样片；若提供 base_dcp（如 Standard），提取相对纯风格迁移。"""
    target_dcp = parse_dcp_profile(dcp_path)
    all_src, is_gray = _generate_sample_palette()

    # 追加内圈宽容度密集采样 (0.12..0.90)，确保中饱和红/黄/绿/青/蓝/品全色域充足覆盖
    g_inner = np.linspace(0.12, 0.90, 9)
    rr, gg, bb = np.meshgrid(g_inner, g_inner, g_inner, indexing="ij")
    inner_pts = np.stack([rr.ravel(), gg.ravel(), bb.ravel()], axis=1)
    inner_gray = np.max(np.abs(inner_pts - inner_pts.mean(axis=1, keepdims=True)), axis=1) < 1e-4
    all_src = np.vstack([all_src, inner_pts])
    is_gray = np.concatenate([is_gray, inner_gray])

    # 将样片转至中性 Linear ProPhoto 场景
    lin_srgb = srgb_to_linear_np(all_src)
    pp_scene = np.clip(lin_srgb @ _MAT_LIN_SRGB_TO_PROPHOTO.T, 0.0, 1.0)

    if base_dcp_path is not None:
        base_dcp = parse_dcp_profile(base_dcp_path)
        src_srgb = render_dcp_srgb(pp_scene, base_dcp, ev_adj=0.0)
        if match_exposure:
            ev_delta = _solve_dcp_midtone_ev(base_dcp, target_dcp)
        else:
            ev_delta = target_dcp["baseline_exposure_offset"] - base_dcp["baseline_exposure_offset"]
        tgt_srgb = render_dcp_srgb(pp_scene, target_dcp, ev_adj=ev_delta)

        # 过滤在基准 Look 下发生真实硬截断 (<= 0.001 或 >= 0.998 且非灰阶) 的超色域溢出点
        sat_clipped = (~is_gray) & (
            (np.min(src_srgb, axis=1) <= 0.001) | (np.max(src_srgb, axis=1) >= 0.998)
        )
        keep = ~sat_clipped
        if np.sum(keep) >= 400:
            src_srgb = src_srgb[keep]
            tgt_srgb = tgt_srgb[keep]
            is_gray = is_gray[keep]
    else:
        src_srgb = all_src
        tgt_srgb = render_dcp_srgb(pp_scene, target_dcp, ev_adj=0.0)

    return src_srgb.astype(np.float32), tgt_srgb.astype(np.float32), is_gray, target_dcp["name"]


def fit_rbf_lab_mapper(
    src_lab: np.ndarray,
    tgt_lab: np.ndarray,
    length_scale: float = 35.0,
    ridge: float = 0.08,
) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
    """一阶仿射基 + 高斯 RBF 平滑拟合 Lab -> Lab 基准偏移（用于映射 DCP 基准域至真机直出域）。"""
    src_f = np.asarray(src_lab, dtype=np.float64)
    tgt_f = np.asarray(tgt_lab, dtype=np.float64)
    ones = np.ones((len(src_f), 1), dtype=np.float64)
    x_mat = np.hstack([ones, src_f])
    reg_a = 1e-2 * np.eye(4, dtype=np.float64)
    reg_a[0, 0] = 0.0
    w_lin = np.linalg.solve(x_mat.T @ x_mat + reg_a, x_mat.T @ tgt_f)
    res = tgt_f - x_mat @ w_lin

    diff = src_f[:, None, :] - src_f[None, :, :]
    k_mat = np.exp(-np.sum(diff ** 2, axis=-1) / (2.0 * length_scale ** 2))
    alpha = np.linalg.solve(k_mat + ridge * np.eye(len(src_f), dtype=np.float64), res)
    return w_lin, alpha, src_f


def apply_rbf_lab_mapper(
    q_lab: np.ndarray,
    w_lin: np.ndarray,
    alpha: np.ndarray,
    anchors: np.ndarray,
    length_scale: float = 35.0,
) -> np.ndarray:
    """将查询 Lab 坐标经过仿射 + 高斯 RBF 基准映射到目标域 Lab。"""
    q_f = np.asarray(q_lab, dtype=np.float64)
    ones = np.ones((len(q_f), 1), dtype=np.float64)
    x_mat = np.hstack([ones, q_f])
    diff = q_f[:, None, :] - anchors[None, :, :]
    k_mat = np.exp(-np.sum(diff ** 2, axis=-1) / (2.0 * length_scale ** 2))
    return x_mat @ w_lin + k_mat @ alpha


def build_camera_anchored_dcp_samples(
    src_dcp: np.ndarray,
    tgt_dcp: np.ndarray,
    gray_dcp: np.ndarray,
    cam_patches01: np.ndarray,
    dcp_base_patches01: np.ndarray,
    dcp_tgt_patches01: np.ndarray,
    anchor_gray_mask: np.ndarray,
    anchor_repeat: int = 3,
    length_scale: float = 35.0,
    ridge: float = 0.08,
) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
    """将通用 DCP 相对风格增量映射到真机基准域，并混入真机闭环锚点（Lab_cam + Δ_DCP）。"""
    l_cam = srgb_to_lab_np(cam_patches01)
    l_base = srgb_to_lab_np(dcp_base_patches01)
    l_tgt = srgb_to_lab_np(dcp_tgt_patches01)

    w_lin, alpha, anchors = fit_rbf_lab_mapper(l_base, l_cam, length_scale=length_scale, ridge=ridge)
    l_syn_src = srgb_to_lab_np(src_dcp)
    l_syn_tgt = srgb_to_lab_np(tgt_dcp)
    l_syn_cam = apply_rbf_lab_mapper(l_syn_src, w_lin, alpha, anchors, length_scale=length_scale)
    cam_src_syn = lab_to_srgb_np(l_syn_cam)
    cam_tgt_syn = lab_to_srgb_np(l_syn_cam + (l_syn_tgt - l_syn_src))

    if anchor_repeat <= 0:
        return cam_src_syn.astype(np.float32), cam_tgt_syn.astype(np.float32), gray_dcp

    tgt_anchor = lab_to_srgb_np(l_cam + (l_tgt - l_base))
    src_mix = np.vstack([cam_src_syn, np.repeat(cam_patches01, anchor_repeat, axis=0)]).astype(np.float32)
    tgt_mix = np.vstack([cam_tgt_syn, np.repeat(tgt_anchor, anchor_repeat, axis=0)]).astype(np.float32)
    gray_mix = np.concatenate([gray_dcp, np.repeat(anchor_gray_mask, anchor_repeat, axis=0)])
    return src_mix, tgt_mix, gray_mix


def apply_camera_anchor_from_shot(
    src_dcp: np.ndarray,
    tgt_dcp: np.ndarray,
    gray_dcp: np.ndarray,
    shot_json_path: Path,
    arw_path: Path,
    dcp_path: Path,
    base_dcp_path: Path | None,
    match_exposure: bool = True,
    anchor_ev: float | None = None,
    anchor_repeat: int = 3,
) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
    """从实拍 96 色卡采样 JSON 与同场 ARW 构造真机基准闭环训练集。"""
    import color_calibration_target as cct

    if base_dcp_path is None:
        raise ValueError("启用 --anchor-shot-json 时必须同时提供 --base-dcp 作为真机基准对照配置。")

    shot = json.loads(shot_json_path.read_text(encoding="utf-8"))
    cam_patches01 = np.array([s["meas_rgb"] for s in shot["samples"]], dtype=np.float64) / 255.0
    ref_photo = Path(shot["photo"]) if shot.get("photo") and Path(shot["photo"]).exists() else None
    arw_lin = cct.sample_arw_cam_wb(
        arw_path,
        shot["markers_px"],
        ref_jpg_size=(6000, 3376) if ref_photo is None else None,
        ref_jpg_path=ref_photo,
    )

    base_dcp = parse_dcp_profile(base_dcp_path)
    target_dcp = parse_dcp_profile(dcp_path)

    if anchor_ev is None:
        # 自动扫描使 base_dcp 与实拍 cam_patches01 全卡 ΔE00 最小的全局曝光对齐 EV
        l_cam_t = torch.from_numpy(srgb_to_lab_np(cam_patches01))
        best_ev, best_de = 0.0, 1e18
        for cand in np.arange(-0.2, 2.01, 0.05):
            p_cand = render_dcp_srgb(arw_lin, base_dcp, ev_adj=float(cand))
            de = float(torch.mean(torch_lab_delta_e00(l_cam_t, torch.from_numpy(srgb_to_lab_np(p_cand)))).item())
            if de < best_de:
                best_de, best_ev = de, float(cand)
        ev_base = best_ev
    else:
        ev_base = float(anchor_ev)

    ev_delta = (
        _solve_dcp_midtone_ev(base_dcp, target_dcp)
        if match_exposure
        else (target_dcp["baseline_exposure_offset"] - base_dcp["baseline_exposure_offset"])
    )
    dcp_base_patches01 = render_dcp_srgb(arw_lin, base_dcp, ev_adj=ev_base)
    dcp_tgt_patches01 = render_dcp_srgb(arw_lin, target_dcp, ev_adj=ev_base + ev_delta)
    anchor_gray = np.array([48 <= i < 72 for i in range(96)], dtype=bool)
    return build_camera_anchored_dcp_samples(
        src_dcp,
        tgt_dcp,
        gray_dcp,
        cam_patches01,
        dcp_base_patches01,
        dcp_tgt_patches01,
        anchor_gray,
        anchor_repeat=anchor_repeat,
    )


def load_pairs_dir(pairs_dir: Path, max_samples: int = 2400) -> tuple[np.ndarray, np.ndarray, np.ndarray, str]:
    """从 pairs_dir/{input,target} 或 before.*/after.* 采样成对参考像素。"""
    in_dir = pairs_dir / "input"
    tg_dir = pairs_dir / "target"
    pairs: list[tuple[Path, Path]] = []
    if in_dir.is_dir() and tg_dir.is_dir():
        for p in sorted(in_dir.iterdir()):
            cand = tg_dir / p.name
            if cand.exists():
                pairs.append((p, cand))
    else:
        for bname, aname in [("before.jpg", "after.jpg"), ("before.png", "after.png")]:
            if (pairs_dir / bname).exists() and (pairs_dir / aname).exists():
                pairs.append((pairs_dir / bname, pairs_dir / aname))
                break
    if not pairs:
        raise FileNotFoundError(f"未在 {pairs_dir} 找到 input/target 配对或 before/after 图片")

    rng = np.random.default_rng(42)
    src_list, tgt_list = [], []
    per_pair = max(64, max_samples // len(pairs))
    for p_in, p_tg in pairs:
        im_in = np.asarray(Image.open(p_in).convert("RGB").resize((256, 256)), dtype=np.float32) / 255.0
        im_tg = np.asarray(Image.open(p_tg).convert("RGB").resize((256, 256)), dtype=np.float32) / 255.0
        flat_in = im_in.reshape(-1, 3)
        flat_tg = im_tg.reshape(-1, 3)
        idx = rng.choice(len(flat_in), size=min(per_pair, len(flat_in)), replace=False)
        src_list.append(flat_in[idx])
        tgt_list.append(flat_tg[idx])

    src = np.vstack(src_list)
    tgt = np.vstack(tgt_list)
    is_gray = np.max(np.abs(src - src.mean(axis=1, keepdims=True)), axis=1) < 0.02
    return src, tgt, is_gray, pairs_dir.name


# ============================================================================
# 2. 实机标定可微前向物理引擎 (BionzLookForwardModel)
# ============================================================================

def build_ec_x_coords(seg_start: list[int], seg_width: list[int], exps: list[int]) -> np.ndarray:
    xs = [0.0]
    for s in range(9):
        ns = 1 << exps[s]
        step = seg_width[s] / ns
        for j in range(1, ns + 1):
            xs.append(seg_start[s] + j * step)
    return np.array(xs, dtype=np.float64)


class BionzLookForwardModel(nn.Module):
    """基于真机 9 组标定数据固化的 ZV-E10 四通道可微物理模拟模型。"""

    def __init__(self, calib_data: dict[str, Any], max_cross: float = 0.0, matrix_mul: bool = True):
        super().__init__()
        sr = calib_data["stock_reference"]
        cm = calib_data["channel_models"]
        self.max_cross = float(min(max(0.0, max_cross), 127.0))
        self.matrix_mul = bool(matrix_mul)

        self.register_buffer("seg_start", torch.tensor(sr["ec_seg_start"], dtype=torch.float32))
        self.register_buffer("seg_width", torch.tensor(sr["ec_seg_width"], dtype=torch.float32))
        self.ec_sub1_exps = list(sr["ec_sub1_exps"])
        self.ec_sub0_exps = list(sr["ec_sub0_exps"])

        x1 = build_ec_x_coords(sr["ec_seg_start"], sr["ec_seg_width"], self.ec_sub1_exps)
        y1_stock = np.array([0.0] + list(sr["ec_sub1_y96"]), dtype=np.float64)
        self.register_buffer("ec_x1", torch.tensor(x1, dtype=torch.float32))
        self.register_buffer("ec_y1_stock", torch.tensor(y1_stock, dtype=torch.float32))

        x0 = build_ec_x_coords(sr["ec_seg_start"], sr["ec_seg_width"], self.ec_sub0_exps)
        y0_stock = np.array([0.0] + list(sr["ec_sub0_y96"]), dtype=np.float64)
        self.register_buffer("ec_x0", torch.tensor(x0, dtype=torch.float32))
        self.register_buffer("ec_y0_stock", torch.tensor(y0_stock, dtype=torch.float32))

        # 3x3 Matrix 共轭空间变换 T_mat 与原厂基准矩阵
        mm = cm["matrix_3x3"]
        t_arr = np.asarray(mm.get("space_transform_t", np.eye(3)), dtype=np.float64)
        t_inv_arr = np.linalg.inv(t_arr)
        self.register_buffer("t_mat", torch.tensor(t_arr, dtype=torch.float32))
        self.register_buffer("t_mat_inv", torch.tensor(t_inv_arr, dtype=torch.float32))
        m_stk_arr = np.asarray(sr["matrix_q10_6500k"], dtype=np.float64).reshape(3, 3) / 1024.0
        self.register_buffer("stock_mat_inv", torch.tensor(np.linalg.inv(m_stk_arr), dtype=torch.float32))

        # 8-Coef 实测标定分母与符号（默认 Q8=256，严格按 cr+, cb-, cr-, cb+ 四象限加性混合）
        c8m = cm["coef_8"]
        self.s_cb2cr = float(c8m["cross_denom_cb2cr"])
        self.s_cr2cb = float(c8m["cross_denom_cr2cb"])
        cam = c8m.get("cross_axis_map", {})
        self.c8_cr_pos_idx = int(cam.get("cr_pos_to_cb_idx", 0))
        self.c8_cb_neg_idx = int(cam.get("cb_neg_to_cr_idx", 1))
        self.c8_cr_neg_idx = int(cam.get("cr_neg_to_cb_idx", 2))
        self.c8_cb_pos_idx = int(cam.get("cb_pos_to_cr_idx", 3))
        self.c8_cr2cb_sign = float(cam.get("cr_pos_to_cb_sign", 1))
        self.c8_cb2cr_sign = float(cam.get("cb_pos_to_cr_sign", 1))

        # 5x9x9 3D LUT 参数与固件非线性色度查表（优先使用 nl_both）
        lm = cm["lut3d_5x9x9"]
        self.lut_nl_mode = str(lm.get("nl_mode", "linear"))
        self.lut_grid_scale = float(lm.get("grid_scale", 4.0))
        self.lut_c_scale = float(lm.get("c_scale", 0.75))
        self.lut_scale_y = float(lm.get("scale_y_with_shift", lm["scale_y"]))
        self.lut_y_shift = float(lm.get("y_axis_shift", 0.0))
        self.lut_scale_cb = float(lm["scale_cb"])
        self.lut_scale_cr = float(lm["scale_cr"])
        if "w_lut_3x3" in lm:
            w_lut = np.asarray(lm["w_lut_3x3"], dtype=np.float32)
        else:
            w_lut = np.diag([self.lut_scale_y, self.lut_scale_cb, self.lut_scale_cr]).astype(np.float32)
        self.register_buffer("w_lut_3x3", torch.from_numpy(w_lut))
        self.lut3d_perm = list(sr["lut3d_perm"])

        if self.lut_nl_mode == "nl_both" and "lut3d_nl_fwd_129" in sr and "lut3d_nl_inv_513" in sr:
            fwd = np.asarray(sr["lut3d_nl_fwd_129"], dtype=np.float32)
            inv = np.asarray(sr["lut3d_nl_inv_513"], dtype=np.float32)
            fwd_sym = np.concatenate([-fwd[:0:-1], fwd])
            inv_sym = np.concatenate([-inv[:0:-1], inv])
            self.register_buffer("lut_nl_fwd_sym", torch.from_numpy(fwd_sym))
            self.register_buffer("lut_nl_inv_sym", torch.from_numpy(inv_sym))
            self.lut_nl_active = True
        else:
            self.lut_nl_active = False

        stock_lut_raw = sr.get("lut3d_standard_deltas")
        if stock_lut_raw is not None and len(stock_lut_raw) == 405:
            stock_lut_arr = np.asarray(stock_lut_raw, dtype=np.float32).reshape(5, 9, 9, 3)
            self.register_buffer("stock_lut3d_delta", torch.from_numpy(stock_lut_arr))
        else:
            self.stock_lut3d_delta = None

        # 可训练硬件参数（均使用连续影子权重 + STE 整数化）
        # 1) Q10 Matrix (matrix_mul=True 时以 1024 单位阵初始化，否则以原厂基准初始化)
        if self.matrix_mul:
            init_mat = torch.eye(3, dtype=torch.float32) * 1024.0
        else:
            init_mat = torch.tensor(sr["matrix_q10_6500k"], dtype=torch.float32).reshape(3, 3)
        self.mat_q10 = nn.Parameter(init_mat)

        # 2) EC_Gamma 96 节点（以原厂 sub1 y96 初始化）
        self.ec_y96 = nn.Parameter(torch.tensor(sr["ec_sub1_y96"], dtype=torch.float32))

        # 3) 8-Coef [cross_0..3, diag_4..7] —— stock_coef8 保留原厂基准，初始交叉项受 max_cross 约束
        self.stock_coef8 = list(sr["coef8_6500k"])
        self.register_buffer("stock_coef8_t", torch.tensor(self.stock_coef8, dtype=torch.float32))
        init_coef = list(self.stock_coef8)
        for i in range(4):
            init_coef[i] = float(max(-self.max_cross, min(self.max_cross, init_coef[i])))
        self.coef8 = nn.Parameter(torch.tensor(init_coef, dtype=torch.float32))

        # 4) 5x9x9x3 3D LUT delta
        self.lut3d_delta = nn.Parameter(torch.zeros((5, 9, 9, 3), dtype=torch.float32))

    @torch.no_grad()
    def srgb_to_pre_ec_linear(self, srgb01: np.ndarray, strip_stock_lut: bool = False) -> np.ndarray:
        """逆序剥离原厂 Stock LUT(可选) -> H2 Stock Coef8 -> sub1^{-1}，反推进入 Matrix/EC_Gamma 前的线性信号 [0..8192]。"""
        rgb255 = np.clip(srgb01, 0.0, 1.0) * 255.0
        r, g, b = rgb255[..., 0], rgb255[..., 1], rgb255[..., 2]
        y = 0.299 * r + 0.587 * g + 0.114 * b
        cb_o = -0.168736 * r - 0.331264 * g + 0.5 * b
        cr_o = 0.5 * r - 0.418688 * g - 0.081312 * b

        if strip_stock_lut and self.stock_lut3d_delta is not None:
            ycc_st = torch.from_numpy(np.stack([y, cb_o, cr_o], axis=-1).astype(np.float32))
            ycc_clean = ycc_st.clone()
            for _ in range(10):
                ycc_clean = ycc_st - (self._eval_lut3d(ycc_clean, self.stock_lut3d_delta) - ycc_clean)
            y = ycc_clean[:, 0].cpu().numpy().astype(np.float64)
            cb_o = ycc_clean[:, 1].cpu().numpy().astype(np.float64)
            cr_o = ycc_clean[:, 2].cpu().numpy().astype(np.float64)

        c = self.stock_coef8
        # H2 第二步为正定对角缩放（同号保号），可先精确剥离对角增益还原 cb_m, cr_m
        g_cr_o = np.where(cr_o >= 0.0, c[4] / 64.0, c[6] / 64.0)
        g_cb_o = np.where(cb_o < 0.0, c[5] / 64.0, c[7] / 64.0)
        cb_m = cb_o / np.maximum(g_cb_o, 1e-6)
        cr_m = cr_o / np.maximum(g_cr_o, 1e-6)

        cb_i = np.zeros_like(cb_m)
        cr_i = np.zeros_like(cr_m)
        for scb in (1, -1):
            for scr in (1, -1):
                k_cb2cr = self.c8_cb2cr_sign * (c[self.c8_cb_pos_idx] if scb > 0 else c[self.c8_cb_neg_idx]) / self.s_cb2cr
                k_cr2cb = self.c8_cr2cb_sign * (c[self.c8_cr_pos_idx] if scr > 0 else c[self.c8_cr_neg_idx]) / self.s_cr2cb
                mat2 = np.array([[1.0, k_cr2cb], [k_cb2cr, 1.0]], dtype=np.float64)
                sol = np.column_stack([cb_m, cr_m]) @ np.linalg.inv(mat2).T
                ok = (
                    (sol[:, 0] >= -1e-6) if scb > 0 else (sol[:, 0] < 1e-6)
                ) & ((sol[:, 1] >= -1e-6) if scr > 0 else (sol[:, 1] < 1e-6))
                cb_i[ok] = sol[ok, 0]
                cr_i[ok] = sol[ok, 1]

        rgb_ec = np.stack(
            [y + 1.402 * cr_i, y - 0.344136 * cb_i - 0.714136 * cr_i, y + 1.772 * cb_i],
            axis=-1,
        )
        rgb_ec = np.clip(rgb_ec, 0.0, 255.0)
        x1 = self.ec_x1.cpu().numpy()
        y1 = self.ec_y1_stock.cpu().numpy()
        return np.interp(rgb_ec / 255.0 * 65500.0, y1, x1).astype(np.float32)

    def _quantized_params(self) -> tuple[torch.Tensor, torch.Tensor, torch.Tensor, torch.Tensor]:
        mat_q = ste_round_clamp(self.mat_q10, -4096.0, 4096.0)
        ec_q = ste_round_clamp(self.ec_y96, 0.0, 65500.0)
        c_lim = self.max_cross
        coef_cross = ste_round_clamp(self.coef8[:4], -c_lim, c_lim)
        coef_diag = ste_round_clamp(self.coef8[4:], 0.0, 255.0)
        coef_q = torch.cat([coef_cross, coef_diag], dim=0)
        lut_q = ste_round_clamp(self.lut3d_delta, -64.0, 63.0)
        return mat_q, ec_q, coef_q, lut_q

    def _interp_ec_sub1(self, x_lin: torch.Tensor, ec_y96: torch.Tensor) -> torch.Tensor:
        """可微分段线性插值：x_lin ∈ [0, 8192] -> y_ec ∈ [0, 65500]。"""
        y_nodes = torch.cat([ec_y96.new_zeros((1,)), ec_y96], dim=0)  # [97]
        x_nodes = self.ec_x1  # [97]
        xc = torch.clamp(x_lin, 0.0, float(x_nodes[-1].item()))
        # 搜索区间索引 idx ∈ [0, 95]
        idx = torch.searchsorted(x_nodes[1:-1], xc, right=True)
        x0 = x_nodes[idx]
        x1 = x_nodes[idx + 1]
        y0 = y_nodes[idx]
        y1 = y_nodes[idx + 1]
        t = (xc - x0) / torch.clamp(x1 - x0, min=1e-6)
        return y0 + t * (y1 - y0)

    def _interp_sym_1d(self, val: torch.Tensor, tbl_sym: torch.Tensor, half: int) -> torch.Tensor:
        """零点无折痕对称一维插值：[-half..+half] -> 分段线性输出。"""
        idx_f = torch.clamp(val + float(half), 0.0, float(2 * half))
        i0 = torch.clamp(torch.floor(idx_f).to(torch.long), 0, 2 * half - 1)
        frac = idx_f - i0.to(val.dtype)
        return tbl_sym[i0] + frac * (tbl_sym[i0 + 1] - tbl_sym[i0])

    def _eval_lut3d(self, ycc255: torch.Tensor, lut_delta: torch.Tensor) -> torch.Tensor:
        """可微 5x9x9 固件精确非线性色度查表：输入 (Y[0..255], Cb[-128..128], Cr[-128..128])。"""
        y = ycc255[..., 0] + self.lut_y_shift
        cb = ycc255[..., 1]
        cr = ycc255[..., 2]

        if self.lut_nl_active:
            cb_c = self._interp_sym_1d(cb * self.lut_grid_scale, self.lut_nl_inv_sym, 512)
            cr_c = self._interp_sym_1d(cr * self.lut_grid_scale, self.lut_nl_inv_sym, 512)
        else:
            cb_c = cb
            cr_c = cr

        # grid_sample 规范化坐标 [-1, 1]：D=5 (Y: 0..256), H=9 (Cb_c: -128..128), W=9 (Cr_c: -128..128)
        gy = torch.clamp(y / 256.0, 0.0, 1.0) * 2.0 - 1.0
        gcb = torch.clamp((cb_c + 128.0) / 256.0, 0.0, 1.0) * 2.0 - 1.0
        gcr = torch.clamp((cr_c + 128.0) / 256.0, 0.0, 1.0) * 2.0 - 1.0

        # PyTorch 5D grid_sample grid 末维顺序为 (W_cr, H_cb, D_y)
        n = ycc255.shape[0]
        grid = torch.stack([gcr, gcb, gy], dim=-1).view(1, 1, 1, n, 3)
        # lut_delta: [5, 9, 9, 3] -> [1, 3, 5, 9, 9] (N, C, D, H, W)
        vol = lut_delta.permute(3, 0, 1, 2).unsqueeze(0)
        sampled = F.grid_sample(vol, grid, mode="bilinear", padding_mode="border", align_corners=True)
        delta = sampled.view(3, n).transpose(0, 1)  # [N, 3] -> [dY, dCb, dCr]

        if self.lut_nl_active:
            y_out = torch.clamp(y + delta[:, 0], 0.0, 255.0)
            cb_out = self._interp_sym_1d(cb_c + delta[:, 1] * self.lut_c_scale, self.lut_nl_fwd_sym, 128) / self.lut_grid_scale
            cr_out = self._interp_sym_1d(cr_c + delta[:, 2] * self.lut_c_scale, self.lut_nl_fwd_sym, 128) / self.lut_grid_scale
            return torch.stack([y_out, cb_out, cr_out], dim=-1)
        return ycc255 + torch.matmul(delta, self.w_lut_3x3.T)

    def forward(
        self,
        x_in: torch.Tensor,
        use_coef8: bool = True,
        use_lut3d: bool = True,
    ) -> tuple[torch.Tensor, dict[str, torch.Tensor]]:
        mat_q, ec_q, coef_q, lut_q = self._quantized_params()

        # Stage 1: Q10 3x3 Matrix（经 T_mat 共轭到预处理 sRGB 线性域）
        m_cmd = mat_q / 1024.0
        m_rel = m_cmd if self.matrix_mul else torch.matmul(m_cmd, self.stock_mat_inv)
        m_eff = torch.matmul(torch.matmul(self.t_mat, m_rel), self.t_mat_inv)
        x_mat = torch.clamp(x_in @ m_eff.T, 0.0, float(self.ec_x1[-1].item()))

        # Stage 2: EC_Gamma 96 节点分段线插 (p=1.0 直接输出 0..255 sRGB)
        y_ec = self._interp_ec_sub1(x_mat, ec_q)
        rgb255 = y_ec / 65500.0 * 255.0

        # Stage 3: 8-Coef YCbCr 半轴色度矩阵（Probe B 实证硬件级联: c[0..3]=cr+,cb-,cr-,cb+）
        ycc = torch_rgb255_to_ycbcr601(rgb255)
        if use_coef8:
            y_ch, cb, cr = ycc[..., 0], ycc[..., 1], ycc[..., 2]
            c_cb2cr = self.c8_cb2cr_sign * torch.where(cb >= 0.0, coef_q[self.c8_cb_pos_idx], coef_q[self.c8_cb_neg_idx]) / self.s_cb2cr
            c_cr2cb = self.c8_cr2cb_sign * torch.where(cr >= 0.0, coef_q[self.c8_cr_pos_idx], coef_q[self.c8_cr_neg_idx]) / self.s_cr2cb
            cr_m = cr + c_cb2cr * cb
            cb_m = cb + c_cr2cb * cr

            # 再以交叉后的中间色度 (cb_m, cr_m) 符号选通对角增益：cr>=0->coef[4], <0->[6]; cb<0->[5], >=0->[7]
            g_cr = torch.where(cr_m >= 0.0, coef_q[4] / 64.0, coef_q[6] / 64.0)
            g_cb = torch.where(cb_m < 0.0, coef_q[5] / 64.0, coef_q[7] / 64.0)
            cr_out = g_cr * cr_m
            cb_out = g_cb * cb_m
            ycc = torch.stack([y_ch, cb_out, cr_out], dim=-1)

        # Stage 4: 5x9x9 3D LUT
        if use_lut3d:
            ycc = self._eval_lut3d(ycc, lut_q)

        rgb_out_01 = torch.clamp(torch_ycbcr601_to_rgb255(ycc) / 255.0, 0.0, 1.0)
        aux = {"mat_q": mat_q, "ec_q": ec_q, "coef_q": coef_q, "lut_q": lut_q, "ycc_out": ycc}
        return rgb_out_01, aux


# ============================================================================
# 3. 损失函数与两阶段 QAT 训练引擎
# ============================================================================

def compute_lut3d_laplacian(lut_q: torch.Tensor) -> torch.Tensor:
    """5x9x9 三维二阶平滑正则，避免色阶断裂或孤立尖峰。"""
    dy2 = lut_q[2:, :, :] - 2.0 * lut_q[1:-1, :, :] + lut_q[:-2, :, :]
    dcb2 = lut_q[:, 2:, :] - 2.0 * lut_q[:, 1:-1, :] + lut_q[:, :-2, :]
    dcr2 = lut_q[:, :, 2:] - 2.0 * lut_q[:, :, 1:-1] + lut_q[:, :, :-2]
    return torch.mean(dy2 ** 2) + torch.mean(dcb2 ** 2) + torch.mean(dcr2 ** 2)


def compute_loss(
    pred_01: torch.Tensor,
    tgt_01: torch.Tensor,
    is_gray: torch.Tensor,
    aux: dict[str, torch.Tensor],
    use_coef8: bool,
    use_lut3d: bool,
    preserve_gray: float = 0.08,
    stock_coef8: torch.Tensor | None = None,
    sample_weights: torch.Tensor | None = None,
    lut_lap_w: float = 0.008,
    lut_norm_w: float = 0.025,
    mat_off_w: float = 6.0,
) -> tuple[torch.Tensor, dict[str, float]]:
    lab_p = torch_srgb_to_lab(pred_01)
    lab_t = torch_srgb_to_lab(tgt_01)
    de00_safe = differentiable_de00_loss(lab_p, lab_t)
    de76 = torch.sqrt(torch.sum((lab_p - lab_t) ** 2, dim=-1) + 1e-6)
    color_err = de00_safe + 0.15 * de76
    if sample_weights is not None:
        loss_de = torch.sum(sample_weights * color_err) / (torch.sum(sample_weights) + 1e-8)
    else:
        loss_de = torch.mean(color_err)
    loss_rgb = F.mse_loss(pred_01, tgt_01) * 40.0

    # EC_Gamma 严格单调增 + 曲线二阶光滑惩罚
    ec_q = aux["ec_q"]
    ec_diff = ec_q[1:] - ec_q[:-1]
    loss_mono = torch.sum(F.relu(1.0 - ec_diff)) * 0.05
    ec_d2 = ec_q[2:] - 2.0 * ec_q[1:-1] + ec_q[:-2]
    loss_ec_smooth = torch.mean((ec_d2 / 655.0) ** 2) * 0.25

    # 灰轴中性保持：仅当目标自身也是中性灰时约束预测灰阶 chroma 贴近目标灰阶 chroma
    loss_gray = pred_01.new_tensor(0.0)
    if torch.any(is_gray):
        chroma_p = lab_p[is_gray, 1:]
        chroma_t = lab_t[is_gray, 1:]
        loss_gray = torch.mean((chroma_p - chroma_t) ** 2) * preserve_gray

    # 能量分层约束：矩阵行和灰平衡锚定 1024 附近（防偏绿与 T_left 失真），8-Coef 锚定原厂安全区间，3D LUT 保持低范数平滑
    mat_q = aux["mat_q"]
    row_sums = torch.sum(mat_q, dim=1)
    loss_mat_bal = torch.mean(((row_sums - torch.mean(row_sums)) / 1024.0) ** 2) * 180.0
    loss_mat_sum = ((torch.mean(row_sums) - 1024.0) / 1024.0) ** 2 * 120.0
    eye_mask = 1.0 - torch.eye(3, device=mat_q.device, dtype=mat_q.dtype)
    loss_mat_off = torch.mean(((mat_q * eye_mask) / 1024.0) ** 2) * mat_off_w
    loss_reg = loss_mat_bal + loss_mat_sum + loss_mat_off
    if use_coef8:
        coef_q = aux["coef_q"]
        loss_reg = loss_reg + torch.mean((coef_q[:4] / 64.0) ** 2) * 0.02
        if stock_coef8 is not None:
            loss_reg = loss_reg + torch.mean(((coef_q[4:] - stock_coef8[4:]) / 64.0) ** 2) * 0.02
    if use_lut3d:
        lut_q = aux["lut_q"]
        loss_reg = (
            loss_reg
            + compute_lut3d_laplacian(lut_q) * lut_lap_w
            + torch.mean((lut_q / 63.0) ** 2) * lut_norm_w
        )

    total = loss_de + loss_rgb + loss_mono + loss_ec_smooth + loss_gray + loss_reg
    stats = {
        "total": float(total.item()),
        "de": float(loss_de.item()),
        "gray_c": float(torch.sqrt(torch.mean((lab_p[is_gray, 1:] - lab_t[is_gray, 1:]) ** 2) + 1e-6).item())
        if torch.any(is_gray)
        else 0.0,
    }
    return total, stats


def enforce_monotone_sub0_sub1(ec_sub1_y: np.ndarray, calib_data: dict[str, Any]) -> tuple[list[int], list[int]]:
    """确保导出的 96 节点整数严格单调增 [0..65500]，并基于增量比例同步派生 sub0_y96。"""
    y1 = np.clip(np.round(ec_sub1_y), 0, 65500).astype(np.int64)
    for i in range(1, 96):
        if y1[i] < y1[i - 1]:
            y1[i] = y1[i - 1]

    # 按原厂 sub0 / sub1 在 x 坐标的相对比例推导兼容 sub0（保证两个硬件表均严格合法递增）
    sr = calib_data["stock_reference"]
    x1 = build_ec_x_coords(sr["ec_seg_start"], sr["ec_seg_width"], sr["ec_sub1_exps"])[1:]
    x0 = build_ec_x_coords(sr["ec_seg_start"], sr["ec_seg_width"], sr["ec_sub0_exps"])[1:]
    y1_stock = np.maximum(np.array(sr["ec_sub1_y96"], dtype=np.float64), 1.0)
    y0_stock = np.array(sr["ec_sub0_y96"], dtype=np.float64)
    ratio = np.interp(x0, x1, y1.astype(np.float64) / y1_stock)
    y0 = np.clip(np.round(y0_stock * ratio), 0, 65500).astype(np.int64)
    for i in range(1, 96):
        if y0[i] < y0[i - 1]:
            y0[i] = y0[i - 1]
    return y0.tolist(), y1.tolist()


def pack_lut_word(dy: int, dcb: int, dcr: int) -> int:
    dy_c = max(-64, min(63, int(dy)))
    dcb_c = max(-64, min(63, int(dcb)))
    dcr_c = max(-64, min(63, int(dcr)))
    return ((dy_c & 0x7F) << 16) | ((dcb_c & 0x7F) << 8) | (dcr_c & 0x7F)


def blend_live_matrix(photo_mat: list[int], strength: float = 0.85) -> list[int]:
    """为 LiveView 生成温和低噪点的联动矩阵（保留主体色彩但减弱高饱和边角振荡）。"""
    ident = [1024, 0, 0, 0, 1024, 0, 0, 0, 1024]
    return [int(round(idv + (pv - idv) * strength)) for idv, pv in zip(ident, photo_mat)]


def blend_live_coef(photo_coef: list[int], stock_coef: list[int], strength: float = 0.95) -> list[int]:
    return [int(round(sv + (pv - sv) * strength)) for sv, pv in zip(stock_coef, photo_coef)]


def train_look(
    src_np: np.ndarray,
    tgt_np: np.ndarray,
    is_gray_np: np.ndarray,
    calib_data: dict[str, Any],
    name: str,
    source_meta: dict[str, Any],
    steps_stage1: int = 350,
    steps_stage2_coef: int = 250,
    steps_stage2_joint: int = 600,
    preserve_gray: float = 0.08,
    matrix_mul: bool = True,
    max_cross: int = 0,
    strip_stock_lut: bool = False,
    sample_weights_np: np.ndarray | None = None,
    skin_weight: float = 2.0,
    lut_lap_w: float = 0.008,
    lut_norm_w: float = 0.025,
    mat_off_w: float = 6.0,
) -> tuple[dict[str, Any], np.ndarray]:
    if not (0 <= int(max_cross) <= 127):
        raise ValueError(f"max_cross 必须在 [0, 127] 内，实际收到: {max_cross}")
    max_cross_val = int(max_cross)

    torch.manual_seed(42)
    model = BionzLookForwardModel(calib_data, max_cross=float(max_cross_val), matrix_mul=matrix_mul)

    x_in_np = model.srgb_to_pre_ec_linear(src_np, strip_stock_lut=strip_stock_lut)
    x_in = torch.from_numpy(x_in_np)
    tgt_t = torch.from_numpy(tgt_np)
    gray_t = torch.from_numpy(is_gray_np)
    if sample_weights_np is None:
        sample_weights_np = build_memory_color_weights(src_np, is_gray_np, skin_boost=skin_weight)
    sw_t = torch.from_numpy(np.asarray(sample_weights_np, dtype=np.float32))

    loss_kw = {
        "preserve_gray": preserve_gray,
        "stock_coef8": model.stock_coef8_t,
        "sample_weights": sw_t,
        "lut_lap_w": lut_lap_w,
        "lut_norm_w": lut_norm_w,
        "mat_off_w": mat_off_w,
    }

    # ---------- Stage 1: 全局 Matrix + 96-knot EC_Gamma (保持原厂 Coef8 饱和基准) ----------
    model.coef8.requires_grad_(False)
    model.lut3d_delta.requires_grad_(False)
    opt1 = torch.optim.Adam([model.mat_q10, model.ec_y96], lr=25.0)
    sch1 = torch.optim.lr_scheduler.CosineAnnealingLR(opt1, T_max=max(1, steps_stage1), eta_min=2.0)
    for _ in range(steps_stage1):
        opt1.zero_grad()
        pred, aux = model(x_in, use_coef8=True, use_lut3d=False)
        loss, _ = compute_loss(pred, tgt_t, gray_t, aux, True, False, **loss_kw)
        loss.backward()
        opt1.step()
        sch1.step()

    # ---------- Stage 2a: 解冻 8-Coef 拟合色度半轴与交叉耦合 ----------
    model.coef8.requires_grad_(True)
    opt2a = torch.optim.Adam(
        [
            {"params": [model.coef8], "lr": 1.2},
            {"params": [model.mat_q10], "lr": 3.0},
            {"params": [model.ec_y96], "lr": 12.0},
        ]
    )
    for _ in range(steps_stage2_coef):
        opt2a.zero_grad()
        pred, aux = model(x_in, use_coef8=True, use_lut3d=False)
        loss, _ = compute_loss(pred, tgt_t, gray_t, aux, True, False, **loss_kw)
        loss.backward()
        opt2a.step()
        with torch.no_grad():
            model.coef8[:4].clamp_(-float(max_cross_val), float(max_cross_val))

    # ---------- Stage 2b: 解冻 5x9x9 3D LUT 并全通道 QAT 联合精调 ----------
    model.lut3d_delta.requires_grad_(True)
    opt2b = torch.optim.Adam(
        [
            {"params": [model.lut3d_delta], "lr": 0.45},
            {"params": [model.coef8], "lr": 0.35},
            {"params": [model.mat_q10], "lr": 1.5},
            {"params": [model.ec_y96], "lr": 6.0},
        ]
    )
    sch2b = torch.optim.lr_scheduler.CosineAnnealingLR(opt2b, T_max=max(1, steps_stage2_joint), eta_min=0.05)
    for _ in range(steps_stage2_joint):
        opt2b.zero_grad()
        pred, aux = model(x_in, use_coef8=True, use_lut3d=True)
        loss, _ = compute_loss(pred, tgt_t, gray_t, aux, True, True, **loss_kw)
        loss.backward()
        opt2b.step()
        sch2b.step()
        with torch.no_grad():
            model.coef8[:4].clamp_(-float(max_cross_val), float(max_cross_val))

    # 浮点后量化对比与最终导出
    with torch.no_grad():
        pred_qat, aux = model(x_in, use_coef8=True, use_lut3d=True)
        qat_metrics = compute_delta_e_metrics(pred_qat, tgt_t)
        qat_de = qat_metrics["de76_mean"]
        qat_de00 = qat_metrics["de00_mean"]
        photo_mat = [int(round(v)) for v in torch.clamp(aux["mat_q"], -4096, 4096).cpu().numpy().ravel()]
        photo_coef = [int(round(v)) for v in aux["coef_q"].cpu().numpy().ravel()]
        y0_list, y1_list = enforce_monotone_sub0_sub1(aux["ec_q"].cpu().numpy(), calib_data)
        lut_grid = np.clip(np.round(aux["lut_q"].cpu().numpy()), -64, 63).astype(np.int64)

        # 用精确导出整数覆盖一次做最终硬核真值验证
        model.mat_q10.copy_(torch.tensor(photo_mat, dtype=torch.float32).view(3, 3))
        model.ec_y96.copy_(torch.tensor(y1_list, dtype=torch.float32))
        model.coef8.copy_(torch.tensor(photo_coef, dtype=torch.float32))
        model.lut3d_delta.copy_(torch.tensor(lut_grid, dtype=torch.float32))
        pred_int, _ = model(x_in, use_coef8=True, use_lut3d=True)
        int_metrics = compute_delta_e_metrics(pred_int, tgt_t)
        quant_de = int_metrics["de76_mean"]
        quant_de00 = int_metrics["de00_mean"]
        lab_int = torch_srgb_to_lab(pred_int)
        lab_tgt = torch_srgb_to_lab(tgt_t)
        gray_max_chroma = (
            float(torch.max(torch.sqrt(torch.sum((lab_int[gray_t, 1:] - lab_tgt[gray_t, 1:]) ** 2, dim=-1) + 1e-6)).item())
            if torch.any(gray_t)
            else 0.0
        )

    # 按固件 0x63ED54FE 预置换生成 uint32[405]
    perm = model.lut3d_perm
    hw_words = [0] * 405
    grid_deltas: list[list[int]] = []
    for iy in range(5):
        for icb in range(9):
            for icr in range(9):
                idx = iy * 81 + icb * 9 + icr
                dy, dcb, dcr = int(lut_grid[iy, icb, icr, 0]), int(lut_grid[iy, icb, icr, 1]), int(lut_grid[iy, icb, icr, 2])
                grid_deltas.append([dy, dcb, dcr])
                hw_words[perm[idx]] = pack_lut_word(dy, dcb, dcr)

    live_coef = blend_live_coef(photo_coef, model.stock_coef8, 0.95)
    for i in range(4):
        live_coef[i] = max(-max_cross_val, min(max_cross_val, int(live_coef[i])))

    sr = calib_data["stock_reference"]
    recipe = {
        "schema_version": 1,
        "format": "zvp-color-look-v1",
        "license": "GPL-3.0-or-later",
        "name": name,
        "source": source_meta,
        "channels": {
            "matrix": True,
            "coef8": True,
            "gamma96": True,
            "lut3d": True,
        },
        "flags": {
            "matrix_mul": bool(matrix_mul),
            "force_lut_write": False,
            "strip_stock_lut": bool(strip_stock_lut),
        },
        "photo": {
            "mat3x3": photo_mat,
            "coef8": photo_coef,
        },
        "live": {
            "mat3x3": blend_live_matrix(photo_mat, 0.90),
            "coef8": live_coef,
        },
        "ec_gamma": {
            "active_subtable": "sub1",
            "sub0_y96": y0_list,
            "sub1_y96": y1_list,
            "sub0_exps": sr["ec_sub0_exps"],
            "sub1_exps": sr["ec_sub1_exps"],
        },
        "lut3d": {
            "dims": [5, 9, 9],
            "blend_y": 32,
            "blend_c": 32,
            "mode_flag": 1,
            "bypass_hi": 0,
            "grid_deltas": grid_deltas,
            "hw_words_permuted": hw_words,
        },
        "metrics": {
            "qat_mean_delta_e76": round(qat_de, 4),
            "quantized_mean_delta_e76": round(quant_de, 4),
            "quant_drop_delta_e76": round(abs(quant_de - qat_de), 5),
            "qat_mean_delta_e00": round(qat_de00, 4),
            "quantized_mean_delta_e00": round(quant_de00, 4),
            "quantized_median_delta_e00": round(int_metrics["de00_median"], 4),
            "quantized_p95_delta_e00": round(int_metrics["de00_p95"], 4),
            "quant_drop_delta_e00": round(abs(quant_de00 - qat_de00), 5),
            "gray_max_chroma_diff": round(gray_max_chroma, 4),
            "monotone_ok": all(y1_list[i] >= y1_list[i - 1] for i in range(1, 96)),
            "hardware_bounds_ok": (
                all(-127 <= v <= 127 for v in photo_coef[:4])
                and all(-max_cross_val <= v <= max_cross_val for v in photo_coef[:4])
                and all(-127 <= v <= 127 for v in live_coef[:4])
                and all(-max_cross_val <= v <= max_cross_val for v in live_coef[:4])
                and all(0 <= v <= 255 for v in photo_coef[4:])
                and all(-64 <= v <= 63 for trip in grid_deltas for v in trip)
                and all(0 <= v <= 65500 for v in y1_list)
            ),
        },
    }
    return recipe, pred_int.cpu().numpy()


def render_preview_comparison(src_np: np.ndarray, tgt_np: np.ndarray, pred_np: np.ndarray, out_png: Path) -> None:
    """渲染对比预览网格（前 64 个色块：上左=输入, 上右=目标LUT, 下=硬件量化模拟）。"""
    n_show = min(64, len(src_np))
    cols, rows = 8, (n_show + 7) // 8
    cell = 56
    pad = 8
    w = cols * cell + pad * 2
    h = rows * cell + pad * 2 + 28
    img = Image.new("RGB", (w, h), (26, 26, 26))
    draw = ImageDraw.Draw(img)
    draw.text((pad, 6), "Top-L: Input | Top-R: Target | Bottom: ZV-E10 HW Sim", fill=(230, 230, 230))
    for i in range(n_show):
        r, c = i // cols, i % cols
        x0 = pad + c * cell + 3
        y0 = pad + 26 + r * cell + 3
        bw = cell - 6
        bh = (cell - 6) // 2
        s = tuple(int(np.clip(round(v * 255), 0, 255)) for v in src_np[i])
        t = tuple(int(np.clip(round(v * 255), 0, 255)) for v in tgt_np[i])
        p = tuple(int(np.clip(round(v * 255), 0, 255)) for v in pred_np[i])
        draw.rectangle([x0, y0, x0 + bw // 2, y0 + bh], fill=s)
        draw.rectangle([x0 + bw // 2, y0, x0 + bw, y0 + bh], fill=t)
        draw.rectangle([x0, y0 + bh, x0 + bw, y0 + bw], fill=p)
    out_png.parent.mkdir(parents=True, exist_ok=True)
    img.save(out_png)


def main() -> int:
    parser = argparse.ArgumentParser(description="ZV-E10 Phase 2 优化版离线色彩滤镜训练器")
    group = parser.add_mutually_exclusive_group(required=True)
    group.add_argument("--cube", type=Path, help="输入 .cube 3D LUT 路径")
    group.add_argument("--dcp", type=Path, help="输入 Adobe .dcp 相机配置文件路径")
    group.add_argument("--pairs-dir", type=Path, help="输入成对参考图目录（含 input/ & target/ 或 before/after）")
    parser.add_argument("--base-cube", type=Path, default=None, help="当使用 --cube 时的基准 LUT（如 Standard .cube，提取相对风格差异）")
    parser.add_argument("--base-dcp", type=Path, default=None, help="当使用 --dcp 时的基准 Standard .dcp（提取相对风格差异）")
    parser.add_argument("--dcp-raw-exposure", action="store_true", help="保留 target 与 base DCP 间的 BaselineExposureOffset 差值")
    parser.add_argument("--input-space", choices=["srgb", "slog3", "linear", "prophoto18"], default="srgb", help=".cube 输入色彩空间")
    parser.add_argument("--ev-shift", type=float, default=0.0, help="当 input-space=slog3 时的 CineEI EV 补偿")
    parser.add_argument("--calib", type=Path, default=DEFAULT_CALIB_JSON, help="硬件响应标定 JSON 路径")
    parser.add_argument("--name", type=str, default=None, help="滤镜展示名称")
    parser.add_argument("--out", type=Path, required=True, help="输出单滤镜 JSON 路径")
    parser.add_argument("--preview", type=Path, default=None, help="可选输出前后对比模拟图 (.png)")
    parser.add_argument("--preserve-gray", type=float, default=0.08, help="灰轴中性约束权重")
    parser.add_argument("--skin-weight", type=float, default=2.0, help="中低饱和记忆色与肤色弧段加权系数（0 关闭）")
    parser.add_argument("--lut-lap-w", type=float, default=0.008, help="3D LUT 三维拉普拉斯平滑权重")
    parser.add_argument("--lut-norm-w", type=float, default=0.025, help="3D LUT 幅值 L2 正则权重")
    parser.add_argument("--anchor-shot-json", type=Path, default=None, help="实拍基准色卡采样 JSON（启用真机基准闭环对齐）")
    parser.add_argument("--anchor-arw", type=Path, default=None, help="同场基准 .ARW 路径（与 --anchor-shot-json 配套使用）")
    parser.add_argument("--anchor-ev", type=float, default=None, help="真机锚点对齐 --base-dcp 的全局 EV（默认自动扫描最优）")
    parser.add_argument("--anchor-repeat", type=int, default=3, help="真机锚点在混合样本中的重复权重次数（默认 3）")
    parser.add_argument("--max-cross", type=int, default=0, help="8-Coef 交叉耦合项 coef8[0..3] 允许最大幅值（0..127，默认 0 关闭交叉偏色风险）")
    parser.add_argument("--no-matrix-mul", action="store_true", help="关闭 MATRIX_MUL 保留 AWB 标志（默认开启）")
    parser.add_argument(
        "--strip-stock-lut",
        dest="strip_stock_lut",
        action=argparse.BooleanOptionalAction,
        default=None,
        help="从输入基准逆解剥离原厂 Standard 3D LUT（--base-cube / --base-dcp 默认开启，其余默认关闭）",
    )
    parser.add_argument("--quick", action="store_true", help="快速训练模式（缩短迭代步数）")
    args = parser.parse_args()

    calib_data = json.loads(args.calib.read_text(encoding="utf-8"))
    strip_stock_lut = (
        bool(args.strip_stock_lut)
        if args.strip_stock_lut is not None
        else bool(args.base_cube is not None or args.base_dcp is not None)
    )
    if args.cube:
        if args.base_cube is not None:
            src_np, tgt_np, gray_np, title = build_training_samples_from_paired_cubes(
                args.cube, args.base_cube, args.input_space, ev_shift=args.ev_shift
            )
        else:
            src_np, tgt_np, gray_np, title = build_training_samples_from_cube(
                args.cube, args.input_space, ev_shift=args.ev_shift
            )
        source_meta = {
            "type": "cube",
            "file": args.cube.name,
            "base_file": args.base_cube.name if args.base_cube else None,
            "title": title,
            "input_space": args.input_space,
            "ev_shift": args.ev_shift,
        }
    elif args.dcp:
        src_np, tgt_np, gray_np, title = build_training_samples_from_dcp(
            args.dcp, base_dcp_path=args.base_dcp, match_exposure=not args.dcp_raw_exposure
        )
        source_meta = {
            "type": "dcp",
            "file": args.dcp.name,
            "base_file": args.base_dcp.name if args.base_dcp else None,
            "title": title,
        }
        if args.anchor_shot_json is not None:
            if args.anchor_arw is None:
                parser.error("使用 --anchor-shot-json 时必须同时提供 --anchor-arw")
            src_np, tgt_np, gray_np = apply_camera_anchor_from_shot(
                src_np,
                tgt_np,
                gray_np,
                shot_json_path=args.anchor_shot_json,
                arw_path=args.anchor_arw,
                dcp_path=args.dcp,
                base_dcp_path=args.base_dcp,
                match_exposure=not args.dcp_raw_exposure,
                anchor_ev=args.anchor_ev,
                anchor_repeat=args.anchor_repeat,
            )
            source_meta["camera_anchor"] = args.anchor_shot_json.name
    else:
        src_np, tgt_np, gray_np, title = load_pairs_dir(args.pairs_dir)
        source_meta = {
            "type": "image_pairs",
            "dir": str(args.pairs_dir),
            "title": title,
        }

    look_name = args.name or title
    s1, s2c, s2j = (140, 100, 180) if args.quick else (350, 250, 600)
    recipe, pred_np = train_look(
        src_np=src_np,
        tgt_np=tgt_np,
        is_gray_np=gray_np,
        calib_data=calib_data,
        name=look_name,
        source_meta=source_meta,
        steps_stage1=s1,
        steps_stage2_coef=s2c,
        steps_stage2_joint=s2j,
        preserve_gray=args.preserve_gray,
        matrix_mul=not args.no_matrix_mul,
        max_cross=args.max_cross,
        strip_stock_lut=strip_stock_lut,
        skin_weight=args.skin_weight,
        lut_lap_w=args.lut_lap_w,
        lut_norm_w=args.lut_norm_w,
    )

    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_text(json.dumps(recipe, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    if args.preview:
        render_preview_comparison(src_np, tgt_np, pred_np, args.preview)

    m = recipe["metrics"]
    print(f"OK 导出滤镜 JSON: {args.out}")
    print(f"  名称: {recipe['name']} | samples={len(src_np)}")
    print(f"  QAT ΔE76={m['qat_mean_delta_e76']:.3f} -> 整型导出 ΔE76={m['quantized_mean_delta_e76']:.3f} (量化落差={m['quant_drop_delta_e76']:.4f})")
    print(
        f"  QAT ΔE00={m['qat_mean_delta_e00']:.3f} -> 整型导出 ΔE00={m['quantized_mean_delta_e00']:.3f} "
        f"(median={m['quantized_median_delta_e00']:.3f}, P95={m['quantized_p95_delta_e00']:.3f})"
    )
    print(f"  灰轴最大色度差={m['gray_max_chroma_diff']:.3f} | monotone={m['monotone_ok']} | hw_bounds={m['hardware_bounds_ok']}")
    print(f"  Matrix(photo)={recipe['photo']['mat3x3']}")
    print(f"  Coef8 (photo)={recipe['photo']['coef8']}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
