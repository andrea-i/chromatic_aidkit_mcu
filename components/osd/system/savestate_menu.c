#include "savestate_menu.h"

#include "esp_timer.h"
#include "lvgl.h"
#include "osd_shared.h"
#include "savestate.h"

#include <stdbool.h>
#include <stdio.h>
#include <string.h>

enum {
    kTextX_px        = 77,
    kTextY_px        = 48,
    kTextGapY_px     = 2,
    kMaxTextWidth_px = 63,

    kConfirmTimeout_us = 4 * 1000 * 1000,
};

typedef enum Item {
    kItem_Save,
    kItem_Load,
} Item_t;

typedef struct SaveStateMenu {
    lv_obj_t *pLine1Obj;        // white: action / result
    lv_obj_t *pLine2Obj;        // grey: slot / hint
    char Line1[48];
    char Line2[48];
    bool ConfirmLoad;           // first A press on LOAD STATE seen
    int64_t ConfirmTime_us;
    bool ShowResult;            // show the result of a request started from this page
} SaveStateMenu_t;

static SaveStateMenu_t _Ctx;

static void SetText(lv_obj_t *pObj, char *pCache, size_t CacheLen, const char *pText)
{
    if (strncmp(pCache, pText, CacheLen) != 0)
    {
        strlcpy(pCache, pText, CacheLen);
        lv_label_set_text(pObj, pCache);
    }
}

static void EnsureObjects(lv_obj_t *pScreen)
{
    if (_Ctx.pLine1Obj == NULL)
    {
        _Ctx.pLine1Obj = lv_label_create(pScreen);
        lv_label_set_long_mode(_Ctx.pLine1Obj, LV_LABEL_LONG_WRAP);
        lv_obj_set_width(_Ctx.pLine1Obj, kMaxTextWidth_px);
        lv_obj_add_style(_Ctx.pLine1Obj, OSD_GetStyleTextWhite(), 0);
        lv_obj_set_pos(_Ctx.pLine1Obj, kTextX_px, kTextY_px);
        _Ctx.Line1[0] = '\0';
        lv_label_set_text(_Ctx.pLine1Obj, "");
    }
    if (_Ctx.pLine2Obj == NULL)
    {
        _Ctx.pLine2Obj = lv_label_create(pScreen);
        lv_label_set_long_mode(_Ctx.pLine2Obj, LV_LABEL_LONG_WRAP);
        lv_obj_set_width(_Ctx.pLine2Obj, kMaxTextWidth_px);
        lv_obj_add_style(_Ctx.pLine2Obj, OSD_GetStyleTextGrey(), 0);
        _Ctx.Line2[0] = '\0';
        lv_label_set_text(_Ctx.pLine2Obj, "");
    }
}

static OSD_Result_t Draw(void *arg, Item_t eItem)
{
    if (arg == NULL)
    {
        return kOSD_Result_Err_NullDataPtr;
    }
    lv_obj_t *const pScreen = (lv_obj_t *const) arg;
    EnsureObjects(pScreen);

    SaveStateSlotInfo_t Slot;
    SaveState_GetSlotInfo(&Slot);
    const SaveStateResult_t eResult = SaveState_GetLastResult();

    if (_Ctx.ConfirmLoad && (esp_timer_get_time() - _Ctx.ConfirmTime_us) > kConfirmTimeout_us)
    {
        _Ctx.ConfirmLoad = false;
    }

    const char *pLine1;
    char Line2[48];

    if (SaveState_IsBusy() || (_Ctx.ShowResult && eResult != kSSResult_None))
    {
        pLine1 = SaveState_ResultText(eResult);
    }
    else if (eItem == kItem_Save)
    {
        pLine1 = "A: SAVE";
    }
    else if (!Slot.Valid)
    {
        pLine1 = "NO STATE";
    }
    else
    {
        pLine1 = _Ctx.ConfirmLoad ? "A AGAIN TO LOAD" : "A: LOAD";
    }

    if (eItem == kItem_Load && _Ctx.ConfirmLoad && !SaveState_IsBusy())
    {
        snprintf(Line2, sizeof(Line2), "REPLACES CART SAVE");
    }
    else if (Slot.Valid)
    {
        snprintf(Line2, sizeof(Line2), "%s", Slot.Title[0] ? Slot.Title : "(NO TITLE)");
    }
    else
    {
        snprintf(Line2, sizeof(Line2), "SLOT EMPTY");
    }

    SetText(_Ctx.pLine1Obj, _Ctx.Line1, sizeof(_Ctx.Line1), pLine1);
    lv_obj_update_layout(_Ctx.pLine1Obj);
    const int32_t h = (int32_t)lv_obj_get_height(_Ctx.pLine1Obj);
    lv_obj_set_pos(_Ctx.pLine2Obj, kTextX_px, kTextY_px + h + kTextGapY_px);
    SetText(_Ctx.pLine2Obj, _Ctx.Line2, sizeof(_Ctx.Line2), Line2);

    lv_obj_move_foreground(_Ctx.pLine1Obj);
    lv_obj_move_foreground(_Ctx.pLine2Obj);
    return kOSD_Result_Ok;
}

OSD_Result_t SaveStateMenu_DrawSave(void *arg)
{
    return Draw(arg, kItem_Save);
}

OSD_Result_t SaveStateMenu_DrawLoad(void *arg)
{
    return Draw(arg, kItem_Load);
}

OSD_Result_t SaveStateMenu_OnButtonSave(const Button_t Button, const ButtonState_t State, void *arg)
{
    (void)arg;
    if (Button == kButton_A && State == kButtonState_Pressed && !SaveState_IsBusy())
    {
        _Ctx.ShowResult = SaveState_RequestSave();
    }
    return kOSD_Result_Ok;
}

OSD_Result_t SaveStateMenu_OnButtonLoad(const Button_t Button, const ButtonState_t State, void *arg)
{
    (void)arg;
    if (State != kButtonState_Pressed || SaveState_IsBusy())
    {
        return kOSD_Result_Ok;
    }

    SaveStateSlotInfo_t Slot;
    SaveState_GetSlotInfo(&Slot);

    if (Button == kButton_A && Slot.Valid)
    {
        if (!_Ctx.ConfirmLoad)
        {
            // loading also rewrites the cartridge's battery RAM: ask twice
            _Ctx.ConfirmLoad = true;
            _Ctx.ConfirmTime_us = esp_timer_get_time();
            _Ctx.ShowResult = false;
        }
        else
        {
            _Ctx.ConfirmLoad = false;
            _Ctx.ShowResult = SaveState_RequestLoad();
        }
    }
    else if (Button == kButton_B)
    {
        _Ctx.ConfirmLoad = false;
    }
    return kOSD_Result_Ok;
}

OSD_Result_t SaveStateMenu_OnTransition(void *arg)
{
    (void)arg;

    lv_obj_t **ToDelete[] = {
        &_Ctx.pLine1Obj,
        &_Ctx.pLine2Obj,
    };
    for (size_t i = 0; i < ARRAY_SIZE(ToDelete); i++)
    {
        if (*ToDelete[i] != NULL)
        {
            lv_obj_del(*ToDelete[i]);
            *(ToDelete[i]) = NULL;
        }
    }

    _Ctx.ConfirmLoad = false;
    _Ctx.ShowResult = false;
    return kOSD_Result_Ok;
}
