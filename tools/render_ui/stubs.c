/* ui_events.cpp 在主机上要拖进 Music.h / FreeRTOS / esp_heap_caps，
 * 这里只给出「链接所需」的空实现：本次渲染只做静态界面，不触发任何交互。
 * 界面外观完全由 lib/ui 的生成代码与真实图片/字库决定，故渲染结果可信；
 * 交互逻辑（列表页、音量面板行为）不在本文件范围内。
 */
#include "lvgl.h"
#include "ui.h"
#include <stdint.h>
#include <stdlib.h>

/* 本仓库的 LVGL 把 PNG 解码器的分配器换成了 ESP-IDF 的 heap_caps_*（见
 * lib/lvgl/src/extra/libs/png/lodepng.c 里的 esp_heap_caps.h）。主机上编译时用
 * -DLODEPNG_NO_COMPILE_ALLOCATORS 把它关掉，改由 libc 分配。本工程并不解码 PNG
 * （图片都是 ui_img_*.c 里的原始像素数组），这些符号只为让链接通过。 */
void *lodepng_malloc(size_t size) { return malloc(size); }
void *lodepng_realloc(void *p, size_t size) { return realloc(p, size); }
void lodepng_free(void *p) { free(p); }

void PauseClicke(lv_event_t *e) {}
void PlayClicked(lv_event_t *e) {}
void NextClicke(lv_event_t *e) {}
void PlayModeClicked(lv_event_t *e) {}
void VolumeClicked(lv_event_t *e) {}
void PrevClicked(lv_event_t *e) {}
void PlayListButtonClicked(lv_event_t *e) {}
void VolumeValueChange(lv_event_t *e) {}

/* 这两个只在 ui_Screen1.c 里被注册为事件回调（真正实现位于 src/ 与
 * ui_events.cpp 的列表页逻辑），静态渲染不需要它们干活。 */
void ui_event_ProgressBar(lv_event_t *e) {}
void ui_event_Jiaopian(lv_event_t *e) {}

/* ── 固件里由 src/ 提供的符号，主机渲染时给最朴素实现 ── */

/* src/FontManager.cpp 在 ENABLE_EXTERNAL_FONT=0 时就是返回内置全量字库，
 * 主机上照抄这一行为，中文字形与真机一致。 */
const lv_font_t *FontManager_GetFont(void)
{
    return &ui_font_AlibabaPuHuiTi_12;
}

/* 顶栏封面点击（真机用来展开/收起菜单），静态渲染用不到。 */
void ui_event_Image1(lv_event_t *e) {}
