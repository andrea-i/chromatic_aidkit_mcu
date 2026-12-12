#pragma once

#include "osd_shared.h"
#include "settings.h"

typedef enum ForceDMGState
{
    kForceDMGState_Off,
    kForceDMGState_On,
    kNumForceDMGStates,
} ForceDMGState_t;

OSD_Result_t ForceDMG_Draw(void* arg);
void ForceDMG_Update(const ForceDMGState_t eNewState);
OSD_Result_t ForceDMG_OnButton(const Button_t Button, const ButtonState_t State, void *arg);
OSD_Result_t ForceDMG_OnTransition(void* arg);
ForceDMGState_t ForceDMG_GetState(void);
OSD_Result_t ForceDMG_ApplySetting(SettingValue_t const *const pValue);
void ForceDMG_RegisterOnUpdateCb(fnOnUpdateCb_t fnOnUpdate);
