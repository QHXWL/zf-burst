<p align="right"><a href="README.md">English</a> | <b>简体中文</b></p>

# zf-burst — 让尼康 Zf 在高速连拍（扩展）下以 14、15 或 16 幅/秒拍摄 RAW

一个用于 **尼康 Zf（固件 C 3.01）** 的 [Fenestra](https://github.com/WonderLantern/Fenestra) `.wlm` 模块
（模块文件 `zf-burst.wlm`，模块 id `zf-burst`）。

在高速连拍（扩展）模式（下文写作 **H+**）下，Zf 拍摄 JPEG 和 HEIF 为 14 幅/秒，而拍摄 NEF (RAW) 和 NEF + JPEG/HEIF
只有 11 幅/秒。装上本模块后，H+ 拍摄 NEF 可达到 JPEG 的速度：使用机械快门或电子前帘快门时为 **14 幅/秒**，
还可选择 **15 或 16 幅/秒**。

| 释放模式 | NEF (RAW)、NEF + JPEG/HEIF，原厂 | 装有 zf-burst |
|---|---|---|
| H+，机械快门或电子前帘快门 | 11 幅/秒，14 位 NEF | **14 幅/秒**（用 *H+ speed* 可选 **15 / 16 幅/秒**），12 位 NEF |
| H+，电子快门（静音模式） | 8.3 幅/秒，14 位 NEF | 12 位 NEF；速度未实测（JPEG：15 幅/秒） |
| 其他所有释放模式（S、CL、CH、C15、C30、自拍） | 与原厂相同，14 位 NEF | 不变，14 位 NEF |

*H+ speed* 也作用于 H+ 下的 JPEG / HEIF。

在 Zf 真机上实测（机械快门，12 位 NEF，按文件的亚秒级拍摄时间计算）：

| *H+ speed* | 1/500 秒 | 1/2000 秒 |
|---|---|---|
| 14 fps（原厂） | 13.8–14.0 幅/秒 | 14.2 幅/秒 |
| 15 fps | 15.0–15.2 幅/秒 | — |
| 16 fps | 16.1 幅/秒 | 16.0 幅/秒 |

相机最快约为 16.4 幅/秒（1/500 秒）或 16.8 幅/秒（1/2000 秒）：短于 62 ms 的间隔都试过，全部停在这个上限，所以不提供。
快门速度较慢时所有速度都会降低，因为每一帧都要加上曝光时间（1/125 秒时所有设置都约为 13 幅/秒）。

**代价：** 在 H+ 下拍摄的 NEF 为 12 位而不是 14 位，暗部的色阶略少（其他释放模式下 NEF 仍为 14 位）。15 和 16 幅/秒让机械快门
运行得比尼康标称的 14 幅/秒更快：快门磨损更多，而且这两个速度下的画面完整性只检查过几组连拍。

> [!WARNING]
> 固件模块在相机固件内部以完全权限运行。故障可能导致相机死机或崩溃、损坏存储卡，或需要取出电池。
> 使用风险由你自行承担；参见[免责声明](#免责声明)。

## 工作原理

RAW 的 H+ 较慢，是因为 Zf 以 14 位记录 NEF，而以 14 位读出传感器需要更长时间。固件里有一个 12/14 位 RAW 设置
（`RawAdBits`），但 Zf 的菜单不显示它，所以它始终为 14 位。设为 12 位后，H+ 下的 NEF 可达到 JPEG 的速度。

模块监视释放模式。选择 H+ 时，它把这个设置改为 12 位；在其他所有释放模式下，以及 Fenestra 停止模块时，
它把设置改回 14 位。除此之外它什么都不改：没有挂钩，不修改代码，自己也不写内存。它通过固件自身的设置函数读写
这个设置，与 Fenestra 的 photo-tools 模块使用的函数相同。

*H+ speed*（默认关闭）：固件按一张很小的帧间隔表控制 H+ 的节奏，12 位为 71 ms（14 幅/秒）。模块运行期间把这一项改为
66 ms（15 幅/秒）或 62 ms（16 幅/秒），Fenestra 停止模块时再写回原厂值。这张表在内存中，所以不装模块时相机以原厂状态启动。

细节和地址：[docs/h-plus-raw.zh-CN.md](docs/h-plus-raw.zh-CN.md)。

## 要求

- 固件为 **C 3.01** 的尼康 Zf。
- 来自 [WonderLantern/Fenestra](https://github.com/WonderLantern/Fenestra) 的 Fenestra，版本
  `v0.1.0-2-g67ca45f`（提交 [`67ca45f`](https://github.com/WonderLantern/Fenestra/commit/67ca45f4a6d49a095ddf7ddb1dccd5954a56c780)），目标 `zf-c301`。
- 一张 exFAT 格式、带有 Fenestra 使用的 `FENESTRA` 文件夹的存储卡。

模块在做任何改动之前会先检查固件：它读取所依赖的三处代码（设置的读取 / 写入函数，以及保存释放模式的代码），
只有在每处都是预期的 C 3.01 指令时才继续。否则它会在自己的页面上显示 "Wrong firmware, inactive"，不改动相机。
写帧间隔表之前，它会检查要改的每个字：每个都必须是原厂值或模块自己的值，否则不碰这张表。

[zf-topscreen](https://github.com/QHXWL/zf-topscreen) v0.4.0 及以后的版本会在 *Burst speed* 模式下显示 zf-burst 设定的速度（`14`、`15`、`16`）。

## 安装

1. 从 [Releases](../../releases) 页面下载 `zf-burst.wlm`（或按下文自行编译）。
2. 把它复制到存储卡上的 `FENESTRA/zf-burst.wlm`。
   在 macOS 上复制时不要带扩展属性，并删除 AppleDouble 文件——Fenestra 会把
   `._zf-burst.wlm` 当作模块，只要存在这种文件就拒绝加载模块：
   ```sh
   COPYFILE_DISABLE=1 cp -X zf-burst.wlm "/Volumes/<card>/FENESTRA/"
   find "/Volumes/<card>/FENESTRA" -name '._*' -delete
   ```
3. 照常在相机上启动 Fenestra。选择 H+，查看 **Now** 一行（见下文）。

要停用它，把文件改名为 `zf-burst.wlm.disabled`，或使用 Fenestra 的模块管理器。

## 菜单

Fenestra 菜单中的 **Burst speed** 页面（相机上的菜单文字为英文）：

- **H+ RAW 12-bit**：`On (12-bit, 14 fps)`（默认）或 `Off (14-bit, 11 fps)`。选 `Off` 时，模块在所有释放模式下都保持 NEF 为 14 位。
- **H+ speed**：`14 fps (stock)`（默认）、`15 fps (66 ms)` 或 `16 fps (62 ms)`，即机械快门、电子前帘快门和电子快门的
  12 位 H+ 帧间隔。14 位的间隔（11 幅/秒）不变。
- **Now**：是否选择了 H+、相机将使用的 NEF 位深以及 12 位 H+ 间隔，例如 `H+, 12-bit, 62 ms` 或 `not H+, 14-bit, 71 ms`。
  缺少某项时这里会显示错误文字（例如 "Wrong firmware, inactive"）；`table --` 表示无法检查帧间隔表，此时 *H+ speed* 为灰色不可选。

Fenestra 运行期间，模块会持续检查释放模式，在你切换进出 H+ 后更改位深。连拍之前，**Now** 一行会告诉你相机将使用哪种位深。

所选项在关机后仍会保留，存放在一个小文件 `FENESTRA/zfbs.sel` 中（内容 `zf-burst h=1 s=2`；`h` 1 = 12 位开，0 = 关；
`s` 0 / 1 / 2 = 14 / 15 / 16 幅/秒），每次更改时重写。Fenestra 的存储卡访问只能新建文件，所以模块先用相机自己的删除文件函数删掉旧文件。
v0.2.0 及以前的版本每次更改都会新建一个 `zfbsNNNN.sel`：本版本第一次启动时应用其中最新的一个并存为 `zfbs.sel`，然后删除这些编号文件。

**在 H+ 下关机：** 位深是相机的一个设置，相机关机时可能会保存它。如果相机在 H+ 下关机，之后不启动 Fenestra
（或停用了本模块）就开机，NEF 可能在所有释放模式下都保持 12 位。带本模块启动一次 Fenestra 即可改回。
保险起见，在关机或停用模块之前先切换到 H+ 以外的模式。

## 编译

使用上述版本的 Fenestra、AArch64 交叉编译器和 AArch64 版 GNU binutils（2.42 可复现发布的 `.wlm`）编译。

```sh
# 在 Fenestra 检出目录中
mkdir -p modules/zf-burst && cp /path/to/zf-burst/src/module.c modules/zf-burst/
python3 host/build_sdk_module.py modules/zf-burst/module.c \
    --id zf-burst --target zf-c301 --optimize s --output-dir build/zf-burst
```

决策逻辑（哪些释放模式值算作 H+、要求的位深、写入和接受的间隔字、保存文件、状态文字，以及所有文字在每种相机语言下都能绘制）
有一个主机单元测试，不需要相机或模拟器：

```sh
cc -std=c11 -w -I src -I /path/to/Fenestra/include -o test_logic tests/test_logic.c && ./test_logic
```

## 测试状态

| 检查项 | 结果 |
|---|---|
| 预检代码字与 C 3.01 固件一致（原厂 EG 和两个 Fenestra link81 核心） | 通过 |
| `zf-c301` 的 `.wlm` 包校验；Fenestra 的 `build_sdk_module.py` 可逐字节复现发布的 `.wlm` | 通过 |
| 主机单元测试 `tests/test_logic.c`：H+ 识别；H+ / CH / CL / S / C15 / C30 / 未读取值下的位深；选项开 / 关；停止时；14 / 15 / 16 幅/秒的间隔字，接受和拒绝的字；保存文件名、解析和格式；删除路径和从编号文件迁移；状态文字；所有文字在每种界面语言下都能绘制且不超过 27 个字符 | 通过 |
| zf-qemu，link81 Fenestra 固件，已选 H+：激活 Fenestra 后，拍摄的位深标志（`0x0A03CD91A8`）从 1（14 位）变为 0（12 位）并保持 0；不装模块时保持 1 | 通过 |
| zf-qemu，错误固件（测试版本中改动了一个预检值）：模块不起作用，位深标志保持 1 | 通过 |
| zf-qemu，保存的选择为 16 幅/秒：三个 12 位 H+ 间隔字变为 62 ms，14 位的字保持 89 / 89 / 120 ms，位深标志为 0 | 通过 |
| zf-qemu，v0.3.0 单个保存文件：五个编号文件 `zfbs0000…0004.sel`（最新为 16 幅/秒）→ 应用 16 幅/秒，之后卡上只有 `ZFBS.SEL`（`h=1 s=2`）；`zfbs.sel`（15 幅/秒）加编号文件 → 以 `zfbs.sel` 为准（66 ms），编号文件被删除，`zfbs.sel` 不变；启动时重写 `zfbs.sel` 的测试版本把它删除后重新创建 | 通过 |
| 尼康 Zf C 3.01 + Fenestra（真机），机械快门：14 / 15 / 16 幅/秒设置下 H+ 的 NEF 为 13.8–14.0 / 15.0–15.2 / 16.1 幅/秒（1/500 秒），14 / 16 幅/秒设置下为 14.2 / 16.0 幅/秒（1/2000 秒）；58–50 ms 的间隔都停在 16.4 幅/秒（1/500 秒）和 16.8 幅/秒（1/2000 秒） | 通过 |

未实测：电子快门下 H+ 的速度、电子前帘快门下的 15 / 16 幅/秒，以及连拍在缓存填满前能持续多久（取决于存储卡）。

## 免责声明

这是一个非官方的独立项目，**与尼康株式会社（Nikon Corporation）以及 Fenestra / WonderLantern
的作者均无关联，也未获得其授权或认可**。"Nikon" 和 "Zf" 是其各自所有者的商标，此处仅用于说明兼容性。

本仓库不包含尼康固件、解密或修改过的固件镜像，也不包含尼康代码；只包含原创源代码、
校验固件所需的少量指令字和地址，以及文档。相机和固件需由你自行提供。

本软件**按"原样"提供，不附带任何形式的担保**。改变相机固件的行为可能使保修失效、损坏数据
或导致相机故障。任何使用后果由你自行负责。请不要在无法承受故障风险的相机上使用。

## 许可证

[CC BY-NC-SA 4.0](LICENSE)，与 Fenestra 相同，并附带 Fenestra 同样适用的
[商业摄影许可](EXCEPTIONS.md)：你可以用自己的相机将本模块用于有偿的拍照和视频工作，
但不得出售本模块，也不得收费为他人安装。参见 [NOTICE.md](NOTICE.md)。

中英文版本如有出入，以英文版本为准；许可证和法律条款以 `LICENSE`、`EXCEPTIONS.md` 和
`NOTICE.md` 的英文原文为准。
