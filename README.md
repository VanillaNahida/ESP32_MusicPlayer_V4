<div align="center">
  ![:name](https://count.getloli.com/@ESP32_MusicPlayer_V4?name=ESP32_MusicPlayer_V4&theme=minecraft&padding=6&offset=0&align=top&scale=1&pixelated=1&darkmode=auto)
</div>
<div align="center">

  [![GitHub stars](https://img.shields.io/github/stars/VanillaNahida/ESP32_MusicPlayer_V4?style=flat-square)](https://github.com/VanillaNahida/ESP32_MusicPlayer_V4/stargazers)
  [![GitHub forks](https://img.shields.io/github/forks/VanillaNahida/ESP32_MusicPlayer_V4?style=flat-square)](https://github.com/VanillaNahida/ESP32_MusicPlayer_V4/network)
  [![GitHub issues](https://img.shields.io/github/issues/VanillaNahida/ESP32_MusicPlayer_V4?style=flat-square)](https://github.com/VanillaNahida/ESP32_MusicPlayer_V4/issues)
  [![Platform](https://img.shields.io/badge/Platform-ESP32--S3-brightgreen.svg?style=flat-square)]()
  [![Framework](https://img.shields.io/badge/Framework-Arduino-blue.svg?style=flat-square)]()
  [![LVGL](https://img.shields.io/badge/LVGL-8.3.11-orange.svg?style=flat-square)]()
  [![Author](https://img.shields.io/badge/%E4%BD%9C%E8%80%85-VanillaNahida-green)](https://github.com/VanillaNahida)

</div>

# ESP32-S3 音乐播放器 🎵

一块 240×320 的 ST7789 屏、一颗 ESP32-S3-WROOM-1 **N16R8**、一片 PCM5102A，加上 LVGL 8.3 和 ESP8266Audio，做成一台能塞进口袋的**本地无损音乐播放器**。

它不联 Wi-Fi、不接云端，只认 TF 卡：递归扫全卡、解析 ID3/Vorbis 标签、异步解专辑封面、三级回退找歌词、自适应 UTF-8/GBK/UTF-16 编码，播放列表以二进制缓存落盘，开机直接续播上次那首。

# 程序界面

> [!NOTE]
> 下面三张图**不是照片，也不是设计稿**：它们是 `lib/ui` 里那套真实界面代码（SquareLine 生成的 C + 自带的图片数组与 44,812 字形中文字库）在 PC 上用 LVGL 8.3.11 渲染出来的，渲染器见 [`tools/render_ui/`](tools/render_ui/README.md)。改一行布局、重跑一次 `build.sh` 就能出新图，所以这里永远不会和代码脱节。

| 播放中 | 已暂停 | 音量面板 |
| :---: | :---: | :---: |
| ![播放中](docs/ui/playing.png) | ![已暂停](docs/ui/paused.png) | ![音量面板](docs/ui/volume.png) |
| 黑胶缓慢旋转，专辑封面居中；点唱片进入歌曲信息 | 中间键由「暂停」切成「播放」，顶栏文案同步 | 底部喇叭键呼出，5 秒无操作自动收起 |

> 播放列表 / 文件浏览 / 歌曲信息 / 各类弹窗**没有图**：它们由 `src/` 在运行时用 `lv_obj_create()` 动态搭建，还依赖 SD 卡内容，主机渲染器只编 `lib/ui`，截不到。

<details>
<summary>布局尺寸（240×320，ASCII 示意）</summary>

```text
┌────────────────────────────────┐
│ [文件]     正在播放     [菜单] │  TopPanel 240×25
├────────────────────────────────┤
│                                │
│          ╭──────────╮          │  黑胶唱片底图 169×164
│          │ 专辑封面 │          │  封面 93×93（或 155×155）
│          │  93×93   │          │  点唱片 → 歌曲信息
│          ╰──────────╯          │
│                                │
├────────────────────────────────┤
│ 00:42  ━━━━━━●────────  03:51  │  进度条：拖动预览，松手才跳转
│ 上一首 播放 下一首 模式 音量   │  BottomPanel
└────────────────────────────────┘
```

</details>

| 界面 | 入口 | 说明 |
| --- | --- | --- |
| 主界面 | 开机默认 | 顶栏显示播放状态文字（正在播放 / 单曲循环 / 目录循环 / 随机播放），底部为时间、进度条与五个操作键 |
| 播放列表 | 顶栏右侧「菜单」图标 | 全卡扫描结果（`PL_MODE_FLAT`），虚拟化行池只渲染可见行，上千首也不卡 |
| 文件浏览 | 顶栏左侧图标 | 直接从卡根目录读，可进子目录、可播**未入列表**的单个文件（`PL_MODE_BROWSE`） |
| 音量面板 | 底部喇叭键 | 弹出后 5 秒无操作自动收起 |
| 歌曲信息 | 点黑胶唱片区域 | 标题 / 艺术家 / 专辑 / 作曲家 / 路径 / 格式 / 时长 / 文件大小 / 采样率 / 码率 / 位深 / 声道 |
| 重建列表弹窗 | 按住 BOOT 键 | 二次确认后开始增量扫描，弹窗显示进度百分比与已发现数量 |
| 提示浮窗 | 自动 | 「SD卡未插入 / SD卡已拔出 / SD卡已插入」，挂在 `lv_layer_top()` 上，切屏不丢 |
| 性能浮窗 | 编译开关 | 左上角半透明小块：FPS / Loop 频率 / 内部堆 / PSRAM / LVGL 内存池 / 剩余栈 |

# 特点 ✨

- ✅ **七种格式**：`.mp3 .flac .wav .aac .m4a .ogg .opus`，Vorbis(Tremor) 与 opusfile 双解码器，隐藏文件（`._xxx.mp3`）自动跳过
- ✅ **高解析 FLAC**：解码器把源采样率与位深直接写到 I2S 输出对象（24bit 走 24bit 槽位），96kHz/24bit 可播，带宽瓶颈有 `[PROF]` 埋点可查
- ✅ **标签解析**：ID3v2（含 TCOM 作曲家）、Vorbis Comment、FLAC LYRICS，时长/采样率/码率/位深一并取出；`AudioFileSourceID3` 只套 MP3/AAC，FLAC/WAV/OGG 走原始文件源，避免流偏移 ≠ 文件偏移搞乱 seek
- ✅ **歌词三源回退**：① 同目录同名 `.lrc` → ② `/lrc/<歌名>.lrc`（从内嵌歌词导出） → ③ 曲目内嵌歌词（`USLT`/`ULT`，上限 10KB）
- ✅ **编码自适应**：不依赖 iconv，逐行判定 ASCII / 非法 UTF-8→GBK / 合法 UTF-8→按码点与语境复核，支持 UTF-8、GBK、GB2312、UTF-16LE/BE；配套 2048 行 GBK→Unicode 表由脚本生成
- ✅ **异步封面**：JPEG 走 ROM tjpgd、PNG 走 lodepng，独立低优先级任务解码成 RGB565+Alpha 静态位图，不阻塞 `lv_timer_handler()`
- ✅ **二进制列表缓存**：`/music_playlist.bin`（magic `MPL1`，256 字节定长记录，上限 20000 首，分块读），开机加载缓存而不是重扫卡
- ✅ **增量重建**：扫描用 `opendir/readdir` 单趟枚举、按 25ms 时间片让步给 UI，**只收目录不解析 ID3**（歌词推迟到播放时生成），几千首也不冻界面
- ✅ **不丢进度**：`/music_state.txt` 记住当前曲目索引，音量存 NVS，开机续播
- ✅ **拖动跳转**：进度条跟手预览、松手才跳；解码器无 seek，用「按字节位置重新装载」实现，CBR 精准、VBR 有秒级误差
- ✅ **三种播放模式**：单曲循环 / 目录循环 / 随机播放，按钮循环切换并同步顶栏文字与图标
- ✅ **SD 热插拔**：500ms 探测、2s 重挂防抖；拔卡自动停播清列表，插卡自动重挂并重建
- ✅ **触摸标定**：四点标定存 NVS，入口故意留在串口（`c`），避免「用错的标定去校准标定」死锁
- ✅ **4.4 万字内置字库**：DreamHanSansSC-W17 12px 全量字形直接编进固件；也可用 `ENABLE_EXTERNAL_FONT` 从 `/fonts/*.bin` 逐字按需读（`LazyFont`）
- ✅ **单 SPI 总线互斥 + 双核分工**：TFT / SD / 触摸共用 SPI2，全部串行化在 `AudioBusLock` 下；core0 跑解码任务，core1 跑 LVGL

# 硬件与接线 🔌

| 模块 | 器件 | 关键配置 |
| --- | --- | --- |
| 主控 | ESP32-S3-WROOM-1 **N16R8** | 16MB Flash + 8MB **OPI** PSRAM |
| 显示 | ST7789 240×320 SPI | `TFT_RGB_ORDER TFT_BGR`，`TFT_INVERSION_OFF`，SPI 27MHz（读 20MHz） |
| 触摸 | XPT2046（电阻屏） | 轮询式，**不使用 IRQ** |
| 存储 | TF / microSD | SPI 模式，CS 独立，10MHz，FAT32 |
| 音频 | PCM5102A（I2S DAC） | 16 个 DMA 缓冲 × 256 帧 |

| 功能 | GPIO | 备注 |
| --- | --- | --- |
| TFT SCLK / MOSI / MISO | 12 / 11 / 13 | 与 SD、触摸共用 SPI2 |
| TFT CS / DC / RST | 10 / 9 / 14 | |
| TFT BL（背光） | 4 | 低电平点亮（`TFT_BACKLIGHT_ON LOW`） |
| 触摸 CS | 15 | |
| 触摸 IRQ | 40 | 宏已定义但代码不用（纯轮询，避免中断里抢 SPI 总线） |
| TF 卡 CS | 38 | `SD.begin(38, SPI, 10000000)` |
| I2S BCLK / LRC / DIN | 1 / 2 / 8 | PCM5102A 的 SCK / LRCK / DIN |
| BOOT 键 | 0 | 内部上拉，按下为低 → 重建播放列表 |

> [!WARNING]
> N16R8 的 26~37 脚被 **Flash 与 OPI PSRAM** 占用，19/20 是 USB-JTAG，3/45/46 是 strapping 脚，43/44 是 UART0。可用余量只有 `1 2 8 16 17 18 21 39 40 41 42 47 48`（8 已给 I2S DOUT）。加外设前先看 `lib/Music/Music.cpp` 顶部的引脚白名单注释。

分区表 `partitions.csv`：`nvs` 20KB / `otadata` 8KB / `app0` **7MB** / `spiffs` 8.9MB（未使用）。当前固件约 **5.2MB**（大头是内置字库），换更大的字库前务必留出余量。

# 使用方法

## 1、准备 TF 卡

把音频放进任意目录（支持多级子目录，程序会递归全卡扫描）：

```text
/                          ← 卡根目录
├── Music/
│   ├── 01 - 晴天.flac
│   └── 02 - 稻香.mp3
├── Podcast/               ← 子目录会被一起扫进来
├── lrc/                   ← 可选：集中存放歌词
│   └── 晴天.lrc
└── fonts/                 ← 可选：外挂字库（需开 ENABLE_EXTERNAL_FONT）
    └── DreamHanSansSC-W17-12.bin
```

> [!NOTE]
> 卡请格式化为 **FAT32**。歌曲文件名建议保持「序号 - 曲名」，列表按目录遍历顺序显示；`music_playlist.bin` 与 `music_state.txt` 会自动生成在卡根目录，不必手动创建。

## 2、编译并烧录

```bash
# 安装 PlatformIO Core 后（或用 VSCode 的 PlatformIO 插件）
pio run -t upload --upload-port COM3

# 打开串口看日志
pio device monitor -b 115200
```

> [!WARNING]
> 首次编译前请确认 `lib/ESPAudio/` 存在（见「常见问题 8」）。这个目录带 SPI 总线互斥补丁，缺失时**能编译但播放与刷屏会互踩**。

## 3、首次开机

1. 插卡上电，屏幕点亮后进主界面；
2. 若卡上没有 `music_playlist.bin`，开机即自动进入首次扫描（带进度弹窗，**不提供取消**——建列表是后续一切操作的前提）。百分比是估算值（目录枚举没有固定分母），转圈表示仍在推进；
3. 扫完弹窗显示结果后回到主界面，点顶栏右侧图标进列表选曲。

## 4、日常操作

| 操作 | 作用 |
| --- | --- |
| 点顶部左图标 | 文件浏览（可播未入列表的文件） |
| 点顶部右图标 | 打开播放列表 |
| 点唱片封面 / 黑胶底图 | 打开「歌曲信息」 |
| 拖动进度条 | 预览位置，**松手才跳转**；手指滑出控件则取消 |
| 点喇叭 | 音量面板（5 秒自动收起） |
| 点循环图标 | 单曲循环 → 目录循环 → 随机播放 |
| **长按 BOOT 键** | 确认后重建播放列表（插了新歌就按它） |
| 直接拔插 TF 卡 | 自动停播 / 自动重挂并重建，无需重启 |

# 常见问题 ❓

### 1、歌词显示成方块或乱码？

先确认文件本身不是 GB18030 四字节字符（本实现只做 GBK 双字节映射）。UTF-8 / GBK / GB2312 / UTF-16LE/BE 都会被自动识别；个别「整首都像 CJK 但又混了西文」的行会做两遍扫描按文件语境判定。仍不对就用 UTF-8 重存一份同名 `.lrc` 覆盖内嵌歌词（优先级最高）。

### 2、拖动进度条跳转不准？

解码器（`AudioGeneratorMP3/FLAC/…`）没有 seek 能力，本项目用「目标时间 ÷ 总时长 × 文件大小」算出字节位置后**重新装载**。CBR 文件基本精准，VBR MP3 可能差几秒——这是按字节估算的固有误差。

### 3、96kHz/24bit FLAC 播起来断断续续？

先打开埋点看瓶颈在哪：

```ini
build_flags = -DENABLE_AUDIO_PROFILE=1
```

每秒输出一行 `[PROF]`：`out` 要能跟上采样率，`bud` 非 0 说明解码跟不上，`lock` 偏高说明 SPI 被刷屏抢走。完整判读方法见 `.trae/documents/高解析度FLAC播放卡顿优化方案.md`。

### 4、改了字库之后固件放不下 / 启动异常？

`app0` 只有 7MB。全量 4.4 万字约占 4.4MB，实测固件 5.2MB。两条路：

- 用 `tools/make_ui_font.py --check` 先干跑看缺字，再只补需要的字符；
- 开 `-DENABLE_EXTERNAL_FONT=1`，把字体生成成 LVGL `.bin` 放卡上 `/fonts/`，固件里就不再背字库。

### 5、触摸位置对不上？

在串口终端发 `c` 进入四点标定，依次点屏幕四角提示的位置；发 `x` 可取消，发 `t` 打印当前标定参数与实测换算结果。标定值存在 NVS，重新烧固件不会丢。

> [!NOTE]
> 校准入口故意只放在串口：如果触摸已经错位，还想用错的标定去点「校准按钮」，人手根本点不准。

### 6、能换别的板子吗？

可以，但要同时改三处：`platformio.ini` 的 `board` / `board_build.flash_size`、`partitions.csv`（`app0` 至少 6MB 才放得下内置字库）、以及确认目标板带 **8MB PSRAM**（LVGL 110KB 内存池靠 `heap_caps_malloc_prefer` 落到 PSRAM，没有 PSRAM 会直接 OOM）。

### 7、开机一直显示「SD卡未插入」？

依次排查：卡是否为 FAT32；CS 是否接在 38；卡座供电是否稳；`SD.begin` 的 SPI 频率（当前 10MHz）在长排线或劣质卡上可降到 4MHz 试。程序每 500ms 探测一次，插好卡后约 2 秒会自动重挂。

### 8、`lib/ESPAudio/` 为什么不在仓库里？

它是 ESP8266Audio 2.0.0 的定制分支，除了常规解码器还带 `AudioBusLock`（SPI 总线互斥）与几处调度补丁。`.gitignore` 目前忽略了该目录，本地克隆后需要自备；缺了它固件仍能编过，但 TFT 刷屏与 SD 读卡会互踩，表现为花屏或爆音。

### 9、播放列表最多多少首？

上限 20000（`PLAYLIST_MAX_COUNT`），每首路径最长 256 字节（`PLAYLIST_PATH_MAX`）。超出的会被截断并在扫描结束时提示 `s_scanTruncated`。

### 10、为什么一点「菜单」进列表，主界面就「消失」了？

不是 bug：进列表页时会 `lv_disp_load_scr` 切屏后 `lv_obj_del_async(ui_Screen1)` 把主界面整个释放掉，省出几十 KB 给虚拟列表行池；返回时再重建。同理，弹窗和浮窗一律挂 `lv_layer_top()`，这样切屏不会把它们带走。

# 项目结构

```text
ESP32_MusicPlayer_V4/
├── platformio.ini              # 板型、Flash/分区、编译开关（性能浮窗/外挂字库/埋点）
├── partitions.csv              # nvs 20KB / otadata 8KB / app0 7MB / spiffs 8.9MB
├── src/                        # 业务层（不含界面布局）
│   ├── main.cpp                # 启动顺序、LVGL 移植层、主循环、串口命令
│   ├── Touch.cpp / .h          # XPT2046 轮询 + 原始值→屏幕坐标
│   ├── TouchCal.cpp / .h       # 四点标定（串口触发，存 NVS）
│   ├── AlbumArt.cpp / .h       # 封面后台解码（JPEG/PNG → RGB565 位图）
│   ├── SongInfo.cpp / .h       # 「歌曲信息」弹层
│   ├── PlaylistTool.cpp / .h   # BOOT 键二次确认 + 分片扫描进度弹窗
│   ├── SdHotplug.cpp / .h      # TF 卡热插拔探测与提示浮窗
│   ├── FontManager.cpp         # 内置/外挂字库选择
│   ├── LazyFont.cpp            # 逐字按需加载 LVGL bin 字体
│   └── PerfOverlay.cpp / .h    # 性能浮窗（编译开关）
├── lib/
│   ├── Music/                  # 播放核心：扫描、标签、歌词、列表缓存、状态
│   │   ├── Music.cpp / .h      # 3100+ 行主逻辑
│   │   ├── LyricEncoding.h     # 歌词编码逐行判定
│   │   └── GbkTable.h          # GBK→Unicode 表（脚本生成，勿手改）
│   ├── ESPAudio/               # ESP8266Audio 定制分支 ★ 未入库，需自备
│   ├── TFT_eSPI/               # 2.5.43，引脚全在 User_Setup.h
│   ├── lvgl/                   # 8.3.11
│   ├── lv_conf.h               # 16 位色、110KB 内存池（落 PSRAM）
│   └── ui/                     # SquareLine 1.5.1 导出的界面 + 手写事件
│       ├── ui_Screen1.c        # 主界面布局（手工改过）
│       ├── ui_events.cpp       # 列表页/音量/进度条/模式切换全部交互
│       └── ui_font_AlibabaPuHuiTi12.c  # 内置字库（55 万行，别用编辑器打开）
├── tools/                      # 主机端脚本（字体、GBK 表、编码回归）
│   ├── gen_lvgl_font_bin.py    # TTF/TTC → LVGL bin 字体
│   ├── make_ui_font.py         # 重建内置 .c 字库（支持 --check）
│   ├── font_coverage.py        # 字符覆盖检查
│   ├── gen_gbk_table.py        # 生成 GbkTable.h
│   ├── ttc_extract.py          # .ttc → .ttf
│   ├── test_lyric_encoding.py  # 歌词编码回归测试
│   └── render_ui/              # 主机端 LVGL 渲染器：把 lib/ui 渲染成 README 里的界面图
├── docs/ui/                    # README 用界面图（由 tools/render_ui 生成，勿手改）
├── .fontgen/                   # ★ 未入库：字符集与 lv_font_conv 中间产物
├── assets/                     # ★ 未入库：字体源文件与预览图
└── .trae/documents/            # 96kHz FLAC 卡顿排障方案（含判读表）
```

# 开发指南

## 环境准备

- **PlatformIO Core**（或 VSCode + PlatformIO IDE 插件）
- **Python 3.9+**：仅 `tools/` 下的字体/码表脚本需要，依赖 `fonttools`、`lv_font_conv`（前者可 `pip install fonttools`，后者是 npm 包）
- **Node.js**：`.fontgen/gen_font.js` 走 `lv_font_conv`，需要 `npm i` 装依赖

## 编译与烧录

```bash
pio run                          # 编译
pio run -t upload --upload-port COM3   # 烧录（921600）
pio run -t clean                 # 清理
pio device monitor -b 115200     # 串口日志
```

> [!NOTE]
> `board_build.partitions = partitions.csv` 与 `board_build.flash_size = 16MB` 必须成对生效；`lib_archive = yes` 让库先归档再链接，可显著缩短增量编译时间。

## 串口调试命令

| 命令 | 作用 |
| --- | --- |
| `t` | 打印当前标定参数 + 实测换算结果 |
| `c` | 开始四点触摸标定 |
| `x` | 取消标定 |

日志关键字：`[SCAN]` 扫描阶段、`[PLTOOL]` BOOT 键流程、`[PROF]` 播放埋点、`播放状态已保存/加载`；若出现 `[UI] 警告：解码任务已 3 秒无响应`，说明 core0 上的 `Music_Loop()` 没推进，继续往上翻 `[AUDIO] 警告：单次解码阻塞`。

## 编译开关（`platformio.ini` 的 `build_flags`）

| 宏 | 默认 | 作用 |
| --- | --- | --- |
| `ENABLE_PERF_OVERLAY` | 关 | 左上角性能浮窗：FPS / Loop ~200Hz / Int 内部堆 / PS PSRAM / LV 内存池 / Stk 剩余栈 |
| `ENABLE_EXTERNAL_FONT` | 关 | 从 SD `/fonts/*.bin` 逐字按需载字，固件不背字库 |
| `ENABLE_AUDIO_PROFILE` | 关 | 每秒 `[PROF]` 埋点（sd / flac / i2s 三组统计） |
| `ARDUINO_LOOP_STACK_SIZE=16384` | 开 | loopTask 栈加到 16KB（重建列表时要在栈上解析路径与标签） |

## 字库工作流

```bash
# 1) 检查现有内置字库缺哪些字
python tools/make_ui_font.py --check

# 2) 用新字体重建内置 .c（复用原 size/symbols/metrics）
python tools/make_ui_font.py

# 3) 或者生成可外挂的 LVGL bin 字体（全量 cmap）
python tools/gen_lvgl_font_bin.py assets/DreamHanSansSC-W17.ttf \
    -o assets/DreamHanSansSC-W17-12.bin --size 12

# 4) .ttc 集合先拆单文件（lv_font_conv 不认 ttcf）
python tools/ttc_extract.py assets/梦源黑体SC-W17.ttc -o assets/DreamHanSansSC-W17.ttf
```

> [!WARNING]
> 别用编辑器打开 `lib/ui/src/ui_font_AlibabaPuHuiTi12.c`（55 万行）。生成脚本已处理 Windows 32767 字节命令行限制：连续区段走 `-r`、孤立码点走 `--symbols`。

## 重建界面图

README 里的界面图由 `tools/render_ui/` 在 PC 上渲染，**不烧录、不拍照**：

```bash
bash tools/render_ui/build.sh                # 编译 LVGL + lib/ui + harness（首次 1~2 分钟）

cd build/render_ui
./render.exe main main.bmp                   # 可选 main / paused / volume / menu
cd ../..

python tools/render_ui/bmp2png.py build/render_ui/main.bmp docs/ui/playing.png
```

只依赖 gcc + Pillow，不需要 SDL2 / ESP-IDF。渲染器的工作方式、只能截 `lib/ui` 的原因见
[`tools/render_ui/README.md`](tools/render_ui/README.md)。

## 数据文件格式

| 文件 | 格式 | 说明 |
| --- | --- | --- |
| `/music_playlist.bin` | 头 + 定长记录 | magic `MPL1`(0x314C504D)、版本 1、每首 256 字节路径，分块读避免一次分配 |
| `/music_state.txt` | 一行十进制 | 当前曲目索引，非法则忽略并重新从第 1 首开始 |
| NVS | Preferences | 音量（默认 15/21）、触摸标定参数 |

## 开发约定（重要，都是踩过的坑）

1. **跨核读时长必须走 `Music_GetDuration()`**——裸全局缺 `volatile`，UI 会读到陈旧值。
2. **扫目录禁止 `File::openNextFile()`**——它逐条按路径 stat，277 首 ≈3.8 万次目录项扫描，界面直接冻住。统一用 `Music_OpenDir/ReadDir/CloseDir`（`opendir/readdir`）。
3. **所有 SPI 访问套 `AudioBusLock()`**——TFT、SD、触摸共用 SPI2，解码任务与刷屏并发会花屏/爆音。
4. **LVGL 绘制缓冲必须在内部 RAM**——DMA 读不了 PSRAM，`LV_DRAW_BUF_PIXELS` 固定 `240*320/4`（1/4 屏）。
5. **不要动 CPU 主频**——`setCpuFrequencyMhz(getCpuFrequencyMhz())` 那行是故意的，APB 变更回调会并发改写 SPI 分频寄存器。
6. **切屏顺序**：先 `lv_disp_load_scr()` 再 `lv_obj_del_async()`；弹窗/浮窗统一挂 `lv_layer_top()`。
7. **UI 层不碰 SD 与解码器**——只调 `Music_*` 接口；`lib/ui` 编译时不含 `src/` 头文件路径，跨层引用用 weak 符号（见 `ui_events.cpp` 的 `SongInfo_Open`）。
8. **改布局回 SquareLine**（工程名 `SquareLine_Project_MusicPlayer`，Studio 1.5.1）导出后合事件代码，别在 `ui_Screen1.c` 里大改。
9. **新增引脚先查白名单**：`1 2 8 16 17 18 21 39 40 41 42 47 48`。

## 提交前自检

- `pio run` 通过，且 `firmware.bin` < 6.5MB（`app0` 7MB 上限）；
- `python tools/make_ui_font.py --check` 返回 0（无缺字）；
- 改动歌词判定后跑 `python tools/test_lyric_encoding.py tools/lyric_encoding_test.cpp`；
- 硬件相关改动在实机上验证：刷屏无花屏、播放大文件无爆音、拔插卡能自恢复。

# 依赖与致谢 🙏

| 依赖 | 版本 | 用途 |
| --- | --- | --- |
| [LVGL](https://github.com/lvgl/lvgl) | 8.3.11 | 图形库 |
| [TFT_eSPI](https://github.com/Bodmer/TFT_eSPI) | 2.5.43 | ST7789 驱动 |
| [ESP8266Audio](https://github.com/earlephilhower/ESP8266Audio) | 2.0.0（定制） | 解码器 + I2S 输出 |
| [XPT2046_Touchscreen](https://github.com/PaulStoffregen/XPT2046_Touchscreen) | alpha+sha.26b691b | 触摸驱动 |
| [SquareLine Studio](https://squareline.io/) | 1.5.1 | 界面生成 |
| [DreamHanSansSC-W17](https://github.com/laishulu/HarmonyOS-Sans) | — | 内置 4.4 万字点阵源 |

# 反馈BUG 🐛

遇到问题请提 [Issue](https://github.com/VanillaNahida/ESP32_MusicPlayer_V4/issues)，附上：

- 板子型号与 Flash/PSRAM 配置；
- 串口日志（含 `[SCAN]` / `[PROF]` 相关行）；
- 出问题的音频文件格式、采样率、位深、码率。

## Star History

<a href="https://star-history.com/#VanillaNahida/ESP32_MusicPlayer_V4&Date">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="https://api.star-history.com/svg?repos=VanillaNahida/ESP32_MusicPlayer_V4&type=Date&theme=dark" />
    <source media="(prefers-color-scheme: light)" srcset="https://api.star-history.com/svg?repos=VanillaNahida/ESP32_MusicPlayer_V4&type=Date" />
    <img alt="Star History Chart" src="https://api.star-history.com/svg?repos=VanillaNahida/ESP32_MusicPlayer_V4&type=Date" />
  </picture>
</a>
