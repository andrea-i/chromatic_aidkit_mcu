#include "custom_palette.h"

#include "style.h"
#include "tab_shared.h"
#include "lvgl.h"
#include "esp_log.h"

#include <stdio.h>

// Custom DMG palette editor: one 4-shade palette used for BG, OBJ0 and OBJ1.
//
// Layout (screen pixels; the tab image sits at 8,7 and is 143x106):
//   4 columns, one per shade (lightest -> darkest), each with a colour swatch
//   on top and R/G/B values (0-31) below. Up/Down move the cursor through
//   R -> G -> B of a shade, then on to the next shade. A = +1, B = -1.

enum {
    kNumChannels = 3,   // R, G, B
    kNumCells    = kCustomPal_NumShades * kNumChannels,
    kChannelMax  = 31,

    kColX_px     = 22,  // left edge of column 0
    kColPitch_px = 32,

    kSwatchY_px  = 43,
    kSwatchW_px  = 24,
    kSwatchH_px  = 13,

    kRowY_px     = 62,  // text top of the R row
    kRowPitch_px = 11,
    kTextX_px    = 4,   // text inset inside a column

    kCursorW_px  = 24,
    kCursorH_px  = 11,
    kCursorYOff_px = 2,

    kHintY_px    = 97,

    kColorSwatchBorder = 0x666666,
};

static const char* const kChannelNames[kNumChannels] = { "R", "G", "B" };

static const char* TAG = "CustomPal";

typedef struct CustomPalCtx {
    uint16_t Shades[kCustomPal_NumShades];
    uint8_t  Cursor;    // 0 .. kNumCells-1, shade-major
    bool     Dirty;

    lv_obj_t* pSwatch[kCustomPal_NumShades];
    lv_obj_t* pValue[kNumCells];
    lv_obj_t* pCursor;
    lv_obj_t* pHint;
} CustomPalCtx_t;

static CustomPalCtx_t _Ctx = {
    // Same as the settings defaults; overwritten by persist_storage_init()
    .Shades = { 0x7FFF, 0x5294, 0x294A, 0x0000 },
    .Dirty  = true,
};

static uint8_t GetChannel(const uint16_t Rgb555, const uint8_t Ch)
{
    return (uint8_t)((Rgb555 >> (5 * Ch)) & 0x1F);
}

static uint16_t SetChannel(const uint16_t Rgb555, const uint8_t Ch, const uint8_t Value)
{
    const uint16_t Mask = (uint16_t)(0x1F << (5 * Ch));
    return (uint16_t)((Rgb555 & ~Mask) | ((uint16_t)(Value & 0x1F) << (5 * Ch)));
}

uint16_t CustomPal_GetShade(const uint8_t Shade)
{
    if (Shade >= kCustomPal_NumShades)
    {
        return 0;
    }

    return _Ctx.Shades[Shade];
}

uint32_t CustomPal_ToRGB888(const uint16_t Rgb555)
{
    const uint32_t r = GetChannel(Rgb555, 0);
    const uint32_t g = GetChannel(Rgb555, 1);
    const uint32_t b = GetChannel(Rgb555, 2);

    return (((r << 3) | (r >> 2)) << 16) |
           (((g << 3) | (g >> 2)) << 8)  |
            ((b << 3) | (b >> 2));
}

static lv_coord_t CellX(const uint8_t Cell)
{
    return kColX_px + (Cell / kNumChannels) * kColPitch_px;
}

static lv_coord_t CellY(const uint8_t Cell)
{
    return kRowY_px + (Cell % kNumChannels) * kRowPitch_px;
}

OSD_Result_t CustomPal_Draw(void* arg)
{
    if (arg == NULL)
    {
        return kOSD_Result_Err_NullDataPtr;
    }

    const Tab_DrawCtx_t* pDrawCtx = (const Tab_DrawCtx_t*)arg;
    lv_obj_t* const pScreen = (lv_obj_t*)pDrawCtx->pScreen;

    if (pScreen == NULL)
    {
        return kOSD_Result_Err_NullDataPtr;
    }

    // Create on first draw after a transition
    for (uint8_t s = 0; s < kCustomPal_NumShades; s++)
    {
        if (_Ctx.pSwatch[s] == NULL)
        {
            _Ctx.pSwatch[s] = lv_obj_create(pScreen);
            lv_obj_remove_style_all(_Ctx.pSwatch[s]);
            lv_obj_set_size(_Ctx.pSwatch[s], kSwatchW_px, kSwatchH_px);
            lv_obj_set_pos(_Ctx.pSwatch[s], kColX_px + s * kColPitch_px, kSwatchY_px);
            lv_obj_set_style_bg_opa(_Ctx.pSwatch[s], LV_OPA_COVER, 0);
            lv_obj_set_style_border_width(_Ctx.pSwatch[s], 1, 0);
            lv_obj_set_style_border_color(_Ctx.pSwatch[s], lv_color_hex(kColorSwatchBorder), 0);
            _Ctx.Dirty = true;
        }
    }

    for (uint8_t c = 0; c < kNumCells; c++)
    {
        if (_Ctx.pValue[c] == NULL)
        {
            _Ctx.pValue[c] = lv_label_create(pScreen);
            lv_obj_add_style(_Ctx.pValue[c], OSD_GetStyleTextWhite(), 0);
            lv_obj_set_pos(_Ctx.pValue[c], CellX(c) + kTextX_px, CellY(c));
            _Ctx.Dirty = true;
        }
    }

    if (_Ctx.pCursor == NULL)
    {
        _Ctx.pCursor = lv_obj_create(pScreen);
        lv_obj_remove_style_all(_Ctx.pCursor);
        lv_obj_set_size(_Ctx.pCursor, kCursorW_px, kCursorH_px);
        lv_obj_set_style_bg_opa(_Ctx.pCursor, LV_OPA_0, 0);
        lv_obj_set_style_border_width(_Ctx.pCursor, 1, 0);
        lv_obj_set_style_border_color(_Ctx.pCursor, pDrawCtx->AccentColor, 0);
        _Ctx.Dirty = true;
    }

    if (_Ctx.pHint == NULL)
    {
        _Ctx.pHint = lv_label_create(pScreen);
        lv_obj_add_style(_Ctx.pHint, OSD_GetStyleTextGrey(), 0);
        lv_label_set_text_static(_Ctx.pHint, "B: -1      A: +1");
        lv_obj_update_layout(_Ctx.pHint);
        lv_obj_set_pos(_Ctx.pHint,
            kColX_px + (kCustomPal_NumShades * kColPitch_px - (kColPitch_px - kSwatchW_px)) / 2
                - (lv_coord_t)lv_obj_get_width(_Ctx.pHint) / 2,
            kHintY_px);
    }

    if (!_Ctx.Dirty)
    {
        return kOSD_Result_Ok;
    }

    for (uint8_t s = 0; s < kCustomPal_NumShades; s++)
    {
        lv_obj_set_style_bg_color(_Ctx.pSwatch[s], lv_color_hex(CustomPal_ToRGB888(_Ctx.Shades[s])), 0);
    }

    for (uint8_t c = 0; c < kNumCells; c++)
    {
        const uint8_t Shade = c / kNumChannels;
        const uint8_t Ch = c % kNumChannels;
        lv_label_set_text_fmt(_Ctx.pValue[c], "%s %2u", kChannelNames[Ch],
                              (unsigned)GetChannel(_Ctx.Shades[Shade], Ch));
    }

    lv_obj_set_pos(_Ctx.pCursor, CellX(_Ctx.Cursor), CellY(_Ctx.Cursor) - kCursorYOff_px);

    _Ctx.Dirty = false;

    return kOSD_Result_Ok;
}

OSD_Result_t CustomPal_OnButton(const Button_t Button, const ButtonState_t State, void* arg)
{
    (void)arg;

    if (State != kButtonState_Pressed)
    {
        return kOSD_Result_Ok;
    }

    const uint8_t Shade = _Ctx.Cursor / kNumChannels;
    const uint8_t Ch = _Ctx.Cursor % kNumChannels;
    const uint8_t Value = GetChannel(_Ctx.Shades[Shade], Ch);
    uint8_t NewValue = Value;

    switch (Button)
    {
        case kButton_Up:
            _Ctx.Cursor = (_Ctx.Cursor + kNumCells - 1) % kNumCells;
            _Ctx.Dirty = true;
            break;
        case kButton_Down:
            _Ctx.Cursor = (_Ctx.Cursor + 1) % kNumCells;
            _Ctx.Dirty = true;
            break;
        case kButton_A:
            if (Value < kChannelMax)
            {
                NewValue = Value + 1;
            }
            break;
        case kButton_B:
            if (Value > 0)
            {
                NewValue = Value - 1;
            }
            break;
        default:
            break;
    }

    if (NewValue != Value)
    {
        _Ctx.Shades[Shade] = SetChannel(_Ctx.Shades[Shade], Ch, NewValue);
        _Ctx.Dirty = true;

        const OSD_Result_t eResult = Settings_Update((SettingKey_t)(kSettingKey_CustomPal0 + Shade), _Ctx.Shades[Shade]);
        if (eResult != kOSD_Result_Ok)
        {
            ESP_LOGE(TAG, "Custom palette save failed: %d", eResult);
        }

        // Show the edit live: select the custom palette (not saved as the
        // default until A is pressed in the Palette tab) and push it to the FPGA
        Style_Update(kPalette_Custom);
    }

    return kOSD_Result_Ok;
}

OSD_Result_t CustomPal_OnTransition(void* arg)
{
    (void)arg;

    lv_obj_t** ToDelete[kCustomPal_NumShades + kNumCells + 2];
    size_t n = 0;

    for (uint8_t s = 0; s < kCustomPal_NumShades; s++)
    {
        ToDelete[n++] = &_Ctx.pSwatch[s];
    }
    for (uint8_t c = 0; c < kNumCells; c++)
    {
        ToDelete[n++] = &_Ctx.pValue[c];
    }
    ToDelete[n++] = &_Ctx.pCursor;
    ToDelete[n++] = &_Ctx.pHint;

    for (size_t i = 0; i < n; i++)
    {
        if (*ToDelete[i] != NULL)
        {
            lv_obj_del(*ToDelete[i]);
            *ToDelete[i] = NULL;
        }
    }

    _Ctx.Dirty = true;

    return kOSD_Result_Ok;
}

static OSD_Result_t ApplyShade(const uint8_t Shade, const SettingValue_t* pValue)
{
    if (pValue == NULL)
    {
        return kOSD_Result_Err_NullDataPtr;
    }

    if (pValue->eType != kSettingDataType_U16)
    {
        return kOSD_Result_Err_UnexpectedSettingDataType;
    }

    _Ctx.Shades[Shade] = pValue->U16 & 0x7FFF;
    _Ctx.Dirty = true;

    return kOSD_Result_Ok;
}

OSD_Result_t CustomPal_ApplyShade0(const SettingValue_t* pValue) { return ApplyShade(0, pValue); }
OSD_Result_t CustomPal_ApplyShade1(const SettingValue_t* pValue) { return ApplyShade(1, pValue); }
OSD_Result_t CustomPal_ApplyShade2(const SettingValue_t* pValue) { return ApplyShade(2, pValue); }
OSD_Result_t CustomPal_ApplyShade3(const SettingValue_t* pValue) { return ApplyShade(3, pValue); }
