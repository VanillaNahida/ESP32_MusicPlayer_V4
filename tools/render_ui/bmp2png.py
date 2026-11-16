#!/usr/bin/env python3
"""把 render.exe 输出的 BMP 转成 PNG（可选按整数倍最近邻放大）。

用法：
    python tools/render_ui/bmp2png.py build/render_ui/main.bmp docs/ui/playing.png
    python tools/render_ui/bmp2png.py --scale 2 *.bmp        # 逐张放大 2 倍

为什么不让 render.exe 直接写 PNG：那样渲染器就得链 zlib/libpng；
而 BMP 是 54 字节头 + 裸像素，C 里 30 行就能写，转换交给 Python 更省事。
"""
import argparse
import pathlib

from PIL import Image


def convert(src: pathlib.Path, dst: pathlib.Path, scale: int) -> None:
    img = Image.open(src).convert("RGB")
    if scale > 1:
        # 最近邻放大：保持像素锐利，避免双线性把 1px 边框糊掉
        img = img.resize((img.width * scale, img.height * scale), Image.NEAREST)
    dst.parent.mkdir(parents=True, exist_ok=True)
    img.save(dst)
    print(f"{src} -> {dst} ({img.width}x{img.height})")


def main() -> None:
    ap = argparse.ArgumentParser(description="BMP -> PNG for the LVGL host renderer")
    ap.add_argument("inputs", nargs="+", type=pathlib.Path, help="输入的 .bmp 文件")
    ap.add_argument("-o", "--out", type=pathlib.Path, help="输出 .png（仅单个输入时可用）")
    ap.add_argument("-s", "--scale", type=int, default=1, help="最近邻放大倍数（默认 1）")
    args = ap.parse_args()

    if args.out and len(args.inputs) > 1:
        ap.error("-o/--out 只能在只有一个输入时使用")

    for src in args.inputs:
        dst = args.out if args.out else src.with_suffix(".png")
        convert(src, dst, args.scale)


if __name__ == "__main__":
    main()
