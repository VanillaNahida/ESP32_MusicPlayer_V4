# 主机端 UI 渲染器

把 `lib/ui` 里的**真实界面代码**（SquareLine 生成的 C + 真实图片数组 + 真实中文字库）
拿到 PC 上用 LVGL 8.3.11 跑起来，把 240×320 的画面导出成图片。
README 里那几张界面图就是这么来的 —— 不是照片，也不是设计稿。

## 为什么这么做

- 板子在手上时，拍屏照片有反光、色偏、摩尔纹，README 里看不清 1px 的描边；
- 界面代码本身就是 LVGL 的 C 代码，只在 ST7789 上跑没有意义，**在 PC 上同样能渲染**；
- 于是「改布局 → 出图」变成一条命令，不必反复烧录、拍照、修图。

## 怎么跑

```bash
# 1. 编译（首次约 1~2 分钟，主要是 24MB 的中文字库）
bash tools/render_ui/build.sh

# 2. 渲染四种状态之一：main / paused / volume / menu
cd build/render_ui
./render.exe main main.bmp

# 3. 转 PNG（--scale 2 可最近邻放大两倍）
cd ../..
python tools/render_ui/bmp2png.py build/render_ui/main.bmp docs/ui/playing.png
```

依赖：gcc（MinGW-w64 / Linux 均可）、Python + Pillow。**不需要 SDL2**，
也不需要 ESP-IDF —— 渲染器自带一个把像素写进内存帧缓冲的 `flush_cb`。

## 文件

| 文件 | 作用 |
| --- | --- |
| `harness.c` | 注册 240×320 显示驱动、`ui_init()`、按模式摆好状态、跑 60 帧后写出 BMP |
| `stubs.c` | `ui_events.cpp` 里那些依赖 `Music.h`/FreeRTOS/ESP-IDF 的交互回调的空实现，以及 `FontManager_GetFont()`（返回内置全量字库，与 `ENABLE_EXTERNAL_FONT=0` 的真机行为一致） |
| `lv_conf.h` | 由 `lib/lv_conf.h` 复制并做三处主机化改造，见文件头注释 |
| `build.sh` | 逐文件编译 LVGL + `lib/ui` + harness，再链接成 `build/render_ui/render.exe` |
| `bmp2png.py` | BMP → PNG（可选整数倍放大） |

## 已知边界

- **只渲染 `lib/ui`**：播放列表页、文件浏览页、歌曲信息页是 `src/` 在运行时用
  `lv_obj_create()` 动态搭的，还依赖 SD 卡，不在本渲染器范围内。
- 交互回调是空实现，所以这里只能得到**静态外观**，验证不了点击逻辑。
- 字形来自 `lib/ui/src/ui_font_AlibabaPuHuiTi12.c`（44,812 字形全量字库），
  真机若启用 `ENABLE_EXTERNAL_FONT` 从 SD 卡换字体，字形会不同。
