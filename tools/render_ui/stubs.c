/* ui_events.cpp 在主机上要拖进 Music.h / FreeRTOS / esp_heap_caps，
 * 这里只给出「链接所需」的空实现：本次渲染只做静态界面，不触发任何交互。
 * 界面外观完全由 lib/ui 的生成代码与真实图片/字库决定，故渲染结果可信；
 * 交互逻辑（列表页、音量面板行为）不在本文件范围内。
 */
#include "lvgl.h"
#include <stdint.h>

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
