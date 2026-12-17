#include "ss_flash.h"

#include "esp_log.h"
#include "esp_partition.h"
#include "esp_rom_crc.h"

#include <stdbool.h>
#include <stddef.h>
#include <string.h>

enum {
    kSectorBytes  = 0x1000,
    kPartSubtype  = 0x40,
};

static const char *TAG = "SSFlash";
static const esp_partition_t *_pPart;
static int _SlotCount;

esp_err_t SSFlash_Init(void)
{
    _pPart = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, (esp_partition_subtype_t)kPartSubtype, "savestate");
    if (_pPart == NULL)
    {
        ESP_LOGE(TAG, "partition 'savestate' not found (flash the new partition table)");
        return ESP_ERR_NOT_FOUND;
    }
    _SlotCount = (int)(_pPart->size / kSSFlash_SlotBytes);
    if (_SlotCount > kSSFlash_SlotCount)
    {
        _SlotCount = kSSFlash_SlotCount;
    }
    if (_SlotCount < kSSFlash_SlotCount)
    {
        ESP_LOGW(TAG, "partition 'savestate' holds %d slot(s), flash the new partition table", _SlotCount);
    }
    return (_SlotCount > 0) ? ESP_OK : ESP_ERR_INVALID_SIZE;
}

int SSFlash_SlotCount(void)
{
    return (_pPart == NULL) ? 0 : _SlotCount;
}

uint32_t SSFlash_MaxImageLen(void)
{
    return (_pPart == NULL) ? 0 : (kSSFlash_SlotBytes - kSSFlash_ImageOffset);
}

static bool SlotOk(int Slot)
{
    return _pPart != NULL && Slot >= 0 && Slot < _SlotCount;
}

static uint32_t SlotBase(int Slot)
{
    return (uint32_t)Slot * kSSFlash_SlotBytes;
}

static uint32_t Crc(const SSFlashHeader_t *pHdr, size_t Len)
{
    return esp_rom_crc32_le(0, (const uint8_t *)pHdr, Len);
}

esp_err_t SSFlash_ReadHeader(int Slot, SSFlashHeader_t *pHdr)
{
    if (!SlotOk(Slot))
    {
        return ESP_ERR_INVALID_STATE;
    }
    esp_err_t err = esp_partition_read(_pPart, SlotBase(Slot), pHdr, sizeof(*pHdr));
    if (err != ESP_OK)
    {
        return err;
    }
    if (pHdr->magic != kSSFlash_Magic)
    {
        return ESP_ERR_NOT_FOUND;
    }

    bool Ok;
    if (pHdr->hdr_version == 1)
    {
        // version 1 ends with hdr_crc where version 2 has save_stamp
        Ok = (pHdr->save_stamp == Crc(pHdr, offsetof(SSFlashHeader_t, save_stamp)));
        pHdr->save_stamp = 0;
    }
    else
    {
        Ok = (pHdr->hdr_version == kSSFlash_HdrVersion) &&
             (pHdr->hdr_crc == Crc(pHdr, offsetof(SSFlashHeader_t, hdr_crc)));
    }
    if (!Ok || pHdr->image_len > SSFlash_MaxImageLen())
    {
        return ESP_ERR_NOT_FOUND;
    }
    return ESP_OK;
}

esp_err_t SSFlash_Begin(int Slot, uint32_t ImageLen)
{
    if (!SlotOk(Slot))
    {
        return ESP_ERR_INVALID_STATE;
    }
    if (ImageLen > SSFlash_MaxImageLen())
    {
        return ESP_ERR_INVALID_SIZE;
    }
    esp_err_t err = esp_partition_erase_range(_pPart, SlotBase(Slot), kSectorBytes);
    if (err != ESP_OK)
    {
        return err;
    }
    const uint32_t EraseLen = (ImageLen + kSectorBytes - 1) & ~(uint32_t)(kSectorBytes - 1);
    return esp_partition_erase_range(_pPart, SlotBase(Slot) + kSSFlash_ImageOffset, EraseLen);
}

esp_err_t SSFlash_WriteImage(int Slot, uint32_t Offset, const void *pData, uint32_t Len)
{
    if (!SlotOk(Slot) || Offset + Len > SSFlash_MaxImageLen())
    {
        return ESP_ERR_INVALID_ARG;
    }
    return esp_partition_write(_pPart, SlotBase(Slot) + kSSFlash_ImageOffset + Offset, pData, Len);
}

esp_err_t SSFlash_ReadImage(int Slot, uint32_t Offset, void *pData, uint32_t Len)
{
    if (!SlotOk(Slot) || Offset + Len > SSFlash_MaxImageLen())
    {
        return ESP_ERR_INVALID_ARG;
    }
    return esp_partition_read(_pPart, SlotBase(Slot) + kSSFlash_ImageOffset + Offset, pData, Len);
}

esp_err_t SSFlash_ImageCrc(int Slot, uint32_t ImageLen, uint32_t *pCrc)
{
    uint8_t buf[512];
    uint32_t crc = 0;
    for (uint32_t off = 0; off < ImageLen; off += sizeof(buf))
    {
        const uint32_t n = (ImageLen - off) < sizeof(buf) ? (ImageLen - off) : sizeof(buf);
        esp_err_t err = SSFlash_ReadImage(Slot, off, buf, n);
        if (err != ESP_OK)
        {
            return err;
        }
        crc = esp_rom_crc32_le(crc, buf, n);
    }
    *pCrc = crc;
    return ESP_OK;
}

esp_err_t SSFlash_Commit(int Slot, SSFlashHeader_t *pHdr)
{
    if (!SlotOk(Slot))
    {
        return ESP_ERR_INVALID_STATE;
    }
    pHdr->magic       = kSSFlash_Magic;
    pHdr->hdr_version = kSSFlash_HdrVersion;
    pHdr->hdr_crc     = Crc(pHdr, offsetof(SSFlashHeader_t, hdr_crc));
    esp_err_t err = esp_partition_write(_pPart, SlotBase(Slot), pHdr, sizeof(*pHdr));
    if (err != ESP_OK)
    {
        return err;
    }
    SSFlashHeader_t check;
    return SSFlash_ReadHeader(Slot, &check);
}

esp_err_t SSFlash_Erase(int Slot)
{
    if (!SlotOk(Slot))
    {
        return ESP_ERR_INVALID_STATE;
    }
    return esp_partition_erase_range(_pPart, SlotBase(Slot), kSectorBytes);
}
