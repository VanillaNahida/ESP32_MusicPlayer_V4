#!/usr/bin/env bash
# 在 PC 上用真实 LVGL + 真实 UI 代码渲染界面，产出 BMP（随后由 bmp2png.py 转 PNG）。
# 为什么不用 SDL：本机没有 SDL2 开发库；LVGL 只需要一个 flush 回调即可输出像素。
#
# 逐文件编译成 .o 再链接（而不是一条 gcc 命令喂 200+ 个源文件）：Windows 上单条
# 命令过长/内存峰值过高会让 cc1.exe 直接启动失败，分文件编译还能增量重编。
set -euo pipefail
cd "$(dirname "$0")/../.."          # 仓库根目录
OUT=build/render_ui
mkdir -p $OUT/obj

CFLAGS="-O0 -std=gnu11 -w -DLV_CONF_INCLUDE_SIMPLE=1 -DLODEPNG_NO_COMPILE_ALLOCATORS=1"
INC="-Itools/render_ui -Ilib/lvgl -Ilib/lvgl/src -Ilib/ui/src"

build_one() {   # $1 = 源文件, $2 = 输出 .o
    [ -f "$2" ] && [ "$2" -nt "$1" ] && return 0
    printf 'CC %s\n' "$1"
    gcc $CFLAGS $INC -c "$1" -o "$2"
}

OBJS=()
for f in $(find lib/lvgl/src -name '*.c') lib/ui/src/*.c tools/render_ui/harness.c tools/render_ui/stubs.c; do
    o="$OUT/obj/$(echo "$f" | tr '/\\' '__').o"
    build_one "$f" "$o"
    OBJS+=("$o")
done

gcc -o $OUT/render.exe "${OBJS[@]}" -lm
echo "built $OUT/render.exe"
