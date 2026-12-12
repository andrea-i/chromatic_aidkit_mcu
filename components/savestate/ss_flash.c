#include "ss_flash.h"

#include "esp_log.h"
#include "esp_partition.h"
#include "esp_rom_crc.h"

#include <stddef.h>
#include <string.h>

enum {
    kSectorBytes  = 0x1000,
    kPartSubtype  = 0x40,
};

static const char *TAG = "SSFlash";
static const esp_partition_t *_pPart;

esp_err_t SSFlash_Init(void)
{
    _pPart = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, (esp_partition_subtype_t)kPartSubtype, "savestate");
    if (_pPart == NULL)
    {
        ESP_LOGE(TAG, "partition 'savestate' not found (flash the new partition table)");
        return ESP_ERR_NOT_FOUND;
    }
    return ESP_OK;
}

uint32_t SSFlash_MaxImageLen(void)
{
    return (_pPart == NULL) ? 0 : (_pPart->size - kSSFlash_ImageOffset);
}

static uint32_t HeaderCrc(const SSFlashHeader_t *pHdr)
{
    return esp_rom_crc32_le(0, (const uint8_t *)pHdr, offsetof(SSFlashHeader_t, hdr_crc));
}

esp_err_t SSFlash_ReadHeader(SSFlashHeader_t *pHdr)
{
    if (_pPart == NULL)
    {
        return ESP_ERR_INVALID_STATE;
    }
    esp_err_t err = esp_partition_read(_pPart, 0, pHdr, sizeof(*pHdr));
    if (err != ESP_OK)
    {
        return err;
    }
    if (pHdr->magic != kSSFlash_Magic || pHdr->hdr_version != kSSFlash_HdrVersion ||
        pHdr->hdr_crc != HeaderCrc(pHdr) || pHdr->image_len > SSFlash_MaxImageLen())
    {
        return ESP_ERR_NOT_FOUND;
    }
    return ESP_OK;
}

esp_err_t SSFlash_Begin(uint32_t ImageLen)
{
    if (_pPart == NULL)
    {
        return ESP_ERR_INVALID_STATE;
    }
    if (ImageLen > SSFlash_MaxImageLen())
    {
        return ESP_ERR_INVALID_SIZE;
    }
    esp_err_t err = esp_partition_erase_range(_pPart, 0, kSectorBytes);
    if (err != ESP_OK)
    {
        return err;
    }
    const uint32_t EraseLen = (ImageLen + kSectorBytes - 1) & ~(uint32_t)(kSectorBytes - 1);
    return esp_partition_erase_range(_pPart, kSSFlash_ImageOffset, EraseLen);
}

esp_err_t SSFlash_WriteImage(uint32_t Offset, const void *pData, uint32_t Len)
{
    if (_pPart == NULL || Offset + Len > SSFlash_MaxImageLen())
    {
        return ESP_ERR_INVALID_ARG;
    }
    return esp_partition_write(_pPart, kSSFlash_ImageOffset + Offset, pData, Len);
}

esp_err_t SSFlash_ReadImage(uint32_t Offset, void *pData, uint32_t Len)
{
    if (_pPart == NULL || Offset + Len > SSFlash_MaxImageLen())
    {
        return ESP_ERR_INVALID_ARG;
    }
    return esp_partition_read(_pPart, kSSFlash_ImageOffset + Offset, pData, Len);
}

esp_err_t SSFlash_ImageCrc(uint32_t ImageLen, uint32_t *pCrc)
{
    uint8_t buf[512];
    uint32_t crc = 0;
    for (uint32_t off = 0; off < ImageLen; off += sizeof(buf))
    {
        const uint32_t n = (ImageLen - off) < sizeof(buf) ? (ImageLen - off) : sizeof(buf);
        esp_err_t err = SSFlash_ReadImage(off, buf, n);
        if (err != ESP_OK)
        {
            return err;
        }
        crc = esp_rom_crc32_le(crc, buf, n);
    }
    *pCrc = crc;
    return ESP_OK;
}

esp_err_t SSFlash_Commit(SSFlashHeader_t *pHdr)
{
    if (_pPart == NULL)
    {
        return ESP_ERR_INVALID_STATE;
    }
    pHdr->magic       = kSSFlash_Magic;
    pHdr->hdr_version = kSSFlash_HdrVersion;
    pHdr->hdr_crc     = HeaderCrc(pHdr);
    esp_err_t err = esp_partition_write(_pPart, 0, pHdr, sizeof(*pHdr));
    if (err != ESP_OK)
    {
        return err;
    }
    SSFlashHeader_t check;
    return SSFlash_ReadHeader(&check);
}

esp_err_t SSFlash_Erase(void)
{
    if (_pPart == NULL)
    {
        return ESP_ERR_INVALID_STATE;
    }
    return esp_partition_erase_range(_pPart, 0, kSectorBytes);
}
