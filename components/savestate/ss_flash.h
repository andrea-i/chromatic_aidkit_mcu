#pragma once

// Save state slot in the "savestate" data partition (internal flash).
//
//   0x0000  header sector (SSFlashHeader_t), written last
//   0x1000  image: PSRAM staging copy (core state 0xC800 bytes + cartridge RAM)
//
// A save erases the header first, so an interrupted save leaves an empty slot.

#include "esp_err.h"

#include <stdint.h>

enum {
    kSSFlash_Magic       = 0x31535343,   // "CSS1"
    kSSFlash_HdrVersion  = 1,
    kSSFlash_ImageOffset = 0x1000,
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
    uint32_t save_count;
    uint8_t  game_id[24];
    uint32_t hdr_crc;         // CRC-32 of all preceding bytes
} SSFlashHeader_t;

esp_err_t SSFlash_Init(void);
uint32_t  SSFlash_MaxImageLen(void);

// ESP_OK if a valid header is present
esp_err_t SSFlash_ReadHeader(SSFlashHeader_t *pHdr);

// Invalidates the slot and erases room for ImageLen bytes
esp_err_t SSFlash_Begin(uint32_t ImageLen);
esp_err_t SSFlash_WriteImage(uint32_t Offset, const void *pData, uint32_t Len);
esp_err_t SSFlash_ReadImage(uint32_t Offset, void *pData, uint32_t Len);
// CRC of ImageLen image bytes as stored
esp_err_t SSFlash_ImageCrc(uint32_t ImageLen, uint32_t *pCrc);
// Fills magic/hdr_version/hdr_crc and writes the header (makes the slot valid)
esp_err_t SSFlash_Commit(SSFlashHeader_t *pHdr);
esp_err_t SSFlash_Erase(void);
