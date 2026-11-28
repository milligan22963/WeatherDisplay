/* LVGL 8.4 configuration, shared by the firmware and the host preview (WS_HOST).
 * Only overrides live here; everything else takes lv_conf_internal.h's default. */
#ifndef LV_CONF_H
#define LV_CONF_H

#define LV_COLOR_DEPTH 16
#define LV_COLOR_16_SWAP 0      /* the flush callback swaps bytes as it pushes to the panel */

/* The ESP32 has no PSRAM (~320 KB total, shared with WiFi/TLS) and a static pool would eat
 * its limited static DRAM, so the firmware takes LVGL's memory from the heap. The host
 * preview uses the built-in pool so lv_mem_monitor() can report real usage. */
#ifdef WS_HOST
#define LV_MEM_SIZE (128U * 1024U)
#else
#define LV_MEM_CUSTOM 1
#endif

#ifndef WS_HOST
#define LV_TICK_CUSTOM 1
#define LV_TICK_CUSTOM_INCLUDE "Arduino.h"
#define LV_TICK_CUSTOM_SYS_TIME_EXPR (millis())
#endif

#define LV_USE_LOG 0
#define LV_USE_PERF_MONITOR 0

/* Fonts used by ui.cpp. */
#define LV_FONT_MONTSERRAT_14 1
#define LV_FONT_MONTSERRAT_16 1
#define LV_FONT_MONTSERRAT_20 1
#define LV_FONT_MONTSERRAT_24 1
#define LV_FONT_MONTSERRAT_28 1
#define LV_FONT_MONTSERRAT_48 1
#define LV_FONT_DEFAULT (&lv_font_montserrat_16)

/* Weather icons are PNGs on the SD card, decoded on demand. The cache holds the decoded
 * images (3 bytes/pixel), so repeated icons are free but distinct ones cost RAM. */
#define LV_USE_PNG 1
#define LV_IMG_CACHE_DEF_SIZE 12

#ifdef WS_HOST
#define LV_USE_FS_STDIO 1
#define LV_FS_STDIO_LETTER 'S'
#define LV_FS_STDIO_PATH ""
#endif

#endif
