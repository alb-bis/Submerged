/* SPDX-License-Identifier: GPL-3.0-only */
/* Submerged: the app's half of the contract with fm1-base */
#pragma once
#include <stdint.h>
#include "plat.h"

#define APP_NAME "SUBMERGED"
#define APP_SPLASH                        /* app.c: a black screen */
void app_splash(void);
#define APP_BLOCK 256u
#define APP_VERSION "0.2.3-b"

enum { OBJ_SETTINGS, OBJ_PANEL, OBJ_NOBJ };
#define APP_STORE_MAP {0xFC000u, 0xDC000u}

void app_init(void);
void app_render(int32_t *lr, uint32_t n, uint32_t master_q12);
void app_panic(void);
void app_ui_init(void);
void app_frame(void);
void app_input_only(void);
void app_say(const char *a, const char *b);
