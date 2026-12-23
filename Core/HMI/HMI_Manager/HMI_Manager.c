/**
  ******************************************************************************
  * @file           : HMI_Manager.c
  * @brief          : Implementación del coordinador HMI para STM32H750
  *                   (ST7796S sobre SPI1 @ 25 MHz + DMA1_Stream0 en RAM_D2).
  ******************************************************************************
  */

#include "HMI_Manager.h"
#include "board_config.h"
#include "console_uart.h"
#include <string.h>

/* ========================================================================== */
/* BUFFER DMA EN RAM_D2 (NON-CACHEABLE, ALINEADO A 32 BYTES)                  */
/* 20 filas completas en Landscape (480 x 20 x 2 B = 19,200 B < 65,534 B)     */
/* ========================================================================== */
#define HMI_DMA_STRIP_LINES   (20U)
#define HMI_DMA_BUF_BYTES     (ST7796S_TFTHEIGHT * HMI_DMA_STRIP_LINES * 2U)

static uint8_t s_hmiDmaBuffer[HMI_DMA_BUF_BYTES] BOARD_DMA_BUFFER;

/* ========================================================================== */
/* IMPLEMENTACIÓN DE LA API PÚBLICA                                           */
/* ========================================================================== */

HMI_StatusTypeDef HMI_Manager_Init(HMI_Manager_HandleTypeDef *pHmi, const HMI_Manager_InitTypeDef *pConfig)
{
    if (pHmi == NULL || pConfig == NULL || pConfig->pLcdInit == NULL)
    {
        return HMI_ERR_PARAM;
    }

    memset(pHmi, 0, sizeof(*pHmi));
    pHmi->init = *pConfig;

    Console_Printf("[HMI] Inicializando TFT ST7796S (SPI1 @ 25 MHz + DMA1_Stream0)...\r\n");

    if (ST7796S_Init(&pHmi->hLcd, pConfig->pLcdInit) != ST7796S_OK)
    {
        Console_Printf("[HMI] ERROR: Fallo en ST7796S_Init.\r\n");
        return HMI_ERR_DISPLAY;
    }

    pHmi->isInitialized = true;
    Console_Printf("[HMI] OK | Resolucion: %ux%u | IPS=%u | Orden=%s | DMA Buf @ 0x%08lX (%u B)\r\n",
                   (unsigned int)pHmi->hLcd.currentWidth,
                   (unsigned int)pHmi->hLcd.currentHeight,
                   pHmi->hLcd.init.isIps ? 1U : 0U,
                   pHmi->hLcd.isBgr ? "BGR" : "RGB",
                   (unsigned long)(uintptr_t)s_hmiDmaBuffer,
                   (unsigned int)sizeof(s_hmiDmaBuffer));

    return HMI_OK;
}

HMI_StatusTypeDef HMI_Manager_SetBrightness(HMI_Manager_HandleTypeDef *pHmi, uint8_t brightnessPercent)
{
    if (pHmi == NULL || !pHmi->isInitialized)
    {
        return HMI_ERR_PARAM;
    }

    return (ST7796S_SetBacklight(&pHmi->hLcd, brightnessPercent) == ST7796S_OK) ? HMI_OK : HMI_ERR_DISPLAY;
}

HMI_StatusTypeDef HMI_Manager_SetOrientation(HMI_Manager_HandleTypeDef *pHmi, ST7796S_OrientationTypeDef orientation)
{
    if (pHmi == NULL || !pHmi->isInitialized)
    {
        return HMI_ERR_PARAM;
    }

    return (ST7796S_SetOrientation(&pHmi->hLcd, orientation) == ST7796S_OK) ? HMI_OK : HMI_ERR_DISPLAY;
}

HMI_StatusTypeDef HMI_Manager_ClearScreen(HMI_Manager_HandleTypeDef *pHmi, uint16_t rgb565Color)
{
    if (pHmi == NULL || !pHmi->isInitialized)
    {
        return HMI_ERR_PARAM;
    }

    ST7796S_StatusTypeDef st = ST7796S_FillRectDMA(&pHmi->hLcd,
                                                   0U, 0U,
                                                   pHmi->hLcd.currentWidth,
                                                   pHmi->hLcd.currentHeight,
                                                   rgb565Color,
                                                   s_hmiDmaBuffer,
                                                   sizeof(s_hmiDmaBuffer));
    return (st == ST7796S_OK) ? HMI_OK : HMI_ERR_DISPLAY;
}

HMI_StatusTypeDef HMI_Manager_ToggleColorOrder(HMI_Manager_HandleTypeDef *pHmi)
{
    if (pHmi == NULL || !pHmi->isInitialized)
    {
        return HMI_ERR_PARAM;
    }

    if (ST7796S_ToggleColorOrder(&pHmi->hLcd) != ST7796S_OK)
    {
        return HMI_ERR_DISPLAY;
    }

    Console_Printf("[HMI] Orden de color alternado: Modo %s\r\n",
                   pHmi->hLcd.isBgr ? "BGR" : "RGB");
    return HMI_OK;
}

HMI_StatusTypeDef HMI_Manager_RunSelfTest(HMI_Manager_HandleTypeDef *pHmi)
{
    if (pHmi == NULL || !pHmi->isInitialized)
    {
        return HMI_ERR_PARAM;
    }

    const uint16_t w          = pHmi->hLcd.currentWidth;
    const uint16_t h          = pHmi->hLcd.currentHeight;
    const uint32_t frameBytes = (uint32_t)w * (uint32_t)h * 2U;

    Console_Printf("\r\n--- HMI_Manager Self-Test (ST7796S SPI1 + DMA1_Stream0) ---\r\n");

    static const struct
    {
        const char *name;
        uint16_t    color;
    } kColorSteps[] = {
        { "ROJO  (0xF800)", ST7796S_COLOR_RED   },
        { "VERDE (0x07E0)", ST7796S_COLOR_GREEN },
        { "AZUL  (0x001F)", ST7796S_COLOR_BLUE  },
        { "BLANCO(0xFFFF)", ST7796S_COLOR_WHITE },
        { "NEGRO (0x0000)", ST7796S_COLOR_BLACK }
    };

    for (uint32_t i = 0U; i < (sizeof(kColorSteps) / sizeof(kColorSteps[0])); i++)
    {
        uint32_t irqBefore = pHmi->hLcd.dmaTxCount;
        uint32_t t0        = HAL_GetTick();

        ST7796S_StatusTypeDef st = ST7796S_FillRectDMA(&pHmi->hLcd,
                                                       0U, 0U, w, h,
                                                       kColorSteps[i].color,
                                                       s_hmiDmaBuffer,
                                                       sizeof(s_hmiDmaBuffer));
        uint32_t elapsedMs = HAL_GetTick() - t0;
        uint32_t irqsFired = pHmi->hLcd.dmaTxCount - irqBefore;

        if (st != ST7796S_OK)
        {
            Console_Printf("[FAIL]  DMA Fill %s (Cod: 0x%02X, hasDmaError=%u)\r\n",
                           kColorSteps[i].name, (unsigned int)st,
                           pHmi->hLcd.hasDmaError ? 1U : 0U);
            return HMI_ERR_DISPLAY;
        }

        float mbPerSec = (elapsedMs > 0U)
                             ? ((float)frameBytes / ((float)elapsedMs * 1000.0f))
                             : 0.0f;

        Console_Printf("[OK]    DMA Fill %s | %lu B en %lu ms (%.2f MB/s, %lu IRQs)\r\n",
                       kColorSteps[i].name,
                       (unsigned long)frameBytes,
                       (unsigned long)elapsedMs,
                       mbPerSec,
                       (unsigned long)irqsFired);
        HAL_Delay(450U);
    }

    /* Patron geometrico de verificacion visual (header, tarjetas y area inferior) */
    ST7796S_StatusTypeDef st = ST7796S_OK;
    st |= ST7796S_FillRectDMA(&pHmi->hLcd, 0U, 0U, w, 40U,
                              ST7796S_COLOR_NAVY, s_hmiDmaBuffer, sizeof(s_hmiDmaBuffer));
    st |= ST7796S_FillRectDMA(&pHmi->hLcd, 20U, 60U, (uint16_t)((w / 2U) - 30U), 100U,
                              ST7796S_COLOR_DARKCYAN, s_hmiDmaBuffer, sizeof(s_hmiDmaBuffer));
    st |= ST7796S_FillRectDMA(&pHmi->hLcd, (uint16_t)((w / 2U) + 10U), 60U, (uint16_t)((w / 2U) - 30U), 100U,
                              ST7796S_COLOR_MAROON, s_hmiDmaBuffer, sizeof(s_hmiDmaBuffer));
    st |= ST7796S_FillRectDMA(&pHmi->hLcd, 20U, 180U, (uint16_t)(w - 40U), (uint16_t)(h - 200U),
                              ST7796S_COLOR_DARKGREY, s_hmiDmaBuffer, sizeof(s_hmiDmaBuffer));

    /* Marcador de esquina superior izquierda (Verde) y esquina inferior derecha (Amarillo) */
    st |= ST7796S_FillRectDMA(&pHmi->hLcd, 0U, 0U, 16U, 16U,
                              ST7796S_COLOR_GREEN, s_hmiDmaBuffer, sizeof(s_hmiDmaBuffer));
    st |= ST7796S_FillRectDMA(&pHmi->hLcd, (uint16_t)(w - 16U), (uint16_t)(h - 16U), 16U, 16U,
                              ST7796S_COLOR_YELLOW, s_hmiDmaBuffer, sizeof(s_hmiDmaBuffer));

    if (st != ST7796S_OK)
    {
        Console_Printf("[FAIL]  Patron visual DMA fallo (Cod: 0x%02X)\r\n", (unsigned int)st);
        return HMI_ERR_DISPLAY;
    }

    Console_Printf("[OK]    Patron visual DMA completado | Total IRQs DMA1/SPI1: %lu\r\n",
                   (unsigned long)pHmi->hLcd.dmaTxCount);
    Console_Printf("-----------------------------------------------------------\r\n\r\n");

    return HMI_OK;
}

void HMI_Manager_SPI_TxCpltCallback(HMI_Manager_HandleTypeDef *pHmi, SPI_HandleTypeDef *pHSpi)
{
    if (pHmi != NULL)
    {
        ST7796S_TxCpltCallback(&pHmi->hLcd, pHSpi);
    }
}

void HMI_Manager_SPI_ErrorCallback(HMI_Manager_HandleTypeDef *pHmi, SPI_HandleTypeDef *pHSpi)
{
    if (pHmi != NULL)
    {
        ST7796S_ErrorCallback(&pHmi->hLcd, pHSpi);
    }
}
