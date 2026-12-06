<p align="right"><a href="README.md">English</a> | <b>简体中文</b></p>

# zf-burst — 尼康 Zf 的 H+ 14–16 fps RAW 与 C15/C30 RAW + 预拍模块

一个用于 **尼康 Zf（固件 C 3.01）** 的 [Fenestra](https://github.com/WonderLantern/Fenestra) `.wlm` 模块
（模块文件 `zf-burst.wlm`，模块 id `zf-burst`）。

`zf-burst` v0.4 在尼康 Zf 上提供两项独立功能：

1. **H+（高速连拍扩展）：** 使 NEF (RAW) 与 NEF + JPEG/HEIF 达到 JPEG 的连拍速度——机械快门或电子前帘快门
   下为 **14 幅/秒**，并可选 **15 或 16 幅/秒**。
2. **C15 / C30 高速画面捕捉（HSFC，默认关闭）：** 在 C15 与 C30 下解锁 **NEF (RAW)** 与 **NEF + JPEG**
   （L 尺寸，画质档位与 `★` 跟随相机），同时支持 **0.1–1.0 秒（0.1 秒步进）预拍** 与关闭预拍全按连拍；支持
   **FX 与 DX**、全部四种 **双卡角色**（溢出、备份、主卡 RAW + 副卡 JPEG、JPEG + JPEG）、可选
   **TicoRAW 压缩档位（2.0–7.0 bpp 或跟随相机）**，以及 **15 / 20 / 25 / 30 幅/秒** 帧率与实时
   **C20 / C25** 文字和图标。

| 释放模式 | 尼康 Zf 原厂 | 装有 `zf-burst` |
|---|---|---|
| **H+**，机械快门 / 电子前帘快门 | 11 幅/秒，14 位 NEF | **14 幅/秒**（用 *H+ speed* 可选 **15 / 16 幅/秒**），12 位 NEF |
| **H+**，电子快门（静音模式） | 8.3 幅/秒，14 位 NEF | 12 位 NEF；速度未实测（JPEG：15 幅/秒） |
| **C15 / C30**（开启 *C15 + C30 mod*） | 15 / 30 幅/秒，仅 JPEG/HEIF，d3 `0.3 / 0.5 / 1.0 s` | **15 / 20 / 25 / 30 幅/秒**，**RAW / RAW+JPEG / JPEG**，**0.1–1.0 秒**预拍（或关闭），FX + DX，双卡角色 |
| 其他所有释放模式（S、CL、CH、自拍） | 与原厂相同，14 位 NEF | 不变，14 位 NEF |

*H+ speed* 也作用于 H+ 下的 JPEG / HEIF。

在 Zf 真机上实测（H+，机械快门，12 位 NEF，按文件的亚秒级拍摄时间计算）：

| *H+ speed* | 1/500 秒 | 1/2000 秒 |
|---|---|---|
| 14 fps（原厂） | 13.8–14.0 幅/秒 | 14.2 幅/秒 |
| 15 fps | 15.0–15.2 幅/秒 | — |
| 16 fps | 16.1 幅/秒 | 16.0 幅/秒 |

H+ 下相机最快约为 16.4 幅/秒（1/500 秒）或 16.8 幅/秒（1/2000 秒）：短于 62 ms 的间隔均停在这个上限，因此不提供。
快门速度较慢时所有速度都会降低，因为每一帧都要加上曝光时间（1/125 秒时所有 H+ 设置均约为 13 幅/秒）。

### 代价与限制

- **H+ 12 位与超频：** H+ 下拍摄的 NEF 为 12 位而非 14 位，暗部色阶略少（其他释放模式仍为 14 位 NEF）。15 和 16 幅/秒
  使机械快门运行速度快于尼康标称的 14 幅/秒（快门磨损更多）。
- **C15/C30 12 位读出封装于 14 位 TicoRAW NEF：** Zf 的高速传感器通道以 12 位（`6064×4040`）读出并送入 TicoRAW 编码器。
  输出 NEF 写入尼康 14 位 TicoRAW 容器（`BitsPerSample = 14`、黑电平 `1008`、`Compression = 34713`），以保证曝光和色彩与
  原厂 TicoRAW NEF 一致。
- **TicoRAW 压缩：** 高速通道在物理上不支持真无损压缩。*Follow camera* 模式下，相机设为 *无损压缩* 时自动映射为
  **高效率★（5.0 bpp）**；*高效率*（3.0 bpp，225 帧环形缓冲）与 *高效率★*（5.0 bpp，112 帧）直接跟随相机；模块另提供
  **2.0、4.0、6.0（112 帧）和 7.0 bpp（90 帧）** 固定码率选项。
- **C15/C30 下的 JPEG 尺寸、影像区域与 HLG：** 伴生 JPEG 尺寸固定为 **L**（Fine/Normal/Basic 精细度与 `★` 跟随相机）。
  支持 **FX**（`6048×4032`）和 **DX**（`3984×2656`），**16:9** 与 **1:1** 在 C15/C30 下仍不可选。静止图像色调模式为
  **HLG** 时拒绝 RAW 路径，回退为原厂 `.HIF`。

> [!WARNING]
> 固件模块在相机固件内部以完全权限运行。故障可能导致相机死机或崩溃、损坏存储卡，或需要取出电池。
> 使用风险由你自行承担；参见[免责声明](#免责声明)。

## 工作原理

- **H+（[docs/h-plus-raw.zh-CN.md](docs/h-plus-raw.zh-CN.md)）：** 监视释放模式，仅在选中 H+ 时把隐藏的 `RawAdBits`
  （`0x0600040A`）设为 12 位，其他所有模式（包括 C15/C30）均保持 14 位。*H+ speed* 将内存中的 12 位 CH 扩展帧间隔表
  （`0x0A02B71FD0`）改为 66 ms（15 fps）或 62 ms（16 fps）。
- **C15 / C30（[docs/hsfc-precapture.zh-CN.md](docs/hsfc-precapture.zh-CN.md)）：** 原厂 C15/C30 本就会先把每帧以
  TicoRAW 写入 DRAM Pool `0x3E` 再生成 JPEG。开启 *C15 + C30 mod* 后，`zf-burst` 将 EL1 载荷加载到两块 12 KiB
  DRAM 代码洞（`0x4126D000` 和 `0x41274000`，状态块位于 `core.memory`），在 JPEG 编码后保留 TicoRAW 槽位，封装
  兼容原厂的 NEF 头与 640×424 预览图，通过相机自身的 DCF API 写入单卡或双卡，并按需调整传感器帧率（`15 / 20 / 25 / 30 fps`）、
  预拍/后拍帧数以及 `C20` / `C25` 文字和图标。选择 **`Off (stock)`** 会立即解除激活，等待 9 点 HSFC 忙碌保护连续两次空闲
  （间隔 ≥ 200 ms），然后把全部 `.text` 指令、`.data` 指针、`.data` 字和 `d3` 设置完整还原为原厂。

细节和地址：[docs/h-plus-raw.zh-CN.md](docs/h-plus-raw.zh-CN.md) 与 [docs/hsfc-precapture.zh-CN.md](docs/hsfc-precapture.zh-CN.md)。

## 要求

- 固件为 **C 3.01** 的尼康 Zf。
- 来自 [WonderLantern/Fenestra](https://github.com/WonderLantern/Fenestra) 的 Fenestra，版本
  `v0.1.0-2-g67ca45f`（提交 [`67ca45f`](https://github.com/WonderLantern/Fenestra/commit/67ca45f4a6d49a095ddf7ddb1dccd5954a56c780)），目标 `zf-c301`。
- 一张 exFAT 格式、带有 Fenestra 使用的 `FENESTRA` 文件夹的存储卡。

模块在做任何改动前都会逐项校验固件预检字（8 个核心字、H+ 间隔表，以及 HSFC 所需的 Cave A/B 映射和全部 18 条 `.text`
挂钩字、17 个 `.data` 指针和 6 个 `.data` 字）；任何一项不符，对应子系统都保持未激活状态且不改动相机。

**模块共存：** Cave A（`0x4126D000`）和 Cave B（`0x41274000`）使用未使用的全零 DRAM 代码页，与
[zf-topscreen](https://github.com/QHXWL/zf-topscreen)（`0x4127E000`）完全不重叠。`zf-topscreen` v0.4.0 及以上版本会在
*Burst speed* 模式下显示 `zf-burst` 设定的 H+ 帧率（`14`、`15`、`16`）。

## 安装

1. 从 [Releases](../../releases) 页面下载 `zf-burst.wlm`（或按下文自行编译）。
2. 把它复制到存储卡上的 `FENESTRA/zf-burst.wlm`。
   在 macOS 上复制时不要带扩展属性，并删除 AppleDouble 文件——Fenestra 会把
   `._zf-burst.wlm` 当作模块，只要存在这种文件就拒绝加载模块：
   ```sh
   COPYFILE_DISABLE=1 cp -X zf-burst.wlm "/Volumes/<card>/FENESTRA/"
   find "/Volumes/<card>/FENESTRA" -name '._*' -delete
   ```
3. 照常在相机上启动 Fenestra。H+ 12 位 RAW 默认开启；C15/C30 改装默认处于 **Off (stock)**，需在菜单中手动开启。

如需停用模块，请先在菜单中把 *C15 + C30 mod* 切回 `Off (stock)`，再将文件改名为 `zf-burst.wlm.disabled` 或使用
Fenestra 模块管理器。

## 菜单

Fenestra 菜单中的 **Burst + Pre-capture** 页面（相机上的菜单文字为英文）：

- **H+ RAW 12-bit**：`On (12-bit, 14 fps)`（默认）或 `Off (14-bit, 11 fps)`。
- **H+ speed**：`14 fps (stock)`（默认）、`15 fps (66 ms)` 或 `16 fps (62 ms)`（仅作用于 12 位 H+）。
- **C15 + C30 mod**：`Off (stock)`（默认）或 `On (RAW, speed, precap)`——同时启用 RAW / RAW+JPEG（文件类型跟随
  相机的 *图像品质* 设置）、C20/C25 帧率与自定义预拍/后拍。选择 `Off (stock)` 会安全停用并还原全部固件挂钩与 `d3` 设置。
- **C15 speed**：`15 fps (stock)`（默认）、`20 fps (C20)` 或 `25 fps (C25)`。
- **C30 speed**：`30 fps (stock)`（默认）、`25 fps (C25)` 或 `20 fps (C20)`。
- **RAW compression**：`Follow camera`（默认；HE → 3.0 bpp，HE★ 与无损 → 5.0 bpp），或固定档位 `2.0 bpp`、
  `HE 3.0 bpp`、`4.0 bpp`、`HE* 5.0 bpp`、`6.0 bpp`、`7.0 bpp`。选择固定档位时，照片拍摄菜单 → *RAW 录制*
  仅在 C15/C30 下置灰。
- **Pre-capture**：`Stock (d3)`（默认）、`Off (0 s)`（关闭预拍，直接全按连拍 RAW）或 `On (0.1-1.0 s)`。非
  `Stock (d3)` 时自定义设定 `d3` 置灰，并同步实时取景/取景器预拍图标。
- **Pre-cap -0.1 s** / **Pre-cap +0.1 s**：以 0.1 秒步进调整预拍时长（`0.1 s`–`1.0 s`），并实时显示 C15 与 C30
  槽位对应的帧数（例如 `0.5 s (10f / 15f)`）。
- **Post-release**：`Camera d3`（默认）、`Max`、`1 s`、`2 s` 或 `3 s`（在 `d3` 置灰期间调节后拍时长，并按当前帧率缩放）。
- **Now**：实时状态行，显示当前模式、H+ 位深/帧间隔、C15/C30 运行状态与帧数（如 `C20 RAW 10f live`），或回退提示
  （`HLG: RAW off, HEIF only`、`16:9/1:1 off in C15/C30`、`C15/C30: JPG/HEIF is L`）。

所有选项保存在单个小文件 `FENESTRA/zfbs.sel` 中，向后兼容 v0.1–v0.3：

```text
zf-burst h=1 s=0 m=0 c=0 k=0 b=0 p=0 t=5 r=0 d=9 o=9
```

（`h` H+ 12 位，`s` H+ 速度，`m` C15+C30 改装，`c` C15 速度，`k` C30 速度，`b` RAW 压缩，`p` 预拍模式，`t` 十分之一秒
1..10，`r` 后拍，`d`/`o` 保存的原厂 `d3` 预拍/后拍值 `0..3` 或未设置 `9`）。旧版本的 `zfbsNNNN.sel` 会自动迁移并清理。

**在 H+ 下关机：** 位深是相机自身设置，相机关机时可能会保存它。建议关机或停用模块前切出 H+，确保脱离 Fenestra 启动时仍为 14 位。

## 编译与测试

使用上述版本的 Fenestra、AArch64 GCC 13 与 AArch64 GNU binutils 2.42+ 编译。

```sh
# 1. 校验原创 C20/C25 PNG 图标与 EL1 载荷头文件（已提交在仓库中；--eg 可用你自己的 EG 镜像校验挂钩点）
python3 tools/generate_icons.py --check
python3 tools/generate_payload.py --check --eg /path/to/zf-c301.eg.bin

# 2. 在 Fenestra 检出目录中编译 zf-burst.wlm
mkdir -p modules/zf-burst && cp -R /path/to/zf-burst/src modules/zf-burst/src
python3 host/build_sdk_module.py modules/zf-burst/src/module.c \
    --id zf-burst --target zf-c301 --optimize s --output-dir build/zf-burst
```

`--eg` 接收你从自己的固件中提取并解密的 Zf C 3.01 EG 载荷；本仓库不包含任何尼康固件。

主机单元测试（无需相机或模拟器）：

```sh
cc -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined \
    -I src -I /path/to/Fenestra/include -o test_logic tests/test_logic.c && ./test_logic
cc -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined \
    -I src/payload -o test_nef tests/test_nef.c && ./test_nef
python3 tests/test_icons.py
```

## 测试状态

| 检查项 | 结果 |
|---|---|
| 预检字、全部 18 条 `.text` 挂钩、17 个 `.data` 指针、6 个 `.data` 字以及清零的 Cave A/B 在原厂 C 3.01 EG 与 Fenestra `link81` 中逐字核对 | 通过 |
| `zf-c301` 的 `.wlm` 包校验（`relocations = 0`、`entry_abi = 1`） | 通过 |
| 主机单元测试 `tests/test_logic.c`（ASan/UBSan 下 107 项）：H+ 与 HSFC 逻辑、对齐与代码洞不重叠、15/20/25/30 fps 预拍/后拍帧数、双卡 `two_lists` / 角色 0–3 分发、`zfbs.sel` 往返、冷启动重载与旧版迁移、实时 NEF/错误计数显示与全语言安全 UI 校验、完整模拟 IPC 启动/启用/忙碌保持/200 ms 静默窗口还原/热重启不覆写活代码洞/异版固件拒绝 | 通过 |
| 主机单元测试 `tests/test_nef.c`（ASan/UBSan 下 2,648 项）：零拷贝独立 VGA 分段布局、FX/DX/16:9/1:1 裁剪、1.0–7.0 bpp TicoRAW 档位、C7D5 CRC、MakerNote 合并、PreviewIFD、截断与随机破坏模糊测试 | 通过 |
| 主机单元测试 `tests/test_icons.py`（4/4）：原创 72×36、64×32、68×36 8 位灰度 PNG 结构与可复现性 | 通过 |
| `zf-qemu` v0.4 + `zf-topscreen` 共存测试（`link81` Fenestra）：启动（原厂）→ 激活（`m=0`，Cave A/B 就位，`armed=0`，35 处挂钩 + 6 个 `.data` 字保持原厂，`zf-topscreen` 生效）→ `C15 + C30 mod = On` + `C15 speed = C20`（35 处挂钩生效，`armed=1`，`0x0A02AE777C = 30`，`0x7022` 图标）→ `Off (stock)`（全部 35 处挂钩 + 6 个 `.data` 字完整还原，`zf-topscreen` 完好，`ZFBS.SEL` 持久化，串口 0 异常） | 通过 |
| 尼康 Zf C 3.01 真机 —— H+ 12 位 RAW 14 / 15 / 16 幅/秒（机械快门） | 通过（v0.2–v0.3） |
| 尼康 Zf C 3.01 真机 —— C15 / C20 / C25 / C30 实时 `.NEF` + 精细★ `.JPG`、0.5 秒预拍、98 张连续 RAW 连拍、双卡角色 2（307/307 `.NEF` 解码通过、140/140 精细★ `.JPG` 及 VGA/FHD 预览完整）与 `ZFBS.SEL` 持久化 | 通过（v0.4.0） |

尚未在真机上实测：H+ 电子快门速度、电子前帘快门下的 15 / 16 幅/秒、HSFC 下的 DX/16:9/1:1 裁剪以及 HE★ / 6.0 / 7.0 bpp 码率档位（均已通过 `test_nef.c` 与 `zf-qemu` 验证）。

## 免责声明

这是一个非官方的独立项目，**与尼康株式会社（Nikon Corporation）以及 Fenestra / WonderLantern
的作者均无关联，也未获得其授权或认可**。"Nikon" 和 "Zf" 是其各自所有者的商标，此处仅用于说明兼容性。

本仓库不包含尼康固件、解密或修改过的固件镜像，也不包含尼康代码；只包含原创源代码、
校验挂钩位置所需的最小指令字和地址、用于 NEF 解码器兼容的最小 `0xC7D5` 元数据结构模板，以及文档。相机和固件需由你自行提供。

本软件**按"原样"提供，不附带任何形式的担保**。改变相机固件的行为可能使保修失效、损坏数据
或导致相机故障。任何使用后果由你自行负责。请不要在无法承受故障风险的相机上使用。

## 许可证

[CC BY-NC-SA 4.0](LICENSE)，与 Fenestra 相同，并附带 Fenestra 同样适用的
[商业摄影许可](EXCEPTIONS.md)：你可以用自己的相机将本模块用于有偿的拍照和视频工作，
但不得出售本模块，也不得收费为他人安装。参见 [NOTICE.md](NOTICE.md)。

中英文版本如有出入，以英文版本为准；许可证和法律条款以 `LICENSE`、`EXCEPTIONS.md` 和
`NOTICE.md` 的英文原文为准。
