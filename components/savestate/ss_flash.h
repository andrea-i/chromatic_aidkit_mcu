#pragma once

// Save state slots in the "savestate" data partition (internal flash).
// The partition holds kSSFlash_SlotCount slots of kSSFlash_SlotBytes each:
//
//   +0x0000  header sector (SSFlashHeader_t), written last
//   +0x1000  image: PSRAM staging copy (core state 0xC800 bytes + cartridge RAM)
//
// A save erases the header first, so an interrupted save leaves an empty slot.
// Slot 0 is at the old single-slot location, so a version 1 slot stays valid.

#include "esp_err.h"

#include <stdint.h>

enum {
    kSSFlash_Magic       = 0x31535343,   // "CSS1"
    kSSFlash_HdrVersion  = 2,            // 2 adds save_stamp (version 1 is still read)
    kSSFlash_ImageOffset = 0x1000,
    kSSFlash_SlotBytes   = 0x40000,
    kSSFlash_SlotCount   = 3,
};

typedef struct __attribute__((packed)) SSFlashHeader {
    uint32_t magic;
    uint16_t hdr_version;
    uint8_t  format_ver;      // FPGA save state format
    uint8_t  fpga_major;
    uint8_t  fpga_minor;
    uint8_t  reserved0[3];
    uint32_t image_len;       // bytes at kSSFlash_ImageOffset
    uint32_t core_len;
    uint32_t cram_len;
    uint32_t image_crc;       // CRC-32 (esp_rom_crc32_le) of the image
    uint32_t save_count;      // saves into this slot (same game)
    uint8_t  game_id[24];
    uint32_t save_stamp;      // global save order across slots (0 for version 1)
    uint32_t hdr_crc;         // CRC-32 of all preceding bytes
} SSFlashHeader_t;

esp_err_t SSFlash_Init(void);
// Number of usable slots (fewer than kSSFlash_SlotCount with an old partition table)
int       SSFlash_SlotCount(void);
uint32_t  SSFlash_MaxImageLen(void);

// ESP_OK if a valid header is present
esp_err_t SSFlash_ReadHeader(int Slot, SSFlashHeader_t *pHdr);

// Invalidates the slot and erases room for ImageLen bytes
esp_err_t SSFlash_Begin(int Slot, uint32_t ImageLen);
esp_err_t SSFlash_WriteImage(int Slot, uint32_t Offset, const void *pData, uint32_t Len);
esp_err_t SSFlash_ReadImage(int Slot, uint32_t Offset, void *pData, uint32_t Len);
// CRC of ImageLen image bytes as stored
esp_err_t SSFlash_ImageCrc(int Slot, uint32_t ImageLen, uint32_t *pCrc);
// Fills magic/hdr_version/hdr_crc and writes the header (makes the slot valid)
esp_err_t SSFlash_Commit(int Slot, SSFlashHeader_t *pHdr);
esp_err_t SSFlash_Erase(int Slot);
