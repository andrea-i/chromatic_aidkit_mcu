#include "ss_link.h"

#include "driver/spi_master.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include <string.h>

// Pins (main/board.h names them PIN_NUM_SS_*; duplicated here so the component
// does not depend on main)
#define SS_PIN_SCK   25
#define SS_PIN_CS    26
#define SS_PIN_MOSI  27
#define SS_PIN_MISO  33

enum {
    kCmd_Fetch = 0x01,
    kCmd_Read  = 0x02,
    kCmd_Write = 0x03,
    kCmd_Info  = 0x04,
    kCmd_SSCmd = 0x05,

    kClockHz       = 10 * 1000 * 1000,   // GPIO matrix pins: keep well below 20 MHz
    kDummyBits     = 8,
    kStatusBusy    = 0x80,
    kStatusErr     = 0x40,
    kStatusCntMask = 0x3F,

    kInfoMagicHead = 0xC5,
    kInfoMagicTail = 0x5C,

    kDoneTimeout_us = 100 * 1000,
    kRetries        = 3,
};

static const char *TAG = "SSLink";
static spi_device_handle_t _Dev;
static bool _Ready;
static uint8_t *_RxBuf;      // status + 1 KB, DMA capable
static uint8_t *_RxBuf2;
static uint8_t *_TxBuf;

static esp_err_t Xfer(uint8_t Cmd, uint32_t Addr, bool Dummy,
                      const void *pTx, size_t TxLen, void *pRx, size_t RxLen)
{
    spi_transaction_ext_t t = {
        .base = {
            .flags     = SPI_TRANS_VARIABLE_DUMMY,
            .cmd       = Cmd,
            .addr      = Addr & 0xFFFFFF,
            .length    = TxLen * 8,
            .rxlength  = RxLen * 8,
            .tx_buffer = pTx,
            .rx_buffer = pRx,
        },
        .dummy_bits = Dummy ? kDummyBits : 0,
    };
    return spi_device_polling_transmit(_Dev, (spi_transaction_t *)&t);
}

esp_err_t SSLink_Init(void)
{
    if (_Ready)
    {
        return ESP_OK;
    }

    const spi_bus_config_t BusCfg = {
        .mosi_io_num     = SS_PIN_MOSI,
        .miso_io_num     = SS_PIN_MISO,
        .sclk_io_num     = SS_PIN_SCK,
        .quadwp_io_num   = -1,
        .quadhd_io_num   = -1,
        .max_transfer_sz = kSSLink_ChunkBytes + 16,
    };
    const spi_device_interface_config_t DevCfg = {
        .command_bits     = 8,
        .address_bits     = 24,
        .dummy_bits       = 0,
        .mode             = 0,
        .clock_speed_hz   = kClockHz,
        .spics_io_num     = SS_PIN_CS,
        .queue_size       = 1,
        .flags            = SPI_DEVICE_HALFDUPLEX,
        .cs_ena_pretrans  = 2,
        .cs_ena_posttrans = 2,
    };

    esp_err_t err = spi_bus_initialize(SPI2_HOST, &BusCfg, SPI_DMA_CH_AUTO);
    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "bus init failed: %s", esp_err_to_name(err));
        return err;
    }
    if ((err = spi_bus_add_device(SPI2_HOST, &DevCfg, &_Dev)) != ESP_OK)
    {
        ESP_LOGE(TAG, "add device failed: %s", esp_err_to_name(err));
        return err;
    }

    // RX lengths rounded up to a multiple of 4 for DMA
    _RxBuf  = heap_caps_malloc(kSSLink_ChunkBytes + 8, MALLOC_CAP_DMA);
    _RxBuf2 = heap_caps_malloc(kSSLink_ChunkBytes + 8, MALLOC_CAP_DMA);
    _TxBuf  = heap_caps_malloc(kSSLink_ChunkBytes, MALLOC_CAP_DMA);
    if (!_RxBuf || !_RxBuf2 || !_TxBuf)
    {
        return ESP_ERR_NO_MEM;
    }

    _Ready = true;
    return ESP_OK;
}

// One status byte via READ (response byte 0). Two reads must agree because the
// byte crosses clock domains.
static esp_err_t ReadStatus(uint8_t *pStatus)
{
    uint8_t prev = 0;
    for (int i = 0; i < 8; i++)
    {
        spi_transaction_ext_t t = {
            .base = {
                .flags    = SPI_TRANS_VARIABLE_DUMMY | SPI_TRANS_USE_RXDATA,
                .cmd      = kCmd_Read,
                .addr     = 0,
                .rxlength = 8,
            },
            .dummy_bits = kDummyBits,
        };
        esp_err_t err = spi_device_polling_transmit(_Dev, (spi_transaction_t *)&t);
        if (err != ESP_OK)
        {
            return err;
        }
        if (i > 0 && t.base.rx_data[0] == prev)
        {
            *pStatus = prev;
            return ESP_OK;
        }
        prev = t.base.rx_data[0];
    }
    return ESP_ERR_INVALID_RESPONSE;
}

// Waits until the command issued after a status of `Before` has executed.
static esp_err_t WaitDone(uint8_t Before)
{
    const uint8_t Expected = (uint8_t)((Before + 1) & kStatusCntMask);
    const int64_t Start = esp_timer_get_time();
    int n = 0;

    while (1)
    {
        uint8_t s;
        esp_err_t err = ReadStatus(&s);
        if (err != ESP_OK)
        {
            return err;
        }
        if (!(s & kStatusBusy) && ((s & kStatusCntMask) == Expected))
        {
            return (s & kStatusErr) ? ESP_ERR_INVALID_ARG : ESP_OK;
        }
        if ((esp_timer_get_time() - Start) > kDoneTimeout_us)
        {
            ESP_LOGE(TAG, "timeout: status %02X, expected count %u", s, Expected);
            return ESP_ERR_TIMEOUT;
        }
        if ((++n & 15) == 0)
        {
            vTaskDelay(1);
        }
    }
}

static esp_err_t ExecCommand(uint8_t Cmd, uint32_t Addr, const void *pTx, size_t TxLen)
{
    uint8_t before;
    esp_err_t err = ReadStatus(&before);
    if (err != ESP_OK)
    {
        return err;
    }
    if (before & kStatusBusy)
    {
        return ESP_ERR_INVALID_STATE;
    }
    if ((err = Xfer(Cmd, Addr, false, pTx, TxLen, NULL, 0)) != ESP_OK)
    {
        return err;
    }
    return WaitDone(before);
}

esp_err_t SSLink_ReadInfo(SSLinkInfo_t *pInfo)
{
    if (!_Ready || pInfo == NULL)
    {
        return ESP_ERR_INVALID_STATE;
    }

    uint8_t a[kSSLink_InfoBytes + 4];
    uint8_t b[kSSLink_InfoBytes + 4];
    bool ok = false;

    for (int i = 0; i < 6 && !ok; i++)
    {
        esp_err_t err = Xfer(kCmd_Info, 0, true, NULL, 0, _RxBuf, kSSLink_InfoBytes);
        if (err != ESP_OK)
        {
            return err;
        }
        memcpy((i & 1) ? b : a, _RxBuf, kSSLink_InfoBytes);
        ok = (i > 0) && (memcmp(a, b, kSSLink_InfoBytes) == 0);
    }
    if (!ok)
    {
        return ESP_ERR_INVALID_RESPONSE;
    }
    if (a[0] != kInfoMagicHead || a[39] != kInfoMagicTail)
    {
        return ESP_ERR_NOT_SUPPORTED;
    }

    pInfo->link_status = a[1];
    pInfo->state       = a[2];
    pInfo->err         = a[3];
    pInfo->seq         = a[4];
    pInfo->flags       = a[5];
    pInfo->fpga_major  = a[6];
    pInfo->fpga_minor  = a[7];
    memcpy(pInfo->game_id, &a[8], sizeof(pInfo->game_id));
    pInfo->cram_len    = a[32] | (a[33] << 8) | ((uint32_t)a[34] << 16);
    pInfo->core_len    = a[35] | (a[36] << 8) | ((uint32_t)a[37] << 16);
    pInfo->format_ver  = a[38];
    return ESP_OK;
}

static esp_err_t ReadBuffer(uint8_t *pDst)
{
    esp_err_t err = Xfer(kCmd_Read, 0, true, NULL, 0, pDst, 1 + kSSLink_ChunkBytes);
    if (err != ESP_OK)
    {
        return err;
    }
    // byte 0 is the status: the buffer is only valid when the link is idle
    return (pDst[0] & kStatusBusy) ? ESP_ERR_INVALID_STATE : ESP_OK;
}

esp_err_t SSLink_ReadChunk(uint32_t Addr, uint8_t *pBuf)
{
    if (!_Ready)
    {
        return ESP_ERR_INVALID_STATE;
    }

    esp_err_t err = ESP_FAIL;
    for (int attempt = 0; attempt < kRetries; attempt++)
    {
        if ((err = ExecCommand(kCmd_Fetch, Addr, NULL, 0)) != ESP_OK)
        {
            continue;
        }
        if ((err = ReadBuffer(_RxBuf)) != ESP_OK || (err = ReadBuffer(_RxBuf2)) != ESP_OK)
        {
            continue;
        }
        if (memcmp(_RxBuf + 1, _RxBuf2 + 1, kSSLink_ChunkBytes) != 0)
        {
            ESP_LOGW(TAG, "read mismatch at %06lX", (unsigned long)Addr);
            err = ESP_ERR_INVALID_CRC;
            continue;
        }
        memcpy(pBuf, _RxBuf + 1, kSSLink_ChunkBytes);
        return ESP_OK;
    }
    ESP_LOGE(TAG, "read %06lX failed: %s", (unsigned long)Addr, esp_err_to_name(err));
    return err;
}

esp_err_t SSLink_WriteChunk(uint32_t Addr, const uint8_t *pBuf)
{
    if (!_Ready)
    {
        return ESP_ERR_INVALID_STATE;
    }
    if (Addr < kSSLink_StageBase || (Addr % kSSLink_ChunkBytes) != 0)
    {
        return ESP_ERR_INVALID_ARG;
    }

    memcpy(_TxBuf, pBuf, kSSLink_ChunkBytes);
    esp_err_t err = ESP_FAIL;
    for (int attempt = 0; attempt < kRetries; attempt++)
    {
        if ((err = ExecCommand(kCmd_Write, Addr, _TxBuf, kSSLink_ChunkBytes)) != ESP_OK)
        {
            continue;
        }
        // verify through the read path
        uint8_t *pCheck = _RxBuf2;
        if ((err = ExecCommand(kCmd_Fetch, Addr, NULL, 0)) != ESP_OK ||
            (err = ReadBuffer(pCheck)) != ESP_OK)
        {
            continue;
        }
        if (memcmp(pCheck + 1, _TxBuf, kSSLink_ChunkBytes) == 0)
        {
            return ESP_OK;
        }
        ESP_LOGW(TAG, "write verify mismatch at %06lX", (unsigned long)Addr);
        err = ESP_ERR_INVALID_CRC;
    }
    ESP_LOGE(TAG, "write %06lX failed: %s", (unsigned long)Addr, esp_err_to_name(err));
    return err;
}

esp_err_t SSLink_Command(SSLinkOp_t Op, uint8_t Seq, uint8_t Arg)
{
    if (!_Ready)
    {
        return ESP_ERR_INVALID_STATE;
    }
    const uint32_t Addr = ((uint32_t)Op << 16) | ((uint32_t)Seq << 8) | Arg;
    esp_err_t err = ESP_FAIL;
    for (int attempt = 0; attempt < kRetries && err != ESP_OK; attempt++)
    {
        err = ExecCommand(kCmd_SSCmd, Addr, NULL, 0);
    }
    return err;
}
