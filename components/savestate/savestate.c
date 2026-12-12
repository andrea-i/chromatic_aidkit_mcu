#include "savestate.h"

#include "ss_flash.h"
#include "ss_link.h"

#include "esp_console.h"
#include "esp_log.h"
#include "esp_rom_crc.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    kTaskStackDepth = 6 * 1024,
    kTaskPriority   = configMAX_PRIORITIES - 12,   // below the FPGA Rx/Tx tasks

    kFormatVersion  = 1,          // must match SS_FORMAT_VERSION in emu_system_top.v
    kCoreRegion     = 0xC800,     // core state region at the start of the staging area

    kPoll_ms        = 10,
    kOpTimeout_ms   = 10000,
};

// FPGA controller states / errors (ss_ctrl.v)
enum {
    kFpgaState_Idle    = 0,
    kFpgaState_Saving  = 1,
    kFpgaState_Saved   = 2,
    kFpgaState_Loading = 3,
    kFpgaState_Loaded  = 4,
    kFpgaState_Error   = 7,

    kFpgaErr_NoCart      = 1,
    kFpgaErr_NoHeader    = 2,
    kFpgaErr_Unsupported = 3,
};

typedef enum Request {
    kRequest_Save,
    kRequest_Load,
} Request_t;

static const char *TAG = "SaveState";
static QueueHandle_t _Queue;
static volatile bool _Busy;
static volatile SaveStateResult_t _Result = kSSResult_None;
static fnSaveStateInhibitSleep_t _fnInhibitSleep;
static SaveStateSlotInfo_t _Slot;
static portMUX_TYPE _SlotLock = portMUX_INITIALIZER_UNLOCKED;
static uint8_t _Seq;
static uint8_t _Chunk[kSSLink_ChunkBytes];
static bool _FlashOk;
static bool _LinkOk;

static void Task(void *arg);
static SaveStateResult_t DoSave(void);
static SaveStateResult_t DoLoad(void);
static void RefreshSlotInfo(void);

void SaveState_Init(fnSaveStateInhibitSleep_t fnInhibitSleep)
{
    _fnInhibitSleep = fnInhibitSleep;
    _FlashOk = (SSFlash_Init() == ESP_OK);
    _LinkOk  = (SSLink_Init() == ESP_OK);
    RefreshSlotInfo();

    _Queue = xQueueCreate(1, sizeof(Request_t));
    xTaskCreate(Task, "savestate", kTaskStackDepth, NULL, kTaskPriority, NULL);
}

static bool Request(Request_t Req)
{
    if (_Queue == NULL)
    {
        return false;
    }

    // UI and FPGA Rx tasks may both request: claim the slot atomically
    bool Claimed = false;
    taskENTER_CRITICAL(&_SlotLock);
    if (!_Busy)
    {
        _Busy = true;
        Claimed = true;
    }
    taskEXIT_CRITICAL(&_SlotLock);
    if (!Claimed)
    {
        return false;
    }

    _Result = (Req == kRequest_Save) ? kSSResult_Saving : kSSResult_Loading;
    if (xQueueSend(_Queue, &Req, 0) != pdTRUE)
    {
        _Result = kSSResult_ErrBusy;
        _Busy = false;
        return false;
    }
    return true;
}

bool SaveState_RequestSave(void) { return Request(kRequest_Save); }
bool SaveState_RequestLoad(void) { return Request(kRequest_Load); }
bool SaveState_IsBusy(void) { return _Busy; }
SaveStateResult_t SaveState_GetLastResult(void) { return _Result; }

void SaveState_OnHotkey(uint8_t Event)
{
    if (Event == 1)
    {
        (void) SaveState_RequestSave();
    }
    else if (Event == 2)
    {
        (void) SaveState_RequestLoad();
    }
}

const char *SaveState_ResultText(SaveStateResult_t eResult)
{
    switch (eResult)
    {
        case kSSResult_Saving:             return "SAVING...";
        case kSSResult_Loading:            return "LOADING...";
        case kSSResult_Saved:              return "SAVED";
        case kSSResult_Loaded:             return "LOADED";
        case kSSResult_ErrNoFpgaSupport:   return "UPDATE FPGA";
        case kSSResult_ErrNoCart:          return "NO CART";
        case kSSResult_ErrUnsupportedCart: return "UNSUPPORTED CART";
        case kSSResult_ErrWrongGame:       return "WRONG GAME";
        case kSSResult_ErrNoState:         return "NO STATE";
        case kSSResult_ErrIncompatible:    return "OLD STATE";
        case kSSResult_ErrCorrupt:         return "CRC ERROR";
        case kSSResult_ErrFlash:           return "FLASH ERROR";
        case kSSResult_ErrLink:            return "LINK ERROR";
        case kSSResult_ErrFpga:            return "FAILED";
        case kSSResult_ErrBusy:            return "BUSY";
        default:                           return "";
    }
}

void SaveState_GetSlotInfo(SaveStateSlotInfo_t *pInfo)
{
    taskENTER_CRITICAL(&_SlotLock);
    *pInfo = _Slot;
    taskEXIT_CRITICAL(&_SlotLock);
}

static void TitleFromGameId(const uint8_t *pGameId, char *pTitle)
{
    // game id bytes 8..23: cartridge header 0x134-0x143
    size_t n = 0;
    for (size_t i = 0; i < 15; i++)
    {
        const uint8_t c = pGameId[8 + i];
        if (c < 0x20 || c > 0x7E)
        {
            break;
        }
        pTitle[n++] = (char)c;
    }
    while (n > 0 && pTitle[n - 1] == ' ')
    {
        n--;
    }
    pTitle[n] = '\0';
}

static void RefreshSlotInfo(void)
{
    SaveStateSlotInfo_t Info = {0};
    SSFlashHeader_t Hdr;
    if (_FlashOk && SSFlash_ReadHeader(&Hdr) == ESP_OK)
    {
        Info.Valid = true;
        Info.SaveCount = Hdr.save_count;
        TitleFromGameId(Hdr.game_id, Info.Title);
    }
    taskENTER_CRITICAL(&_SlotLock);
    _Slot = Info;
    taskEXIT_CRITICAL(&_SlotLock);
}

static void Task(void *arg)
{
    (void)arg;
    Request_t Req;

    while (1)
    {
        if (xQueueReceive(_Queue, &Req, portMAX_DELAY) != pdTRUE)
        {
            continue;
        }
        if (_fnInhibitSleep)
        {
            _fnInhibitSleep(true);
        }

        const SaveStateResult_t r = (Req == kRequest_Save) ? DoSave() : DoLoad();
        ESP_LOGI(TAG, "%s: %s", (Req == kRequest_Save) ? "save" : "load", SaveState_ResultText(r));
        _Result = r;
        RefreshSlotInfo();

        if (_fnInhibitSleep)
        {
            _fnInhibitSleep(false);
        }
        _Busy = false;
    }
}

// ---------------------------------------------------------------------------- FPGA

static uint8_t NextSeq(uint8_t Current)
{
    do {
        _Seq++;
    } while (_Seq == 0 || _Seq == Current);
    return _Seq;
}

static SaveStateResult_t CheckFpga(SSLinkInfo_t *pInfo)
{
    if (!_LinkOk)
    {
        return kSSResult_ErrLink;
    }
    const esp_err_t err = SSLink_ReadInfo(pInfo);
    if (err == ESP_ERR_NOT_SUPPORTED)
    {
        return kSSResult_ErrNoFpgaSupport;
    }
    if (err != ESP_OK)
    {
        return kSSResult_ErrLink;
    }
    if (pInfo->format_ver != kFormatVersion || pInfo->core_len > kCoreRegion)
    {
        return kSSResult_ErrNoFpgaSupport;
    }
    if (!(pInfo->flags & kSSInfoFlag_CartReady) || !(pInfo->flags & kSSInfoFlag_HdrValid) ||
        (pInfo->flags & kSSInfoFlag_Booting))
    {
        return kSSResult_ErrNoCart;
    }
    if (!(pInfo->flags & kSSInfoFlag_MapperOk))
    {
        return kSSResult_ErrUnsupportedCart;
    }
    if (pInfo->state == kFpgaState_Saving || pInfo->state == kFpgaState_Loading)
    {
        return kSSResult_ErrBusy;
    }
    return kSSResult_None;
}

static void Notify(SSOverlay_t Overlay, uint8_t CurrentSeq)
{
    if (SSLink_Command(kSSLinkOp_Notify, NextSeq(CurrentSeq), (uint8_t)Overlay) != ESP_OK)
    {
        ESP_LOGW(TAG, "notify failed");
    }
}

// Sends Op and waits for the FPGA to report WantState (or an error)
static SaveStateResult_t RunFpgaOp(SSLinkOp_t Op, uint8_t WantState, SSLinkInfo_t *pInfo)
{
    const uint8_t Seq = NextSeq(pInfo->seq);
    if (SSLink_Command(Op, Seq, 0) != ESP_OK)
    {
        return kSSResult_ErrLink;
    }

    for (int t = 0; t < kOpTimeout_ms; t += kPoll_ms)
    {
        vTaskDelay(pdMS_TO_TICKS(kPoll_ms));
        if (SSLink_ReadInfo(pInfo) != ESP_OK || pInfo->seq != Seq)
        {
            continue;
        }
        if (pInfo->state == WantState)
        {
            return kSSResult_None;
        }
        if (pInfo->state == kFpgaState_Error)
        {
            ESP_LOGE(TAG, "FPGA error %u", pInfo->err);
            switch (pInfo->err)
            {
                case kFpgaErr_NoCart:
                case kFpgaErr_NoHeader:    return kSSResult_ErrNoCart;
                case kFpgaErr_Unsupported: return kSSResult_ErrUnsupportedCart;
                default:                   return kSSResult_ErrFpga;
            }
        }
    }
    ESP_LOGE(TAG, "FPGA operation timeout (state %u)", pInfo->state);
    return kSSResult_ErrFpga;
}

static SaveStateResult_t DoSave(void)
{
    SSLinkInfo_t Info;
    SaveStateResult_t r = CheckFpga(&Info);
    if (r != kSSResult_None)
    {
        if (r != kSSResult_ErrNoFpgaSupport && r != kSSResult_ErrLink)
        {
            Notify(kSSOverlay_Error, Info.seq);
        }
        return r;
    }

    const uint32_t ImageLen = kCoreRegion + Info.cram_len;
    if (!_FlashOk || ImageLen > SSFlash_MaxImageLen())
    {
        Notify(kSSOverlay_Error, Info.seq);
        return kSSResult_ErrFlash;
    }

    // capture: the game is frozen only while the FPGA copies into PSRAM
    if ((r = RunFpgaOp(kSSLinkOp_Save, kFpgaState_Saved, &Info)) != kSSResult_None)
    {
        Notify(kSSOverlay_Error, Info.seq);
        return r;
    }

    SSFlashHeader_t Hdr = {0}, Old;
    const uint32_t SaveCount = (SSFlash_ReadHeader(&Old) == ESP_OK) ? Old.save_count : 0;

    // copy the staging area to flash (the game is running again)
    if (SSFlash_Begin(ImageLen) != ESP_OK)
    {
        Notify(kSSOverlay_Error, Info.seq);
        return kSSResult_ErrFlash;
    }

    uint32_t Crc = 0;
    for (uint32_t Off = 0; Off < ImageLen; Off += kSSLink_ChunkBytes)
    {
        const uint32_t n = (ImageLen - Off) < kSSLink_ChunkBytes ? (ImageLen - Off) : kSSLink_ChunkBytes;
        if (SSLink_ReadChunk(kSSLink_StageBase + Off, _Chunk) != ESP_OK)
        {
            Notify(kSSOverlay_Error, Info.seq);
            return kSSResult_ErrLink;
        }
        Crc = esp_rom_crc32_le(Crc, _Chunk, n);
        if (SSFlash_WriteImage(Off, _Chunk, n) != ESP_OK)
        {
            Notify(kSSOverlay_Error, Info.seq);
            return kSSResult_ErrFlash;
        }
    }

    uint32_t Stored = 0;
    if (SSFlash_ImageCrc(ImageLen, &Stored) != ESP_OK || Stored != Crc)
    {
        ESP_LOGE(TAG, "flash verify failed");
        Notify(kSSOverlay_Error, Info.seq);
        return kSSResult_ErrFlash;
    }

    Hdr.format_ver = Info.format_ver;
    Hdr.fpga_major = Info.fpga_major;
    Hdr.fpga_minor = Info.fpga_minor;
    Hdr.image_len  = ImageLen;
    Hdr.core_len   = Info.core_len;
    Hdr.cram_len   = Info.cram_len;
    Hdr.image_crc  = Crc;
    Hdr.save_count = SaveCount + 1;
    memcpy(Hdr.game_id, Info.game_id, sizeof(Hdr.game_id));
    if (SSFlash_Commit(&Hdr) != ESP_OK)
    {
        Notify(kSSOverlay_Error, Info.seq);
        return kSSResult_ErrFlash;
    }

    Notify(kSSOverlay_Ok, Info.seq);
    return kSSResult_Saved;
}

static SaveStateResult_t DoLoad(void)
{
    SSLinkInfo_t Info;
    SaveStateResult_t r = CheckFpga(&Info);
    if (r != kSSResult_None)
    {
        if (r != kSSResult_ErrNoFpgaSupport && r != kSSResult_ErrLink)
        {
            Notify(kSSOverlay_Error, Info.seq);
        }
        return r;
    }

    SSFlashHeader_t Hdr;
    if (!_FlashOk || SSFlash_ReadHeader(&Hdr) != ESP_OK)
    {
        r = kSSResult_ErrNoState;
    }
    else if (Hdr.format_ver != Info.format_ver || Hdr.core_len != Info.core_len ||
             Hdr.image_len != kCoreRegion + Hdr.cram_len)
    {
        r = kSSResult_ErrIncompatible;
    }
    else if (memcmp(Hdr.game_id, Info.game_id, sizeof(Hdr.game_id)) != 0 || Hdr.cram_len != Info.cram_len)
    {
        r = kSSResult_ErrWrongGame;
    }
    else
    {
        uint32_t Crc = 0;
        if (SSFlash_ImageCrc(Hdr.image_len, &Crc) != ESP_OK || Crc != Hdr.image_crc)
        {
            r = kSSResult_ErrCorrupt;
        }
    }
    if (r != kSSResult_None)
    {
        Notify(kSSOverlay_Error, Info.seq);
        return r;
    }

    Notify(kSSOverlay_Busy, Info.seq);

    // stage the image in PSRAM (the game keeps running)
    for (uint32_t Off = 0; Off < Hdr.image_len; Off += kSSLink_ChunkBytes)
    {
        const uint32_t n = (Hdr.image_len - Off) < kSSLink_ChunkBytes ? (Hdr.image_len - Off) : kSSLink_ChunkBytes;
        memset(_Chunk, 0, sizeof(_Chunk));
        if (SSFlash_ReadImage(Off, _Chunk, n) != ESP_OK)
        {
            Notify(kSSOverlay_Error, Info.seq);
            return kSSResult_ErrFlash;
        }
        if (SSLink_WriteChunk(kSSLink_StageBase + Off, _Chunk) != ESP_OK)
        {
            Notify(kSSOverlay_Error, Info.seq);
            return kSSResult_ErrLink;
        }
    }

    // re-check the cartridge right before applying
    if ((r = CheckFpga(&Info)) != kSSResult_None ||
        memcmp(Hdr.game_id, Info.game_id, sizeof(Hdr.game_id)) != 0)
    {
        Notify(kSSOverlay_Error, Info.seq);
        return (r != kSSResult_None) ? r : kSSResult_ErrWrongGame;
    }

    if ((r = RunFpgaOp(kSSLinkOp_Load, kFpgaState_Loaded, &Info)) != kSSResult_None)
    {
        Notify(kSSOverlay_Error, Info.seq);
        return r;
    }

    Notify(kSSOverlay_Ok, Info.seq);
    return kSSResult_Loaded;
}

// ---------------------------------------------------------------------------- console

static int WaitAndPrint(void)
{
    while (_Busy)
    {
        vTaskDelay(pdMS_TO_TICKS(20));
    }
    printf("%s\n", SaveState_ResultText(_Result));
    return (_Result == kSSResult_Saved || _Result == kSSResult_Loaded) ? 0 : 1;
}

static int CmdSave(int argc, char **argv)
{
    if (!SaveState_RequestSave())
    {
        printf("busy\n");
        return 1;
    }
    return WaitAndPrint();
}

static int CmdLoad(int argc, char **argv)
{
    if (!SaveState_RequestLoad())
    {
        printf("busy\n");
        return 1;
    }
    return WaitAndPrint();
}

static int CmdInfo(int argc, char **argv)
{
    SSLinkInfo_t Info;
    const esp_err_t err = _LinkOk ? SSLink_ReadInfo(&Info) : ESP_ERR_INVALID_STATE;
    if (err == ESP_OK)
    {
        char Title[17];
        TitleFromGameId(Info.game_id, Title);
        printf("fpga %u.%u format %u state %u err %u seq %u flags %02X link %02X\n",
               Info.fpga_major, Info.fpga_minor, Info.format_ver, Info.state, Info.err, Info.seq,
               Info.flags, Info.link_status);
        printf("cart '%s' mapper %u type %02X rom %02X ram %02X cram %lu core %lu\n", Title,
               Info.game_id[0], Info.game_id[1], Info.game_id[2], Info.game_id[3],
               (unsigned long)Info.cram_len, (unsigned long)Info.core_len);
    }
    else
    {
        printf("link: %s\n", esp_err_to_name(err));
    }

    SSFlashHeader_t Hdr;
    if (_FlashOk && SSFlash_ReadHeader(&Hdr) == ESP_OK)
    {
        char Title[17];
        TitleFromGameId(Hdr.game_id, Title);
        printf("slot: '%s' image %lu bytes crc %08lX saves %lu (fpga %u.%u)\n", Title,
               (unsigned long)Hdr.image_len, (unsigned long)Hdr.image_crc,
               (unsigned long)Hdr.save_count, Hdr.fpga_major, Hdr.fpga_minor);
    }
    else
    {
        printf("slot: empty\n");
    }
    printf("last result: %s\n", SaveState_ResultText(_Result));
    return 0;
}

static int CmdPeek(int argc, char **argv)
{
    if (argc < 2)
    {
        printf("usage: ss_peek <hex psram address>\n");
        return 1;
    }
    if (_Busy)
    {
        printf("busy\n");
        return 1;
    }
    const uint32_t Addr = strtoul(argv[1], NULL, 16);
    const uint32_t Base = Addr & ~(uint32_t)(kSSLink_ChunkBytes - 1);
    const esp_err_t err = SSLink_ReadChunk(Base, _Chunk);
    if (err != ESP_OK)
    {
        printf("read failed: %s\n", esp_err_to_name(err));
        return 1;
    }
    const uint32_t Off = (Addr - Base) & ~(uint32_t)15;
    for (uint32_t i = Off; i < Off + 128 && i < kSSLink_ChunkBytes; i += 16)
    {
        printf("%06lX:", (unsigned long)(Base + i));
        for (int j = 0; j < 16; j++)
        {
            printf(" %02X", _Chunk[i + j]);
        }
        printf("\n");
    }
    return 0;
}

static int CmdErase(int argc, char **argv)
{
    if (_Busy)
    {
        printf("busy\n");
        return 1;
    }
    const esp_err_t err = SSFlash_Erase();
    RefreshSlotInfo();
    printf("%s\n", esp_err_to_name(err));
    return err == ESP_OK ? 0 : 1;
}

void SaveState_RegisterCommands(void)
{
    const esp_console_cmd_t Cmds[] = {
        { .command = "ss_save",  .help = "Save state (single slot)",             .func = CmdSave },
        { .command = "ss_load",  .help = "Load the saved state",                 .func = CmdLoad },
        { .command = "ss_info",  .help = "Save state link / cartridge / slot info", .func = CmdInfo },
        { .command = "ss_peek",  .help = "Dump FPGA PSRAM: ss_peek <hex addr>",  .func = CmdPeek },
        { .command = "ss_erase", .help = "Erase the save state slot",           .func = CmdErase },
    };
    for (size_t i = 0; i < sizeof(Cmds) / sizeof(Cmds[0]); i++)
    {
        ESP_ERROR_CHECK(esp_console_cmd_register(&Cmds[i]));
    }
}
