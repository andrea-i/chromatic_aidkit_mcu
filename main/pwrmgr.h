#pragma once

#include <stdbool.h>

void PwrMgr_Task(void *arg);
void PwrMgr_TriggerLightSleep(void);
void PwrMgr_IdleTimerPet(void);
bool PwrMgr_IsLPMActive(void);
void PwrMgr_SetLPM(const bool Active);
// Nested: light sleep is blocked while any caller holds an inhibit
void PwrMgr_InhibitSleep(bool Inhibit);
