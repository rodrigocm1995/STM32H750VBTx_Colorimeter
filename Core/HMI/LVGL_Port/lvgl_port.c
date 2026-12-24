/**
  ******************************************************************************
  * @file           : lvgl_port.c
  * @brief          : Implementacion del adaptador LVGL v9.5.0 para STM32H750:
  *                   - Doble buffer parcial (2 x 480 x 40 x 2 B = 76.8 KB) en AXI SRAM
  *                     (0x24000000, L1 D-Cache activo @ 480 MHz) + SCB_CleanDCache_by_Addr.
  *                   - Transferencias 100% asincronas via SPI1 @ 25 MHz + DMA1_Stream0.
  *                   - Touch capacitivo FT6336U sobre I2C1.
  ******************************************************************************
  */

#include "lvgl_port.h"
#include "board_config.h"
#include "ST7796S.h"
#include "FT6336U.h"
#include "ui.h"
#include "console_uart.h"

#define LVGL_DISP_HOR_RES     (480U)
#define LVGL_DISP_VER_RES     (320U)
#define LVGL_BUFFER_LINES     (40U)
#define LVGL_BUFFER_BYTES     (LVGL_DISP_HOR_RES * LVGL_BUFFER_LINES * sizeof(uint16_t)) /* 38,400 B < 65,534 B */

/* Doble buffer de renderizado en AXI SRAM (0x24000000, alineado a 32 B, Cacheable L1) */
static uint8_t s_dispBuf1[LVGL_BUFFER_BYTES] BOARD_AXI_SRAM;
static uint8_t s_dispBuf2[LVGL_BUFFER_BYTES] BOARD_AXI_SRAM;

static HMI_Manager_HandleTypeDef *s_pHmi       = NULL;
static lv_display_t              *s_pDisplay   = NULL;
static lv_indev_t                *s_pIndev     = NULL;
static volatile bool              s_flushInFly = false;

static void disp_flush_cb(lv_display_t *disp, const lv_area_t *area, uint8_t *px_map)
{
    if (s_pHmi == NULL || px_map == NULL)
    {
        lv_display_flush_ready(disp);
        return;
    }

    uint16_t w        = (uint16_t)(area->x2 - area->x1 + 1);
    uint16_t h        = (uint16_t)(area->y2 - area->y1 + 1);
    uint32_t byteSize = (uint32_t)w * (uint32_t)h * sizeof(uint16_t);

    /* Esperar defensivamente si una transferencia previa aun estuviera cerrando */
    if (s_pHmi->hLcd.isDmaBusy)
    {
        if (ST7796S_WaitDmaComplete(&s_pHmi->hLcd, ST7796S_DMA_DEFAULT_TIMEOUT_MS) != ST7796S_OK)
        {
            s_flushInFly = false;
        }
    }

    if (ST7796S_SetAddressWindow(&s_pHmi->hLcd,
                                 (uint16_t)area->x1, (uint16_t)area->y1,
                                 (uint16_t)area->x2, (uint16_t)area->y2) != ST7796S_OK)
    {
        lv_display_flush_ready(disp);
        return;
    }

    /* Vaciar lineas sucias de L1 D-Cache hacia AXI SRAM antes de leer con DMA1_Stream0 */
    uintptr_t cleanStart = ((uintptr_t)px_map) & ~(uintptr_t)31U;
    uintptr_t cleanEnd   = (((uintptr_t)px_map) + byteSize + 31U) & ~(uintptr_t)31U;
    SCB_CleanDCache_by_Addr((uint32_t *)cleanStart, (int32_t)(cleanEnd - cleanStart));

    s_flushInFly = true;
    if (ST7796S_WriteBufferDMA(&s_pHmi->hLcd, px_map, byteSize) != ST7796S_OK)
    {
        s_flushInFly = false;
        lv_display_flush_ready(disp);
    }
}

static void indev_read_cb(lv_indev_t *indev, lv_indev_data_t *data)
{
    LV_UNUSED(indev);
    uint16_t x         = 0U;
    uint16_t y         = 0U;
    bool     isPressed = false;

    if (s_pHmi != NULL && HMI_Manager_GetTouch(s_pHmi, &x, &y, &isPressed) == HMI_OK && isPressed)
    {
        data->point.x = (int32_t)x;
        data->point.y = (int32_t)y;
        data->state   = LV_INDEV_STATE_PRESSED;
    }
    else
    {
        data->state = LV_INDEV_STATE_RELEASED;
    }
}

void LVGL_Port_Init(HMI_Manager_HandleTypeDef *pHmi)
{
    if (pHmi == NULL)
    {
        return;
    }

    s_pHmi       = pHmi;
    s_flushInFly = false;

    lv_init();
    lv_tick_set_cb(HAL_GetTick);

    s_pDisplay = lv_display_create(LVGL_DISP_HOR_RES, LVGL_DISP_VER_RES);
    if (s_pDisplay != NULL)
    {
        lv_display_set_color_format(s_pDisplay, LV_COLOR_FORMAT_RGB565_SWAPPED);
        lv_display_set_buffers(s_pDisplay, s_dispBuf1, s_dispBuf2,
                               sizeof(s_dispBuf1), LV_DISPLAY_RENDER_MODE_PARTIAL);
        lv_display_set_flush_cb(s_pDisplay, disp_flush_cb);
    }

    s_pIndev = lv_indev_create();
    if (s_pIndev != NULL)
    {
        lv_indev_set_type(s_pIndev, LV_INDEV_TYPE_POINTER);
        lv_indev_set_read_cb(s_pIndev, indev_read_cb);
        if (s_pDisplay != NULL)
        {
            lv_indev_set_display(s_pIndev, s_pDisplay);
        }
    }

    Console_Printf("[LVGL] Port H750 listo | Doble DMA AXI (D-Cache) @ 0x%08lX & 0x%08lX (2x%u B)\r\n",
                   (unsigned long)(uintptr_t)s_dispBuf1,
                   (unsigned long)(uintptr_t)s_dispBuf2,
                   (unsigned int)sizeof(s_dispBuf1));
}

void LVGL_Port_Task(void)
{
    lv_timer_handler();
    ui_tick();
}

void LVGL_Port_FlushComplete(SPI_HandleTypeDef *pHSpi)
{
    if (s_flushInFly && s_pHmi != NULL && s_pDisplay != NULL && s_pHmi->hLcd.init.pHSpi == pHSpi)
    {
        s_flushInFly = false;
        lv_display_flush_ready(s_pDisplay);
    }
}
