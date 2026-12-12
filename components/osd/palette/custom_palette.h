#pragma once

#include "osd_shared.h"
#include "settings.h"

#include <stdint.h>

enum {
    kCustomPal_NumShades = 4,   // 0 = lightest ... 3 = darkest
};

// Shade as GBC RGB555 (xBBBBBGGGGGRRRRR)
uint16_t CustomPal_GetShade(const uint8_t Shade);

// RGB555 -> 0xRRGGBB, for previews drawn by the OSD
uint32_t CustomPal_ToRGB888(const uint16_t Rgb555);

// Menu tab callbacks (the whole tab is a single page)
OSD_Result_t CustomPal_Draw(void* arg);
OSD_Result_t CustomPal_OnButton(const Button_t Button, const ButtonState_t State, void* arg);
OSD_Result_t CustomPal_OnTransition(void* arg);

// Restore persisted shades at boot (kSettingKey_CustomPal0..3)
OSD_Result_t CustomPal_ApplyShade0(const SettingValue_t* pValue);
OSD_Result_t CustomPal_ApplyShade1(const SettingValue_t* pValue);
OSD_Result_t CustomPal_ApplyShade2(const SettingValue_t* pValue);
OSD_Result_t CustomPal_ApplyShade3(const SettingValue_t* pValue);
