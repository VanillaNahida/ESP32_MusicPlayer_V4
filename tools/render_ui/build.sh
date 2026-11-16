#!/usr/bin/env bash
# 在 PC 上用真实 LVGL + 真实 UI 代码渲染界面，产出 BMP（随后由 bmp2png.py 转 PNG）。
# 为什么不用 SDL：本机没有 SDL2 开发库；LVGL 只需要一个 flush 回调即可输出像素。
set -euo pipefail
cd "$(dirname "$0")/../.."          # 仓库根目录
mkdir -p build/render_ui

CFLAGS="-O0 -std=gnu11 -w -DLV_CONF_INCLUDE_SIMPLE=1"
INC="-Itools/render_ui -Ilib/lvgl -Ilib/lvgl/src -Ilib/ui/src"

# lib/ui 里除 ui_events.cpp 之外的源文件（ui_events.cpp 依赖 Music.h/FreeRTOS/ESP-IDF，见 stubs.c）
UI_SRC=$(ls lib/ui/src/*.c)

# shellcheck disable=SC2086
gcc $CFLAGS $INC -o build/render_ui/render.exe \
    $(find lib/lvgl/src -name '*.c') \
    $UI_SRC \
    tools/render_ui/harness.c \
    tools/render_ui/stubs.c \
    -lm

echo "built build/render_ui/render.exe"
