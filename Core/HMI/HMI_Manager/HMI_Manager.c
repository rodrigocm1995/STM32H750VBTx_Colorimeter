/**
  ******************************************************************************
  * @file           : HMI_Manager.c
  * @brief          : Implementación del coordinador HMI para STM32H750
  *                   (ST7796S SPI1 + DMA1_Stream0 en RAM_D2 y FT6336U I2C1).
  ******************************************************************************
  */

#include "HMI_Manager.h"
#include "board_config.h"
#include "console_uart.h"
#include "i2c_bus.h"
#include <string.h>

/* ========================================================================== */
/* BUFFER DMA EN RAM_D2 (NON-CACHEABLE, ALINEADO A 32 BYTES)                  */
/* 20 filas completas en Landscape (480 x 20 x 2 B = 19,200 B < 65,534 B)     */
/* ========================================================================== */
#define HMI_DMA_STRIP_LINES      (20U)
#define HMI_DMA_BUF_BYTES        (ST7796S_TFTHEIGHT * HMI_DMA_STRIP_LINES * 2U)
#define HMI_TOUCH_MARKER_SIZE    (6U)

static uint8_t s_hmiDmaBuffer[HMI_DMA_BUF_BYTES] BOARD_DMA_BUFFER;

/* ========================================================================== */
/* FUNCIONES PRIVADAS AUXILIARES                                              */
/* ========================================================================== */

static inline uint16_t HMI_InvertAxis(uint16_t coord, uint16_t maxCoord)
{
    return (maxCoord >= coord) ? (uint16_t)(maxCoord - coord) : 0U;
}

static void HMI_ScanI2CBus(I2C_HandleTypeDef *pHI2c)
{
    Console_Printf("[HMI-I2C] Escaneando bus I2C1 (7-bit: 0x08..0x77)...\r\n");
    uint8_t foundDevices = 0U;

    for (uint8_t addr = 0x08U; addr <= 0x77U; addr++)
    {
        if (I2C_Bus_IsDeviceReady(pHI2c, addr, 2U, 10U) == HAL_OK)
        {
            Console_Printf(" -> Dispositivo I2C detectado: 7-bit 0x%02X (8-bit HAL: 0x%02X)\r\n",
                           (unsigned int)addr, (unsigned int)(addr << 1U));
            foundDevices++;
        }
    }

    if (foundDevices == 0U)
    {
        Console_Printf("[HMI-I2C] AVISO: Ningun dispositivo respondio en I2C1 (revisar PB8/PB9/PE7).\r\n");
    }
}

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

    /* 1. Inicializar Display TFT ST7796S */
    Console_Printf("[HMI] Inicializando TFT ST7796S (SPI1 @ 25 MHz + DMA1_Stream0)...\r\n");
    if (ST7796S_Init(&pHmi->hLcd, pConfig->pLcdInit) != ST7796S_OK)
    {
        Console_Printf("[HMI] ERROR: Fallo en ST7796S_Init.\r\n");
        return HMI_ERR_DISPLAY;
    }

    Console_Printf("[HMI] OK | Resolucion: %ux%u | IPS=%u | Orden=%s | DMA Buf @ 0x%08lX (%u B)\r\n",
                   (unsigned int)pHmi->hLcd.currentWidth,
                   (unsigned int)pHmi->hLcd.currentHeight,
                   pHmi->hLcd.init.isIps ? 1U : 0U,
                   pHmi->hLcd.isBgr ? "BGR" : "RGB",
                   (unsigned long)(uintptr_t)s_hmiDmaBuffer,
                   (unsigned int)sizeof(s_hmiDmaBuffer));

    /* 2. Inicializar Panel Táctil Capacitivo FT6336U (degradación controlada si no está conectado) */
    if (pConfig->pTouchInit != NULL && pConfig->pTouchInit->pHI2c != NULL)
    {
        /* Liberar reset físico (TP_RST = PE7) y esperar arranque interno (300 ms) antes de escanear I2C1 */
        if (pConfig->pTouchInit->pins.rstPort != NULL)
        {
            HAL_GPIO_WritePin(pConfig->pTouchInit->pins.rstPort, pConfig->pTouchInit->pins.rstPin, GPIO_PIN_RESET);
            HAL_Delay(20U);
            HAL_GPIO_WritePin(pConfig->pTouchInit->pins.rstPort, pConfig->pTouchInit->pins.rstPin, GPIO_PIN_SET);
            HAL_Delay(300U);
        }

        HMI_ScanI2CBus(pConfig->pTouchInit->pHI2c);

        if (FT6336U_Init(&pHmi->hTouch, pConfig->pTouchInit) != FT6336U_OK)
        {
            Console_Printf("[HMI] AVISO: Controlador tactil FT6336U no detectado en I2C1 (0x38).\r\n");
        }
        else
        {
            Console_Printf("[HMI] OK | FT6336U listo | ChipID(0xA3)=0x%02X | FirmID(0xA6)=0x%02X | VendID(0xA8)=0x%02X\r\n",
                           (unsigned int)pHmi->hTouch.chipId,
                           (unsigned int)pHmi->hTouch.firmId,
                           (unsigned int)pHmi->hTouch.vendorId);
        }
    }

    pHmi->isInitialized = true;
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

HMI_StatusTypeDef HMI_Manager_GetTouch(HMI_Manager_HandleTypeDef *pHmi, uint16_t *pX, uint16_t *pY, bool *pIsPressed)
{
    if (pHmi == NULL || pX == NULL || pY == NULL || pIsPressed == NULL)
    {
        return HMI_ERR_PARAM;
    }

    *pIsPressed = false;

    if (!pHmi->isInitialized ||
        pHmi->hLcd.init.width == 0U ||
        pHmi->hLcd.init.height == 0U ||
        pHmi->hLcd.currentWidth == 0U ||
        pHmi->hLcd.currentHeight == 0U)
    {
        return HMI_ERR_PARAM;
    }

    if (!pHmi->hTouch.isInitialized)
    {
        return HMI_ERR_TOUCH;
    }

    FT6336U_TouchData_HandleTypeDef touchData;
    if (FT6336U_ReadTouch(&pHmi->hTouch, &touchData) != FT6336U_OK)
    {
        return HMI_ERR_TOUCH;
    }

    if (!touchData.isPressed)
    {
        return HMI_OK;
    }

    const uint16_t maxRawX = (uint16_t)(pHmi->hLcd.init.width - 1U);
    const uint16_t maxRawY = (uint16_t)(pHmi->hLcd.init.height - 1U);

    uint16_t rawX    = touchData.points[0].x;
    uint16_t rawY    = touchData.points[0].y;
    uint16_t screenX = rawX;
    uint16_t screenY = rawY;

    switch (pHmi->hLcd.init.orientation)
    {
        case ST7796S_ORIENTATION_PORTRAIT:
            screenX = rawX;
            screenY = rawY;
            break;

        case ST7796S_ORIENTATION_LANDSCAPE:
            screenX = rawY;
            screenY = HMI_InvertAxis(rawX, maxRawX);
            break;

        case ST7796S_ORIENTATION_PORTRAIT_INVERTED:
            screenX = HMI_InvertAxis(rawX, maxRawX);
            screenY = HMI_InvertAxis(rawY, maxRawY);
            break;

        case ST7796S_ORIENTATION_LANDSCAPE_INVERTED:
            screenX = HMI_InvertAxis(rawY, maxRawY);
            screenY = rawX;
            break;

        default:
            break;
    }

    if (screenX >= pHmi->hLcd.currentWidth)
    {
        screenX = (uint16_t)(pHmi->hLcd.currentWidth - 1U);
    }
    if (screenY >= pHmi->hLcd.currentHeight)
    {
        screenY = (uint16_t)(pHmi->hLcd.currentHeight - 1U);
    }

    Console_Printf("TOUCH: Raw(%u, %u) -> Screen(%u, %u)\r\n",
                   (unsigned int)rawX, (unsigned int)rawY,
                   (unsigned int)screenX, (unsigned int)screenY);

    *pX         = screenX;
    *pY         = screenY;
    *pIsPressed = true;

    return HMI_OK;
}

HMI_StatusTypeDef HMI_Manager_DrawTouchMarker(HMI_Manager_HandleTypeDef *pHmi, uint16_t x, uint16_t y, uint16_t rgb565Color)
{
    if (pHmi == NULL || !pHmi->isInitialized)
    {
        return HMI_ERR_PARAM;
    }

    uint16_t half = HMI_TOUCH_MARKER_SIZE / 2U;
    uint16_t x0   = (x >= half) ? (uint16_t)(x - half) : 0U;
    uint16_t y0   = (y >= half) ? (uint16_t)(y - half) : 0U;

    ST7796S_StatusTypeDef st = ST7796S_FillRectDMA(&pHmi->hLcd,
                                                   x0, y0,
                                                   HMI_TOUCH_MARKER_SIZE,
                                                   HMI_TOUCH_MARKER_SIZE,
                                                   rgb565Color,
                                                   s_hmiDmaBuffer,
                                                   sizeof(s_hmiDmaBuffer));
    return (st == ST7796S_OK) ? HMI_OK : HMI_ERR_DISPLAY;
}

HMI_StatusTypeDef HMI_Manager_UpdateColorSwatch(HMI_Manager_HandleTypeDef *pHmi, uint8_t r, uint8_t g, uint8_t b)
{
    if (pHmi == NULL || !pHmi->isInitialized)
    {
        return HMI_ERR_PARAM;
    }

    uint16_t rgb565 = (uint16_t)((((uint16_t)(r & 0xF8U)) << 8U) |
                                 (((uint16_t)(g & 0xFCU)) << 3U) |
                                 (((uint16_t)(b & 0xF8U)) >> 3U));

    uint16_t w = pHmi->hLcd.currentWidth;
    ST7796S_StatusTypeDef st = ST7796S_FillRectDMA(&pHmi->hLcd,
                                                   (uint16_t)((w / 2U) + 10U),
                                                   60U,
                                                   (uint16_t)((w / 2U) - 30U),
                                                   100U,
                                                   rgb565,
                                                   s_hmiDmaBuffer,
                                                   sizeof(s_hmiDmaBuffer));
    return (st == ST7796S_OK) ? HMI_OK : HMI_ERR_DISPLAY;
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
        HAL_Delay(250U);
    }

    /* Patron geometrico de verificacion visual + lienzo interactivo tactil */
    ST7796S_StatusTypeDef st = ST7796S_OK;
    st |= ST7796S_FillRectDMA(&pHmi->hLcd, 0U, 0U, w, 40U,
                              ST7796S_COLOR_NAVY, s_hmiDmaBuffer, sizeof(s_hmiDmaBuffer));
    st |= ST7796S_FillRectDMA(&pHmi->hLcd, 20U, 60U, (uint16_t)((w / 2U) - 30U), 100U,
                              ST7796S_COLOR_DARKCYAN, s_hmiDmaBuffer, sizeof(s_hmiDmaBuffer));
    st |= ST7796S_FillRectDMA(&pHmi->hLcd, (uint16_t)((w / 2U) + 10U), 60U, (uint16_t)((w / 2U) - 30U), 100U,
                              ST7796S_COLOR_MAROON, s_hmiDmaBuffer, sizeof(s_hmiDmaBuffer));
    st |= ST7796S_FillRectDMA(&pHmi->hLcd, 20U, 180U, (uint16_t)(w - 40U), (uint16_t)(h - 200U),
                              ST7796S_COLOR_DARKGREY, s_hmiDmaBuffer, sizeof(s_hmiDmaBuffer));

    /* Marcadores en las 4 esquinas para calibracion visual del panel tactil */
    st |= ST7796S_FillRectDMA(&pHmi->hLcd, 0U, 0U, 16U, 16U,
                              ST7796S_COLOR_GREEN, s_hmiDmaBuffer, sizeof(s_hmiDmaBuffer));
    st |= ST7796S_FillRectDMA(&pHmi->hLcd, (uint16_t)(w - 16U), 0U, 16U, 16U,
                              ST7796S_COLOR_RED, s_hmiDmaBuffer, sizeof(s_hmiDmaBuffer));
    st |= ST7796S_FillRectDMA(&pHmi->hLcd, 0U, (uint16_t)(h - 16U), 16U, 16U,
                              ST7796S_COLOR_BLUE, s_hmiDmaBuffer, sizeof(s_hmiDmaBuffer));
    st |= ST7796S_FillRectDMA(&pHmi->hLcd, (uint16_t)(w - 16U), (uint16_t)(h - 16U), 16U, 16U,
                              ST7796S_COLOR_YELLOW, s_hmiDmaBuffer, sizeof(s_hmiDmaBuffer));

    if (st != ST7796S_OK)
    {
        Console_Printf("[FAIL]  Patron visual DMA fallo (Cod: 0x%02X)\r\n", (unsigned int)st);
        return HMI_ERR_DISPLAY;
    }

    Console_Printf("[OK]    Patron visual DMA completado | Total IRQs DMA1/SPI1: %lu\r\n",
                   (unsigned long)pHmi->hLcd.dmaTxCount);
    if (pHmi->hTouch.isInitialized)
    {
        Console_Printf("[HMI]   Toca la pantalla para verificar coordenadas y pintar marcadores...\r\n");
    }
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
