#pragma once

#include "osd_shared.h"

// System tab items "SAVE STATE" / "LOAD STATE" (components/savestate does the work)
OSD_Result_t SaveStateMenu_DrawSave(void* arg);
OSD_Result_t SaveStateMenu_DrawLoad(void* arg);
OSD_Result_t SaveStateMenu_OnButtonSave(const Button_t Button, const ButtonState_t State, void *arg);
OSD_Result_t SaveStateMenu_OnButtonLoad(const Button_t Button, const ButtonState_t State, void *arg);
OSD_Result_t SaveStateMenu_OnTransition(void* arg);
