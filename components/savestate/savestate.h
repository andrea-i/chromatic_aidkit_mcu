#pragma once

// Save state slots: the FPGA captures/applies the state, the MCU keeps it in its
// internal flash ("savestate" partition). Save, load and the hotkeys use the
// selected slot. On a new cartridge it defaults to the game's most recently saved
// slot, else an empty one, else the least recently saved one.

#include <stdbool.h>
#include <stdint.h>

typedef enum SaveStateResult {
    kSSResult_None,
    kSSResult_Saving,
    kSSResult_Loading,
    kSSResult_Saved,
    kSSResult_Loaded,
    kSSResult_ErrNoFpgaSupport,   // FPGA build without save states
    kSSResult_ErrNoCart,
    kSSResult_ErrUnsupportedCart,
    kSSResult_ErrWrongGame,
    kSSResult_ErrNoState,
    kSSResult_ErrNoSlot,          // no usable slot (flash partition missing)
    kSSResult_ErrIncompatible,    // saved by another FPGA build / format
    kSSResult_ErrCorrupt,         // CRC error in flash
    kSSResult_ErrFlash,
    kSSResult_ErrLink,            // SPI link / PSRAM transfer error
    kSSResult_ErrFpga,            // the FPGA reported an error (timeout, bad state, aborted)
    kSSResult_ErrBusy,
} SaveStateResult_t;

// The selected slot
typedef struct SaveStateSlotInfo {
    bool     CartKnown;   // a cartridge was detected (see SaveState_RefreshCart)
    int      Slot;        // selected slot; -1 if none (no flash)
    bool     Empty;
    bool     Valid;       // holds a state of the inserted cartridge
    bool     OtherGame;   // holds a state of another game
    char     Title[17];   // title of the state in Slot
    uint32_t SaveCount;
    int      SlotCount;
} SaveStateSlotInfo_t;

typedef void (*fnSaveStateInhibitSleep_t)(bool Inhibit);

void SaveState_Init(fnSaveStateInhibitSleep_t fnInhibitSleep);

// Queue a request (returns false if one is already queued or running)
bool SaveState_RequestSave(void);
bool SaveState_RequestLoad(void);

bool SaveState_IsBusy(void);
SaveStateResult_t SaveState_GetLastResult(void);
const char *SaveState_ResultText(SaveStateResult_t eResult);
void SaveState_GetSlotInfo(SaveStateSlotInfo_t *pInfo);
// Re-reads the inserted cartridge's id in the background (rate limited; call while a page shows slot info)
void SaveState_RefreshCart(void);
// Selects the next slot (wraps); ignored while busy
void SaveState_SelectNextSlot(void);
int  SaveState_GetSelectedSlot(void);

// Hotkey event from the FPGA (StatusExtended byte 3): 1 = save, 2 = load
void SaveState_OnHotkey(uint8_t Event);

// Console commands: ss_save, ss_load, ss_info, ss_peek, ss_erase
void SaveState_RegisterCommands(void);
