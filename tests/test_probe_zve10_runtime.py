#!/usr/bin/env python3
"""tools/probe_zve10_runtime.py 的离线单元测试（无需连接真机 USB）。"""
from __future__ import annotations

import os
import struct
import sys
import tempfile
import unittest
from unittest import mock

REPO_ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
TOOLS_DIR = os.path.join(REPO_ROOT, "tools")
if TOOLS_DIR not in sys.path:
    sys.path.insert(0, TOOLS_DIR)

import probe_zve10_runtime as probe


SAMPLE_KEMCO = (
    b"kernel.log=0\r\n"
    b"warm.mode=2\r\n"
    b"warm.device=/dev/nflasha5\r\n"
)


class ProbeRuntimeTests(unittest.TestCase):
    def test_vietnamese_ui_selects_its_own_build(self) -> None:
        self.assertEqual(
            probe.resolve_default_so("vi"),
            os.path.join(REPO_ROOT, "build-arm-vi", "libzve10plugin.so"),
        )

    def test_kemco_warm_mode_roundtrip_exact_1_byte(self) -> None:
        cur, off = probe.parse_kemco_warm_mode(SAMPLE_KEMCO)
        self.assertEqual(cur, "2")
        self.assertEqual(SAMPLE_KEMCO[off : off + 1], b"2")

        cold = probe.patch_kemco_warm_mode(SAMPLE_KEMCO, "0")
        self.assertEqual(len(cold), len(SAMPLE_KEMCO))
        self.assertEqual(sum(1 for a, b in zip(SAMPLE_KEMCO, cold) if a != b), 1)
        self.assertEqual(probe.parse_kemco_warm_mode(cold)[0], "0")
        self.assertIn(b"\r\nwarm.mode=0\r\n", cold)

        # 幂等性
        self.assertEqual(probe.patch_kemco_warm_mode(cold, "0"), cold)

        # 可逆还原
        warm = probe.patch_kemco_warm_mode(cold, "2")
        self.assertEqual(warm, SAMPLE_KEMCO)

    def test_kemco_rejects_invalid_or_duplicate_entries(self) -> None:
        with self.assertRaises(ValueError):
            probe.parse_kemco_warm_mode(b"foo=1\nbar=2\n")
        with self.assertRaises(ValueError):
            probe.parse_kemco_warm_mode(b"warm.mode=2\nwarm.mode=0\n")
        with self.assertRaises(ValueError):
            probe.patch_kemco_warm_mode(SAMPLE_KEMCO, "1")
        with self.assertRaises(ValueError):
            probe.patch_kemco_warm_mode(b"warm.mode=9\n", "0")

    def test_parse_firmware_probe_slices(self) -> None:
        ok = probe.parse_firmware_probe_slices(b"\x90\xb5\x95\xb0\x20")
        self.assertTrue(ok["net_ok"])
        self.assertTrue(ok["caution_ok"])
        self.assertEqual(ok["net_hex"], "90 b5 95 b0")
        self.assertEqual(ok["caution_hex"], "20")

        bad = probe.parse_firmware_probe_slices(b"\x90\xb5\x95\xb1\x20")
        self.assertFalse(bad["net_ok"])
        self.assertTrue(bad["caution_ok"])

        with self.assertRaises(ValueError):
            probe.parse_firmware_probe_slices(b"\x90\xb5")

    def test_extract_cmdline_and_boot_guard(self) -> None:
        self.assertEqual(
            probe.extract_cmdline_warm_mode("console=ttyS0 warm.mode=2 root=/dev/nflasha15"),
            "2",
        )
        self.assertIsNone(probe.extract_cmdline_warm_mode("console=ttyS0 quiet"))

        raw_bg = struct.pack("<IIII", probe.ZVP_BOOT_GUARD_MAGIC, 1, 2, 3)
        bg = probe.parse_boot_guard_bytes(raw_bg)
        self.assertIsNotNone(bg)
        self.assertEqual(bg["magic_ok"], 1)
        self.assertEqual(bg["fail_count"], 2)
        self.assertEqual(bg["trip_count"], 3)

    def test_stage_push_file_uses_jiritsu_staging_for_non_jiritsu_paths(self) -> None:
        calls: list[list[str]] = []

        def fake_run_cam(args, timeout=60.0):
            calls.append(args)
            res = mock.MagicMock()
            res.returncode = 0
            res.stdout = "-rwxr-xr-x    1 0        0               5 Jan  1 00:00 /tmp/libzve10plugin.so\n[exit=0]\n" if args[0] == "sh" else "OK\n"
            res.stderr = ""
            return res

        fd, tmp_file = tempfile.mkstemp(prefix="zvp_ut_", suffix=".so")
        os.close(fd)
        try:
            with open(tmp_file, "wb") as f:
                f.write(b"12345")
            with mock.patch.object(probe, "run_cam", side_effect=fake_run_cam):
                probe.stage_push_file(tmp_file, "/tmp/libzve10plugin.so", file_mode="0755")
        finally:
            os.remove(tmp_file)

        self.assertEqual(len(calls), 2)
        self.assertEqual(calls[0][0], "put")
        self.assertTrue(calls[0][2].startswith("/tmp/jiritsu/_zvp_stage_"))
        self.assertEqual(calls[1][0], "sh")
        self.assertIn("/tmp/libzve10plugin.so", calls[1][1])
        self.assertIn("mv ", calls[1][1])

    def test_switch_kemco_warm_mode_backups_and_rolls_back_on_mismatch(self) -> None:
        with tempfile.TemporaryDirectory() as tmp_bak_dir:
            pushed: list[bytes] = []

            def fake_pull(remote_path: str) -> bytes:
                self.assertEqual(remote_path, probe.REMOTE_KEMCO_PATH)
                # 第一次调用返回原厂内容，第二次回读也返回修改后的内容（测试成功链路）
                return SAMPLE_KEMCO if not pushed else pushed[-1]

            def fake_push(local_path: str, remote_path: str, file_mode: str = "0644") -> None:
                self.assertEqual(remote_path, probe.REMOTE_KEMCO_PATH)
                with open(local_path, "rb") as f:
                    pushed.append(f.read())

            with mock.patch.object(probe, "BACKUP_KEMCO_DIR", tmp_bak_dir), \
                 mock.patch.object(probe, "stage_pull_bytes", side_effect=fake_pull), \
                 mock.patch.object(probe, "stage_push_file", side_effect=fake_push):
                rc = probe._switch_kemco_warm_mode("0")

            self.assertEqual(rc, 0)
            self.assertEqual(len(pushed), 1)
            self.assertEqual(probe.parse_kemco_warm_mode(pushed[0])[0], "0")
            self.assertTrue(os.path.isfile(os.path.join(tmp_bak_dir, "kemco.txt.orig")))

            # 回读不一致时应触发自动回滚写回原厂 SAMPLE_KEMCO
            pushed_bad: list[bytes] = []
            pull_seq = [SAMPLE_KEMCO, b"corrupted\nwarm.mode=0\n"]

            def fake_push_rb(local_path: str, remote_path: str, file_mode: str = "0644") -> None:
                with open(local_path, "rb") as f:
                    pushed_bad.append(f.read())

            with mock.patch.object(probe, "BACKUP_KEMCO_DIR", tmp_bak_dir), \
                 mock.patch.object(probe, "stage_pull_bytes", side_effect=pull_seq), \
                 mock.patch.object(probe, "stage_push_file", side_effect=fake_push_rb):
                rc2 = probe._switch_kemco_warm_mode("0")

            self.assertEqual(rc2, 2)
            self.assertEqual(len(pushed_bad), 2)
            self.assertEqual(pushed_bad[-1], SAMPLE_KEMCO)

    def test_check_ignores_missing_backup_dir_and_uses_no_od(self) -> None:
        sh_commands: list[str] = []

        def fake_run_cam(args, timeout=60.0):
            res = mock.MagicMock()
            res.returncode = 0
            res.stderr = ""
            if args[0] == "info":
                res.stdout = "Sony ZV-E10\n"
            elif args[0] == "sh":
                sh_commands.append(args[1])
                res.stdout = "ZVP_CAM_OK\nIM_PID=123\ncmdline=warm.mode=0\n5\n"
            elif args[0] == "get":
                with open(args[2], "wb") as f:
                    f.write(b"\x90\xb5\x95\xb0\x20")
                res.stdout = "OK\n"
            else:
                res.stdout = "OK\n"
            return res

        with mock.patch.object(probe, "run_cam", side_effect=fake_run_cam):
            rc = probe.cmd_check()

        self.assertEqual(rc, 0)
        joined = "\n".join(sh_commands)
        self.assertNotIn("doctor", joined)
        self.assertNotIn(" od ", joined)
        self.assertIn("dd if=/usr/lib/libNetService.so", joined)

    def test_cleanup_cmd_includes_all_legacy_plugins_temp_globs_and_logs(self) -> None:
        cmd = probe._build_remote_cleanup_cmd(clear_unmapped_target=True)
        for p in probe.REMOTE_LEGACY_SO_PATHS:
            self.assertIn(p, cmd)
        for p in probe.REMOTE_LOG_PATHS:
            self.assertIn(p, cmd)
        for g in probe.REMOTE_STALE_GLOBS:
            self.assertIn(g, cmd)
        for cfg in probe.REMOTE_CONFIG_PATHS:
            self.assertNotIn(cfg, cmd)
        self.assertIn(probe.REMOTE_TMP_SO, cmd)
        self.assertIn("/proc/$PID/maps", cmd)

        cmd_full = probe._build_remote_cleanup_cmd(clear_unmapped_target=True, include_configs=True)
        for cfg in probe.REMOTE_CONFIG_PATHS:
            self.assertIn(cfg, cmd_full)
        for cfg_dir in probe.REMOTE_CONFIG_DIRS:
            self.assertIn(cfg_dir, cmd_full)

    def test_uninstall_disables_preload_and_cleans_configs(self) -> None:
        events: list[tuple[str, bool, bool]] = []

        def fake_disable() -> int:
            events.append(("disable", False, False))
            return 0

        def fake_cleanup(clear_unmapped_target: bool = True, include_configs: bool = False):
            events.append(("cleanup", clear_unmapped_target, include_configs))
            res = mock.MagicMock()
            res.returncode = 0
            res.stdout = "CLEANED: /tmp/zvp_prefs.bin\nTARGET_MAPPED=1\n"
            res.stderr = ""
            return res

        with mock.patch.object(probe, "cmd_disable_preload", side_effect=fake_disable), \
             mock.patch.object(probe, "cleanup_remote_artifacts", side_effect=fake_cleanup):
            rc = probe.cmd_uninstall()

        self.assertEqual(rc, 0)
        self.assertEqual(events, [("disable", False, False), ("cleanup", True, True)])

    def test_stage_tmp_cleans_before_push_and_clears_logs_after(self) -> None:
        events: list[str] = []

        def fake_cleanup(clear_unmapped_target: bool = True):
            events.append(f"clean:{clear_unmapped_target}")
            res = mock.MagicMock()
            res.returncode = 0
            res.stdout = "CLEANED: /log/zve10plugin.log /tmp/libzve10plugin.so\nTARGET_MAPPED=0\n"
            res.stderr = ""
            return res

        def fake_push(local_path: str, remote_path: str, file_mode: str = "0644") -> None:
            events.append(f"push:{remote_path}:{file_mode}")

        def fake_cleanup_logs():
            events.append("clean_logs_after")
            res = mock.MagicMock()
            res.returncode = 0
            res.stdout = ""
            res.stderr = ""
            return res

        fd, tmp_so = tempfile.mkstemp(prefix="zvp_stage_ut_", suffix=".so")
        os.close(fd)
        try:
            with open(tmp_so, "wb") as f:
                f.write(b"\x7fELF" + b"\x00" * 64)
            with mock.patch.object(probe, "run_verify_abi", return_value=0), \
                 mock.patch.object(probe, "cleanup_remote_artifacts", side_effect=fake_cleanup), \
                 mock.patch.object(probe, "stage_push_file", side_effect=fake_push), \
                 mock.patch.object(probe, "cleanup_remote_logs", side_effect=fake_cleanup_logs):
                rc = probe.cmd_stage_tmp(tmp_so)
        finally:
            os.remove(tmp_so)

        self.assertEqual(rc, 0)
        self.assertEqual(
            events,
            [
                "clean:True",
                f"push:{probe.REMOTE_TMP_SO}:0755",
                "clean_logs_after",
            ],
        )

    def test_camtool_203_jiritsu_channel_routing_and_health(self) -> None:
        camtool_dir = os.path.join(REPO_ROOT, "third_party", "camtool")
        pmca_root = os.path.join(REPO_ROOT, "third_party", "pmca")
        self.assertTrue(os.path.isdir(os.path.join(pmca_root, "pmca")))
        env_backup = os.environ.get("PMCA_ROOT")
        os.environ["PMCA_ROOT"] = pmca_root
        if camtool_dir not in sys.path:
            sys.path.insert(0, camtool_dir)
        try:
            # 用 mock usb 模块确保离线测试不依赖物理 libusb 后端，仅覆盖真实业务逻辑
            import types
            fake_usb = types.ModuleType("usb")
            fake_usb.core = mock.MagicMock()
            fake_usb.util = mock.MagicMock()
            fake_usb.backend = types.ModuleType("usb.backend")
            fake_usb.backend.libusb1 = mock.MagicMock()
            fake_libusb_pkg = types.ModuleType("libusb_package")
            with mock.patch.dict(
                sys.modules,
                {
                    "usb": fake_usb,
                    "usb.core": fake_usb.core,
                    "usb.util": fake_usb.util,
                    "usb.backend": fake_usb.backend,
                    "usb.backend.libusb1": fake_usb.backend.libusb1,
                    "libusb_package": fake_libusb_pkg,
                },
            ):
                import importlib
                jl = importlib.import_module("jiritsu_lib")
                cam = importlib.import_module("cam")

                # 1. 2.03 下 GET_VERSION 返回 0x10000006 应判定 health=True，不再被 0xff01 拦死
                fake_j = mock.MagicMock()
                fake_j.jiritsu.return_value = (0x10000006, b"")
                fake_j.file_read.return_value = (128, b"")
                self.assertTrue(jl.health(fake_j))
                fake_j.file_read.assert_not_called()

                # 2. /tmp/jiritsu/ 路径读写在 cam.py 中全部走 0x40，不再走 0xff01
                fake_j.reset_mock()
                fake_j.read_file.return_value = (0, b"hello-203")
                fake_j.write_file.return_value = (0, b"")
                with mock.patch.object(cam, "C", return_value=fake_j):
                    self.assertEqual(cam.read("/tmp/jiritsu/out.txt"), (1, b"hello-203"))
                    self.assertEqual(cam.write("/tmp/jiritsu/run.sh", b"echo ok\n"), (1, b""))
                    fake_j.file_read.assert_not_called()
                    fake_j.file_write.assert_not_called()

                    # ensure_mount 在缺少 tmmc.jit (0x10000006) 但目录可写删时应直接返回 True
                    fake_j.read_file.return_value = (0x10000006, b"")
                    fake_j.write_file.return_value = (0, b"")
                    fake_j.delete_file.return_value = (0, b"")
                    self.assertTrue(cam.ensure_mount())

                    # sh() 若写 run.sh 失败应立即返回 -1，而不是等待超时
                    fake_j.write_file.return_value = (0x10000004, b"")
                    code, msg = cam.sh("echo ok", timeout=5.0)
                    self.assertEqual(code, -1)
                    self.assertIn("命令脚本写入失败", msg)

                # 3. 054C:0336 缺驱动时应明确提示 0336 而非写死 0D95
                with mock.patch.object(jl, "present", return_value=[jl.SVC_PID]), \
                     mock.patch.object(jl, "probe_usb_state", return_value="no_driver"):
                    self.assertIsNone(jl.connect_hardened(attempts=1, verbose=False))
                    self.assertIn("0336", jl.LAST_ERROR)

                # 4. 切服务模式后退回 0x0994 时应提示检查 054C:0336 驱动而非只提示菜单模式
                with mock.patch.object(
                    jl, "present", side_effect=[[jl.MSC_PID], []]
                ), mock.patch.object(
                    jl, "probe_usb_state", return_value="ok"
                ), mock.patch.object(
                    jl, "connect", return_value=None
                ), mock.patch.object(
                    jl, "reset_devices", return_value=[]
                ), mock.patch.object(
                    jl, "scan_sony", return_value=[0x0994]
                ):
                    self.assertIsNone(jl.connect_hardened(attempts=2, verbose=False))
                    self.assertIn("0336", jl.LAST_ERROR)
                    self.assertIn("0x0994", jl.LAST_ERROR)
        finally:
            if env_backup is None:
                os.environ.pop("PMCA_ROOT", None)
            else:
                os.environ["PMCA_ROOT"] = env_backup


if __name__ == "__main__":
    unittest.main()
