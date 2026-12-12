#pragma once

// SPI link to the FPGA save state staging buffer (FPGA: ss_spi_link.v).
// Uses the spare "I2S" pins: SCK GPIO25, CS GPIO26, MOSI GPIO27, MISO GPIO33.

#include "esp_err.h"

#include <stdbool.h>
#include <stdint.h>

enum {
    kSSLink_ChunkBytes = 1024,
    kSSLink_InfoBytes  = 40,
    kSSLink_StageBase  = 0x400000,   // PSRAM staging area (byte address)
};

typedef enum SSLinkOp {
    kSSLinkOp_Save   = 1,
    kSSLinkOp_Load   = 2,
    kSSLinkOp_Clear  = 3,
    kSSLinkOp_Notify = 4,
} SSLinkOp_t;

typedef enum SSOverlay {
    kSSOverlay_Off   = 0,
    kSSOverlay_Ok    = 1,
    kSSOverlay_Error = 2,
    kSSOverlay_Busy  = 3,
} SSOverlay_t;

// Decoded INFO block (see emu_system_top.v)
typedef struct SSLinkInfo {
    uint8_t  link_status;   // {busy, err, done_count[5:0]}
    uint8_t  state;         // FPGA save state controller state (ST_*)
    uint8_t  err;
    uint8_t  seq;
    uint8_t  flags;         // bit0 hdr_valid, bit1 cart_ready, bit2 mapper_ok, bit3 hold, bit4 booting
    uint8_t  fpga_major;
    uint8_t  fpga_minor;
    uint8_t  format_ver;
    uint8_t  game_id[24];   // mapper class, 0x147-0x149, 0x14D-0x14F, 0x143, title 0x134-0x143
    uint32_t cram_len;
    uint32_t core_len;
} SSLinkInfo_t;

enum {
    kSSInfoFlag_HdrValid  = (1 << 0),
    kSSInfoFlag_CartReady = (1 << 1),
    kSSInfoFlag_MapperOk  = (1 << 2),
    kSSInfoFlag_Hold      = (1 << 3),
    kSSInfoFlag_Booting   = (1 << 4),
};

esp_err_t SSLink_Init(void);

// Reads INFO until two consecutive reads agree. ESP_ERR_NOT_SUPPORTED if the
// FPGA does not answer (older FPGA build without the link).
esp_err_t SSLink_ReadInfo(SSLinkInfo_t *pInfo);

// Copies 1 KB of PSRAM at Addr (1 KB aligned) into pBuf (verified by a second read).
esp_err_t SSLink_ReadChunk(uint32_t Addr, uint8_t *pBuf);

// Writes 1 KB to PSRAM at Addr (>= kSSLink_StageBase, 1 KB aligned) and verifies it.
esp_err_t SSLink_WriteChunk(uint32_t Addr, const uint8_t *pBuf);

// Sends a save state command {op, seq, arg} to the FPGA controller.
esp_err_t SSLink_Command(SSLinkOp_t Op, uint8_t Seq, uint8_t Arg);
