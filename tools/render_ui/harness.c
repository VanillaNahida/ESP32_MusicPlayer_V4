/* 主机端 LVGL 渲染器：把 lib/ui 的界面代码在 PC 上跑起来，输出 BMP。
 *
 * 不依赖 SDL / 窗口系统：自定义 flush_cb 把像素写进内存帧缓冲，跑若干帧后
 * 落盘成 BMP，再用 tools/render_ui/bmp2png.py 转 PNG。
 * 这样做的原因：本机没有 SDL2 开发库，而 LVGL 只需要一个 flush 回调就能渲染。
 */
#include "lvgl.h"
#include "ui.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define W 240
#define H 320

static lv_disp_draw_buf_t draw_buf;
static lv_color_t buf_a[W * 40];
static uint16_t fb[H][W];

static void flush_cb(lv_disp_drv_t *drv, const lv_area_t *area, lv_color_t *color_p)
{
    for (int y = area->y1; y <= area->y2; y++)
    {
        for (int x = area->x1; x <= area->x2; x++)
        {
            fb[y][x] = color_p->full;
            color_p++;
        }
    }
    lv_disp_flush_ready(drv);
}

static void write_bmp(const char *path)
{
    const int row_bytes = (W * 3 + 3) & ~3;
    const unsigned char pad[3] = {0, 0, 0};
    unsigned char hdr[54] = {0};

    const unsigned int data_size = row_bytes * H;
    const unsigned int file_size = 54 + data_size;

    hdr[0] = 'B'; hdr[1] = 'M';
    memcpy(&hdr[2], &file_size, 4);
    unsigned int off = 54; memcpy(&hdr[10], &off, 4);
    unsigned int ihs = 40; memcpy(&hdr[14], &ihs, 4);
    int w = W, h = H;
    memcpy(&hdr[18], &w, 4);
    memcpy(&hdr[22], &h, 4);
    unsigned short planes = 1, bpp = 24;
    memcpy(&hdr[26], &planes, 2);
    memcpy(&hdr[28], &bpp, 2);
    memcpy(&hdr[34], &data_size, 4);

    FILE *f = fopen(path, "wb");
    if (!f) { perror(path); exit(1); }
    fwrite(hdr, 1, 54, f);

    unsigned char row[row_bytes];
    for (int y = H - 1; y >= 0; y--)   /* BMP 自下而上 */
    {
        memset(row, 0, row_bytes);
        for (int x = 0; x < W; x++)
        {
            uint16_t px = fb[y][x];
            /* RGB565 → RGB888（与 LVGL 的 lv_color_to32 一致的 5/6/5 展开） */
            unsigned r = (px >> 11) & 0x1F;
            unsigned g = (px >> 5) & 0x3F;
            unsigned b = px & 0x1F;
            row[x * 3 + 0] = (unsigned char)((b * 255 + 15) / 31);
            row[x * 3 + 1] = (unsigned char)((g * 255 + 31) / 63);
            row[x * 3 + 2] = (unsigned char)((r * 255 + 15) / 31);
        }
        fwrite(row, 1, row_bytes, f);
        fwrite(pad, 1, row_bytes - W * 3, f);
    }
    fclose(f);
}

/* 应用一次「正在播放」的演示数据，模拟 main.cpp 里 UI_update() 的回写 */
static void apply_demo(void)
{
    lv_label_set_text(ui_MusicTitleLabel, "晴天");
    lv_label_set_text(ui_MusicArtistLabel, "周杰伦");
    lv_label_set_text(ui_MusicLrcLabel, "故事的小黄花 从出生那年就飘着");
    lv_label_set_text(ui_MusicTimeLabel1, "01:25");
    lv_label_set_text(ui_MusicTimeLabel2, "04:29");
    lv_bar_set_value(ui_Bar1, 32, LV_ANIM_OFF);

    /* 生成代码默认停在「暂停」态（PlayButton 可见、PauseButton 隐藏），
     * 真机 playing 时会反过来 —— 这里按正在播放处理，中间键显示暂停图标。 */
    lv_obj_add_flag(ui_PlayButton, LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(ui_PauseButton, LV_OBJ_FLAG_HIDDEN);
    lv_label_set_text(ui_Label2, "正在播放");
}

int main(int argc, char **argv)
{
    const char *mode = (argc > 1) ? argv[1] : "main";
    const char *out = (argc > 2) ? argv[2] : "shot.bmp";

    lv_init();
    lv_disp_draw_buf_init(&draw_buf, buf_a, NULL, W * 40);

    static lv_disp_drv_t drv;
    lv_disp_drv_init(&drv);
    drv.hor_res = W;
    drv.ver_res = H;
    drv.flush_cb = flush_cb;
    drv.draw_buf = &draw_buf;
    lv_disp_drv_register(&drv);

    ui_init();
    apply_demo();

    if (strcmp(mode, "volume") == 0)
    {
        lv_obj_clear_flag(ui_VolumePanel, LV_OBJ_FLAG_HIDDEN);
        lv_slider_set_value(ui_VolumeSlider, 15, LV_ANIM_OFF);
        lv_label_set_text(ui_VolumeValueLabel, "15");
    }
    else if (strcmp(mode, "menu") == 0)
    {
        lv_obj_clear_flag(ui_caidanPanel, LV_OBJ_FLAG_HIDDEN);
        lv_label_set_text(ui_Label1, "曲目（12/58）");
    }
    else if (strcmp(mode, "paused") == 0)
    {
        lv_obj_add_flag(ui_PauseButton, LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(ui_PlayButton, LV_OBJ_FLAG_HIDDEN);
        lv_label_set_text(ui_Label2, "已暂停");
    }

    /* 跑够帧数，让动画/滚动/布局都稳定下来 */
    for (int i = 0; i < 60; i++)
    {
        lv_tick_inc(20);
        lv_timer_handler();
    }

    write_bmp(out);
    printf("rendered %s -> %s\n", mode, out);
    return 0;
}
