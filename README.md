<div align="center">

# ZVE10-Plugin

**让第一代 Sony ZV-E10（`ILCE-ZV-E10`）解锁更多实用功能的轻量化相机插件**

无需破坏原厂系统 · 极简半透明悬浮菜单 · 随时一键还原

<p>
  <img src="https://img.shields.io/badge/适用机型-Sony%20ZV--E10%20(一代)-black?style=flat-square" height="20" alt="适用机型">
  <a href="LICENSE"><img src="https://img.shields.io/badge/开源协议-GPLv3-blue?style=flat-square" height="20" alt="GPL-3.0 License"></a>
  <a href="https://nolan2628.github.io/ZVE10-Looks/"><img src="https://img.shields.io/badge/ZVE10--Looks-在线滤镜市场-e06d53?style=flat-square" height="20" alt="在线滤镜市场"></a>
  <a href="https://github.com/nolan2628/ZVE10-Plugin/stargazers"><img src="https://img.shields.io/github/stars/nolan2628/ZVE10-Plugin?style=flat-square" height="20" alt="GitHub Stars"></a>
  <a href="https://github.com/nolan2628/ZVE10-Plugin/issues"><img src="https://img.shields.io/github/issues/nolan2628/ZVE10-Plugin?style=flat-square" height="20" alt="GitHub Issues"></a>
  <a href="https://discord.gg/wdF3y3xCYR"><img src="https://img.shields.io/badge/Discord-交流群-5865F2?style=flat-square&logo=discord&logoColor=white" height="20" alt="Discord"></a>
  <a href="#赞助支持"><img src="https://img.shields.io/badge/赞助-Token%20支持-ff69b4?style=flat-square&logo=githubsponsors&logoColor=white" height="20" alt="赞助支持"></a>
</p>

[English](README.en.md) · **简体中文** · [Tiếng Việt](README.vi.md)

[功能亮点](#-功能亮点) · [AI Agent 安装](#-如果你是-ai-agent请看这里) · [使用指南](#-使用指南) · [在线滤镜市场](https://nolan2628.github.io/ZVE10-Looks/) · [功能进度](#-功能进度) · [安全保障](#-安全保障) · [开发者说明](#️-安装与开发者说明) · [社区交流](#-社区交流) · [赞助支持](#赞助支持) · [致谢](#-致谢开源项目)

</div>

---

## ✨ 功能亮点

> [!NOTE]
> 当前插件处于积极开发阶段，已上线的核心功能均已在实机上验证稳定；菜单中其余入口为后续规划预留。

- 🎨 **电影胶片滤镜 & 二维调色盘**：免卡内置 78 款预设（默认 56 / 富士 12 / 阿莱 10），支持 9 项微调与 SD 卡热导入；可前往 [ZVE10-Looks 在线滤镜市场](https://nolan2628.github.io/ZVE10-Looks/) 在线试色、自定义打包 `.zplook` 或分享自制滤镜；长按 `Fn` 呼出二维调色盘与白平衡偏移，实时直出成片。
- 🎞️ **4.9K 超采、全幅合并采样 & 3:2 Open Gate**：解锁 4.9K 超采（1080p 8bit/10bit 422、4K 8bit 420）、**全幅合并采样 1080p**（12-bit `3×3` 硬件合并，低果冻且保留 `1.00×` 全幅 APS-C 视角，支持 24p/25p/30p 的 `8bit 420` 与 `8/10bit 422`；机内回放仅支持 8bit 420，422 需导出电脑观看）及 5.1K/4.1K 3:2 片门与全幅 2K，纯内存运行，不写闪存。
- 👆 **原厂菜单 / Fn / 回放全触控**：补全一代 ZV-E10 原生触控操作，支持菜单翻页、弹窗点选及回放滑动切图、双击缩放与拖拽平移。
- 🖥️ **仅作用于屏幕的实时校色**：只改善机背 LCD 观感（色温/色调/曲线/预设与原色对比），完全不影响照片 JPG/RAW 与视频原片。
- 🔊 **自定义快门音 & 变焦拨杆快捷键**：支持连拍每帧发声、SD 卡 `.WAV` 导入，以及 W/T 变焦拨杆 11 项自定义快捷功能。
- 📐 **构图参考线 & 5GHz Wi-Fi**：提供 12 档画幅遮罩与三分线，支持一键切换合规中国区 5GHz Wi-Fi。
- 🛡️ **极简叠加 UI & 随时秒回原厂**：兼容按键/触控与 180° 翻转屏；拔卡或放入 `ZVP_OFF` 文件即可停用，菜单内可一键安全复位。

---

## 🤖 如果你是 AI Agent，请看这里

> [!IMPORTANT]
> **AI Agent 安装与运维入口**：本仓库已内置完整的安装规范与安全红线。
> - 全局路由入口：[AGENTS.md](AGENTS.md)
> - 安装与排错 Skill：[`.agents/skills/zve10-plugin-install/SKILL.md`](.agents/skills/zve10-plugin-install/SKILL.md)
>
> **执行前必读**：如果你正在帮用户编译、校验或安装本插件到真机，请**先完整阅读** `SKILL.md` 中的检查清单与安全约束（包括：严禁并发执行 USB / `camtool` 命令、编译后必跑 `verify_elf_abi.py` 校验、先执行 `--check` 再 `--stage-tmp` 与 `--enable-preload`）。
>
> **普通用户小贴士**：不会手动命令行也没关系，直接让你的 AI 编程助手（如 Antigravity / Claude Code / Cursor 等）读取本项目的 `.agents/skills/zve10-plugin-install/SKILL.md` 并连接相机 USB，即可由 Agent **按你的语言偏好自动选择中文/英文版** 并一步步帮你完成检测与安装。

---

## 📖 使用指南

### 1. 如何打开与操作菜单
- **呼出 / 关闭菜单**：按下机身顶部 **C1 键** 即可显示或隐藏插件界面。
- **防止日常误触**：在 **「设置与安全」** 中可将 C1 键模式切换为 **「长按 ≥500ms」**。开启后，短按 C1 仍保留你原来的相机功能，长按才呼出插件菜单。
- **操作方式**：
  - **触控操作**：直接点击按钮或上下滑动左侧菜单栏，支持翻折自拍时屏幕 180° 自动转向。
  - **按键操作**：使用机身方向键、波轮及 `OK` 键均可流畅切换并设置所有功能。

### 2. 如何导入自己的快门音效
1. 准备一段 `.wav`（或 `.WAV`）格式的音频文件（可在仓库的 [assets/sounds/](assets/sounds/) 目录直接获取现成的机械快门和提示音示例）。
2. 将音频文件放入 SD 卡的以下任意目录中（推荐第一个）：
   ```text
   /PRIVATE/M4ROOT/GENERAL/SOUNDS/
   /PRIVATE/SONY/PRO/SOUNDS/
   /SOUNDS/
   ```
3. 插卡开机后，进入插件的 **「快门音效」** 页面即可选中、试听并启用；开启 **「拍摄界面小悬浮窗」** 后，在拍照界面左上角就能一键切换不同音效。

> [!TIP]
> **音频格式小贴士**：请使用常见的**未压缩 PCM 编码 WAV 文件**（支持 `8/16/24/32-bit`、单/双声道、`8000–192000 Hz` 采样率），单个文件请控制在 **1 MB 以内、时长不超过 5 秒**（推荐 `0.1 ~ 1.5 秒`，连拍体验更佳）。

### 3. 如何获取与导入自定义滤镜包
> [!TIP]
> **🌐 [在线滤镜市场 / 获取更多 `.zplook` 滤镜](https://nolan2628.github.io/ZVE10-Looks/)**：打开网页即可通过实机四通道色彩仿真对比 4 组参考场景或上传自己的照片本地试色，自由勾选高达 64 款滤镜一键导出 `.zplook` 集合包，也欢迎通过 Issue / PR 向社区分享你的原创配方！

1. 从 [在线滤镜市场](https://nolan2628.github.io/ZVE10-Looks/) 导出、或使用 [tools/train_zve10_look.py](tools/train_zve10_look.py) 训练并由 [tools/pack_zplook.py](tools/pack_zplook.py) 打包生成 `ZPLOOK01` 格式 `.zplook` 滤镜包，放入 SD 卡以下任一目录（推荐第一个）：
   ```text
   /ZVP/
   /PRIVATE/SONY/PRO/LUT/
   ```
2. 进入插件 **「滤镜」** 页面，点击顶栏最右端 **SD 导入图标** 即可扫描、校验并热导入自定义 `.zplook` 包，也可随时在列表末尾的 **「内置默认」(56款)**、**「内置富士12」(12款)** 与 **「内置阿莱10」(10款)** 之间免卡一键切换。

### 4. 采样录制（4.9K 超采 & 全幅合并采样）
在插件主菜单进入 **「采样」** 页面，可针对不同拍摄场景在纯 RAM 中切换传感器读出与编码管线：
- **4.9K 超采（4.9K → 1080p / 4K）**：需将相机视频档位设为 **XAVC S 4K 30p (29.97p)**。前端保持 4.9K 无合并超采读出，可切为 **1080p `8bit/10bit 4:2:2` (`100M/150M/200M`)** 或 **4K `8bit 4:2:0` (`150M`)**。
- **全幅合并采样 1080p（Mode 10 硬件 3×3 Binning）**：需将相机视频档位设为 **XAVC S HD 24p / 25p / 30p**。开启传感器 12-bit `3×3` 真硬件像素合并（`1996×1332`）并居中裁出 `1996×1122` **`1.00×` 全幅 APS-C 16:9 视角**，相比超采模式可**显著减轻果冻效应**，在高速摇镜、手持跟拍或弱光下更稳健：
  - 支持在二级参数弹窗中选择帧率（`24p` / `25·30p`）、色深（`8bit` / `10bit`）、色彩采样（`4:2:0` / `4:2:2`）与码率：
    - **`8bit 4:2:0`（`100M / 150M / 200M`）**：标准封装，**支持机内直接回放**。
    - **`8bit / 10bit 4:2:2`（`50M / 100M / 150M / 200M`）**：保留更高色度精度，适合后期调色，**机内暂不支持直接回放，需导出电脑观看**。

### 5. 原厂菜单 & Fn 菜单全界面触控
- 插件菜单隐藏时，直接触摸操作机身原生 **MENU 主菜单**（点选标签与页码点、左右滑翻页、点选行与二级弹窗、上下滑/点外部取消）与 **Fn 快捷网格**（点选切换、二次点击进入、点画面上方退出）。
- 如需恢复原生无触控菜单体验，可在 **「设置」** 页随时关闭 **「原厂菜单/Fn触控」**。

### 6. 附带镜头测试图与色彩标定图（`tools/`）
仓库在 [`tools/`](tools/) 目录中直接附带了四张开箱即用的测试与标定图像，无需自行运行脚本即可使用：
- **镜头畸变、锐度与微反差检测图**（由 [`tools/gen_lens_test_chart.py`](tools/gen_lens_test_chart.py) 生成，含 ISO 12233 风格斜边靶、西门子星标、畸变网格与灰阶条）：
  - [`tools/lens_chart_3840x2160_16x9.png`](tools/lens_chart_3840x2160_16x9.png)：16:9 4K 显示器无损满屏版，适合电脑屏幕全屏显示并实拍对比镜片解析力、畸变及超采模式画质。
  - [`tools/lens_chart_4500x3000_3x2.png`](tools/lens_chart_4500x3000_3x2.png)：3:2 全画幅拍照版，适合打印或与 3:2 Open Gate 构图对比测试。
- **96 色块色彩标定靶图**（由 [`tools/color_calibration_target.py`](tools/color_calibration_target.py) 生成，含四角双环定位标、24 ColorChecker、24 色相环、24 灰阶与 24 3D 样点）：
  - [`tools/calibration_target_1920x1080.png`](tools/calibration_target_1920x1080.png)：1920×1080 原始标定靶图，用于外部显示实拍采样与自定义滤镜训练对照。
  - [`tools/DSC09999.JPG`](tools/DSC09999.JPG)：由 [`tools/export_zve10_dcf_jpg.py`](tools/export_zve10_dcf_jpg.py) 导出的 Sony ZV-E10 相册可回放标准 JPEG（`6000×3376` Baseline YUV 4:2:2，含完整 EXIF 与缩略图）；复制到 SD 卡 `/DCIM/100MSDCF/` 即可直接在相机回放中查看，配合「校色」页实时对比屏幕表现。

---

## 📋 功能进度

插件左侧当前包含 **10 个一级菜单入口**，并在路线图中规划新增 **超级连拍** 等功能：

| 序号 | 菜单名称 | 状态 | 说明 |
| :---: | :--- | :---: | :--- |
| 1 | **滤镜** | ✅ 已可用 | 纯内存色彩管道：`56` 款默认 + `12` 款富士 + `10` 款阿莱三内置包 + 9 项实时微调 + 调色盘/WB 偏移 + SD `.zplook` 热导入（[在线滤镜市场](https://nolan2628.github.io/ZVE10-Looks/)） |
| 2 | **快门音** | ✅ 已可用 | 内置 2 款预设 + SD 卡 WAV + 连拍每帧发声 + 拍摄悬浮窗快速试听切换 |
| 3 | **比例** | ✅ 已可用 | 12 档构图纵横比遮罩、透明压暗调节与三分辅助线 |
| 4 | **采样** | ✅ 已可用 | **4.9K 超采**（1080p `8/10bit 422 100/150/200M`、4K `8bit 420 150M`）与**全幅合并采样 1080p**（Mode 10 3×3 硬件合并低果冻 1.00× 全幅 `24p/30p`：`8bit 420 100-200M`、`8/10bit 422 50-200M`），纯 RAM 注入（**8bit 420 可机内回放，422 需导出电脑观看**） |
| 5 | **片门** | ✅ 已可用 | Open Gate 3:2 片门：`5.1K / 4.1K 真 3:2` 与零裁切 `1.00×` 全幅 2K `24p` / `25/30p` 三档，纯 RAM 注入 |
| 6 | **校色** | ✅ 已可用 | 11-bit 硬件显示管线实时校色（分亮度独立校色 + 原生亮度控制 + 8 项参数 + 5 预设 + 一键对比原色 + `.data` 源模板固化零闪回），仅影响机背屏显 |
| 7 | **拨杆** | ✅ 已可用 | 机身变焦拨杆 W/T 端 11 项自定义功能重映射（回放界面保留原厂放大/缩略图） |
| 8 | **cRAW** | 🧪 实验阶段 | 2K cRAW 纯内存录制测试入口与遥测状态监测 |
| 9 | **外录** | 🚧 规划中 | 菜单已预留位置，功能正在开发中 |
| 10 | **设置** | ✅ 已可用 | 5GHz Wi-Fi 一键开关（中国区标准）、C1 按键唤醒切换、翻转屏触控适配、原厂菜单/Fn 全界面触控开关、一键安全复位 |
| — | **超级连拍** | 🚧 规划中 | 超级连拍模式，功能规划开发中（路线图新增项） |

---

## 🛡️ 安全保障

本插件在设计时将**相机安全与可逆性**放在首位，提供三种零门槛回退原厂的方式：

1. **拔卡即停**：开机时若未检测到 SD 卡，插件会自动保持休眠，相机以 100% 原厂状态启动。
2. **SD 卡开关（`ZVP_OFF`）**：在 SD 卡根目录新建一个名为 `ZVP_OFF`（无后缀名）的空文件，开机后插件会自动禁用，适合临时借给他人或不想加载插件时使用。
3. **界面一键安全复位**：在 **「设置与安全」** 页面，3 秒内连续点击两次 **「安全复位」**，即可将滤镜与调色盘、屏幕校色、5GHz Wi-Fi、快门音效和按键设置全部还原为原厂默认状态。

> [!CAUTION]
> **免责声明**：本插件属于非官方扩展工具，仅适用于第一代 **Sony ZV-E10 (`ILCE-ZV-E10`)**，不支持 ZV-E10 II 等其他型号。使用前请妥善备份个人设置，使用过程中产生的一切风险由使用者自行承担。

---

## 🛠️ 安装与开发者说明

> 现阶段通过电脑 USB 连接相机部署到 `/log/libzve10plugin.so`，由原生 `dmode=3p`（`preload`）引导加载。由于零售机 `2.02 / 2.03` 默认的 `warm.mode=2` 暖启动会跳过 `bootin.elf` 引导加载器导致重启后不生效，需要开机自动持久生效并保持 ~1 秒快启时，可使用工具链提供的 `--enable-coldboot`（先备份再安全切换为 `warm.mode=0`），随时也可一键还原。

> [!WARNING]
> **Windows 连机驱动与屏幕提示必读**：
> 1. **首次连接请安装双 PID `libusbK` 驱动**：下载 [`zadig-2.9.exe`](https://github.com/pbatard/libwdi/releases/download/v1.5.1/zadig-2.9.exe)，相机开机且 USB 模式设为 **大容量存储 (Mass Storage)**（若为 MTP / PC遥控 `0x0994` 请先改回大容量存储）后接上电脑；在 Zadig 勾选 `Options -> List All Devices`，为相机日常存储设备 **`054C:0D95`** 与切入 Sony 服务模式后的 **`054C:0336`** 安装 **`libusbK`** 驱动。
> 2. **切勿拔掉数据线**：连接 USB 或通信期间，若相机屏幕弹出 **「请检查所连接的设备」**，这属于**完全正常的联机现象，绝对不能拔掉数据线**，保持连接继续操作即可。
> 3. **兼容固件 `2.01 / 2.02 / 2.03`**：部署脚本已统一通过 Jiritsu (`/tmp/jiritsu/`) 通道收发文件，自动绕开 `2.03` 固件禁用的旧 `0xff01` 通道与机端缺失的 `od` 工具。

<details>
<summary><b>点此展开：编译环境、测试命令、相机载入与项目目录（面向开发者与进阶用户）</b></summary>

### 1. 环境准备
- **仅直接推送使用**：安装 [`uv`](https://docs.astral.sh/uv/)，并使用 `git clone --recursive`（或运行 `git submodule update --init third_party/camtool third_party/pmca`）获取内置调试工具与认证层，即可直接推送双语预编译产物：
  - **简体中文版（默认）**：[`prebuilt/libzve10plugin.so`](prebuilt/libzve10plugin.so)
  - **英文轻量版**：[`prebuilt/libzve10plugin-en.so`](prebuilt/libzve10plugin-en.so)（裁剪中文字库，体积更小）
- **自行修改编译**（可选）：
  - 主机测试：Linux / WSL2（`cmake`、`gcc`）
  - 交叉编译：`arm-linux-gnueabi-gcc` / `arm-linux-gnueabi-g++`
  - 拉取全部子模块源码（LVGL `v9.2.2` + Camtool + PMCA）：`git clone --recursive ...` 或运行 `git submodule update --init --recursive`

### 2. 主机单元测试与交叉编译（可选）
```bash
# 1. 拉取 LVGL 子模块（仅重新编译需要）
git submodule update --init --recursive

# 2. 运行主机端单元测试
cmake -S . -B build-host -DZVP_BUILD_HOST_TESTS=ON
cmake --build build-host -j
ctest --test-dir build-host --output-on-failure

# 3. 交叉编译适用于 ZV-E10 的 ARMv7 软浮点库（中文默认 / 英文版加 -DZVP_LANG_EN=ON）
cmake -S . -B build-arm -DCMAKE_TOOLCHAIN_FILE=cmake/zve10_arm_soft.cmake
cmake --build build-arm -j

cmake -S . -B build-arm-en -DCMAKE_TOOLCHAIN_FILE=cmake/zve10_arm_soft.cmake -DZVP_LANG_EN=ON
cmake --build build-arm-en -j
```
```powershell
# 校验 ELF 与 glibc 2.11.2 兼容性（可校验 build-arm* 或 prebuilt 中英文产物）
uv run --with pyelftools python tools/verify_elf_abi.py prebuilt/libzve10plugin.so
uv run --with pyelftools python tools/verify_elf_abi.py prebuilt/libzve10plugin-en.so

# 若修改了 UI 文案，重新生成中英文子集字库
uv run --with pillow python tools/gen_zh_font.py
```

越南语界面需从源码构建（`-DZVP_LANG_VI=ON`，构建目录 `build-arm-vi`）。
`--lang vi` 选择该本地构建。参见[英文构建说明](README.en.md#2-build--verify-optional)。

### 3. 通过电脑连接相机载入体验
部署脚本支持 `--lang zh`（中文默认）与 `--lang en`（英文轻量版），会自动优先选用对应的本地 `build-arm*` 编译产物，若未编译则回退使用 `prebuilt/libzve10plugin.so` 或 `prebuilt/libzve10plugin-en.so`，并自动调用内置子模块 `third_party/camtool/cam.py`（也可通过 `--cam-py` / `ZVP_CAM_PY` 指定其他路径）。

1. **配置 Windows USB 驱动（首次需要）**：下载并运行 [`zadig-2.9.exe`](https://github.com/pbatard/libwdi/releases/download/v1.5.1/zadig-2.9.exe)，相机开机且 USB 连接模式设为 **大容量存储** 后接上电脑；在 Zadig 勾选 `Options -> List All Devices`，为 **`054C:0D95`** 与服务模式 **`054C:0336`** 安装 **`libusbK`** 驱动。
2. **连接注意**：相机屏幕出现 **「请检查所连接的设备」** 时**属于正常现象，绝对不能拔掉数据线**！保持联机依次执行下列命令：

```powershell
# 1. 检查相机连接状态、warm.mode 与固件校验字节（只读，兼容 2.02/2.03）
uv run python tools/probe_zve10_runtime.py --check

# 2. 查看当前 preload、warm.mode 与开机看门狗状态（只读）
uv run python tools/probe_zve10_runtime.py --preload-status

# 3. 自动清理机端旧文件与日志，并上传插件到 /log/libzve10plugin.so（自动走 Jiritsu 通道并校验 ABI；英文版加 --lang en）
uv run python tools/probe_zve10_runtime.py --lang zh --stage-tmp

# 4. 启用原生 preload 引导（重启相机后生效）
uv run python tools/probe_zve10_runtime.py --enable-preload

# 5. （可选，2.02/2.03 零售机开启约 1 秒冷启持久化）备份 /setting/kemco.txt 并安全切为 warm.mode=0
uv run python tools/probe_zve10_runtime.py --enable-coldboot

# 6. 重启相机并等待重新连线
uv run python tools/probe_zve10_runtime.py --reboot

# 7. 查看运行日志（若之前触发看门狗熔断可用 --reset-boot-guard 清理计数）
uv run python tools/probe_zve10_runtime.py --logs

# 8. 仅停用注入（保留 LUT/校色等私有配置），或彻底卸载并清除私有配置/看门狗/日志：
uv run python tools/probe_zve10_runtime.py --disable-preload
# 彻底卸载（若曾开启 5GHz Wi-Fi 或拨杆重映射，建议先在机内点「安全复位」或在 SD 卡放 ZVP_UNINSTALL 空文件重启一次以回滚原厂 Backup 键值）：
uv run python tools/probe_zve10_runtime.py --uninstall
uv run python tools/probe_zve10_runtime.py --restore-warmboot
uv run python tools/probe_zve10_runtime.py --reboot
# 若卸载前 .so 仍在运行映射，重启后再跑一次 --clean 即可删除 /log/libzve10plugin.so 本体：
uv run python tools/probe_zve10_runtime.py --clean
```

> **提示**：切勿同时并发运行多个 `camtool` / USB 命令，推送、重启与拉取日志请依次执行。

### 4. 目录结构
```text
ZVE10-Plugin/
├── .agents/skills/          # AI Agent 自动化安装与运维 Skill
├── assets/
│   ├── lut/                 # 内置 .zplook 滤镜集合包 (ZPLOOK01)
│   └── sounds/              # 示例 WAV 快门音效与说明
├── cmake/                   # 交叉编译工具链与符号脚本
├── docs/
│   ├── assets/              # 静态图片资源
│   ├── zve10_calibrated_response.json  # 实机标定色彩响应模型
│   └── zve10_color_pipeline_map.md     # av-cam.bin 色彩管道逆向映射表
├── include/                 # 核心头文件
├── liro/                    # 2K cRAW 与色彩管线纯内存钩子工程与链接脚本
├── prebuilt/                # 预编译好的相机端共享库 (libzve10plugin.so / libzve10plugin-en.so)
├── src/                     # 插件源码与生成字体
├── tests/                   # 单元测试
├── third_party/
│   ├── camtool/             # Sony-ZVE-10-Camtool USB 调试工具 (Git Submodule)
│   ├── lvgl/                # LVGL v9.2.2 界面库 (Git Submodule)
│   └── pmca/                # Sony-PMCA-RE USB 认证层依赖 (Git Submodule)
├── tools/                   # 滤镜训练/打包、字库生成、ABI 校验、部署与标定图工具
│   ├── calibration_target_1920x1080.png  # 96 色块色彩标定靶图 (1920x1080)
│   ├── DSC09999.JPG                      # 相机相册可回放标准 EXIF 标定图 (6000x3376)
│   ├── lens_chart_3840x2160_16x9.png     # 16:9 4K 镜头锐度/畸变检测图
│   └── lens_chart_4500x3000_3x2.png      # 3:2 全画幅镜头锐度/畸变检测图
├── AGENTS.md                # AI Agent 入口与安全守则
├── CMakeLists.txt
├── LICENSE
├── THIRD_PARTY_LICENSES.md  # 第三方开源组件版权与许可声明
├── lv_conf.h
├── README.md
└── README.en.md
```

</details>

---

## 🤝 社区交流

欢迎加入 Discord 社区交流使用体验、反馈问题或讨论新功能想法：

<p>
  <a href="https://discord.gg/wdF3y3xCYR"><img src="https://img.shields.io/badge/Discord-加入交流群-5865F2?style=for-the-badge&logo=discord&logoColor=white" height="28" alt="Discord"></a>
</p>

---

## 赞助支持

如果本项目对你开展索尼相机固件逆向或插件开发研究有所帮助，欢迎通过微信或支付宝扫码赞助支持——**希望多多赞助 token 费用**，用于持续推进 AI 辅助逆向分析、工程开发与设备测试开销：

| 微信支付 (WeChat Pay) | 支付宝 (Alipay) |
| :---: | :---: |
| <img src="docs/assets/sponsor-wechat.jpg" width="220" alt="微信赞助"> | <img src="docs/assets/sponsor-alipay.jpg" width="220" alt="支付宝赞助"> |

---

## 🙏 致谢开源项目

本项目的实现离不开以下优秀开源项目的技术启发与参考：

| 项目 | 开源协议 | 贡献与参考内容 |
| :--- | :---: | :--- |
| [Erlla/sony-a7m4-custom-firmware](https://github.com/erlla/sony-a7m4-custom-firmware) | `GPL-3.0` | 索尼快门音频编码、示例 WAV 音效及电影色彩管线与滤镜实现研究参考 |
| [nolan2628/ZVE10-Astra-Public](https://github.com/nolan2628/ZVE10-Astra-Public) | `MIT` | ZV-E10 屏幕叠加层绘制与按键触控框架基础 |
| [dino2048/ZV-E10-5GHz-WiFi-Unlock](https://github.com/dino2048/ZV-E10-5GHz-WiFi-Unlock) | `MIT` | 一代 ZV-E10 原生 5GHz Wi-Fi 频段与信道解锁参考 |
| [ivica00/bionz-x-research](https://github.com/ivica00/bionz-x-research) | `MIT` | ZV-E10 原厂主菜单与 Fn 菜单全界面触控 (`MTF2`)、超采 / 10-bit 4:2:2 与高码率 (`HdComp0` / `Cine422` / `BitrateBoost` → `zvp_hires.h/.c`) 及 3:2 片门 (`OpenGate32` → `zvp_opengate.h/.c`) 逆向研究与补丁参考 |
| [nolan2628/Sony-ZVE-10-Camtool](https://github.com/nolan2628/Sony-ZVE-10-Camtool) | `See repo` | ZV-E10 USB 调试、文件推送与重启通道（内置为 `third_party/camtool` 子模块） |
| [ma1co/Sony-PMCA-RE](https://github.com/ma1co/Sony-PMCA-RE) | `MIT` | Sony USB MSC/Senser 握手与服务认证底层库（内置为 `third_party/pmca` 子模块） |
| [lvgl/lvgl](https://github.com/lvgl/lvgl) | `MIT` | 驱动相机屏幕悬浮菜单的轻量级图形界面库 |

---

<div align="center">
本项目原创代码与文档基于 <a href="LICENSE">GNU GPLv3</a> 开源 · 引用的第三方组件遵循 <a href="THIRD_PARTY_LICENSES.md">THIRD_PARTY_LICENSES.md</a> 与各自开源协议
</div>
