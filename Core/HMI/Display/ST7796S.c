/**
  ******************************************************************************
  * @file           : ST7796S.c
  * @brief          : Implementación del Driver modular TFT ST7796S (320x480)
  *                   optimizado para STM32H7 (SPI1 + DMA1_Stream0 + RAM_D2).
  ******************************************************************************
  */

#include "ST7796S.h"

/* ========================================================================== */
/* MACROS PRIVADAS DE CONTROL DE PINES                                        */
/* ========================================================================== */

static inline void ST7796S_Select(ST7796S_HandleTypeDef *pLcd)
{
    if (pLcd->init.pins.csPort != NULL)
    {
        HAL_GPIO_WritePin(pLcd->init.pins.csPort, pLcd->init.pins.csPin, GPIO_PIN_RESET);
    }
}

static inline void ST7796S_Deselect(ST7796S_HandleTypeDef *pLcd)
{
    if (pLcd->init.pins.csPort != NULL)
    {
        HAL_GPIO_WritePin(pLcd->init.pins.csPort, pLcd->init.pins.csPin, GPIO_PIN_SET);
    }
}

static inline void ST7796S_SetCommandMode(ST7796S_HandleTypeDef *pLcd)
{
    if (pLcd->init.pins.dcPort != NULL)
    {
        HAL_GPIO_WritePin(pLcd->init.pins.dcPort, pLcd->init.pins.dcPin, GPIO_PIN_RESET);
    }
}

static inline void ST7796S_SetDataMode(ST7796S_HandleTypeDef *pLcd)
{
    if (pLcd->init.pins.dcPort != NULL)
    {
        HAL_GPIO_WritePin(pLcd->init.pins.dcPort, pLcd->init.pins.dcPin, GPIO_PIN_SET);
    }
}

/* ========================================================================== */
/* TRANSMISIÓN DE BAJO NIVEL (SPI HAL)                                        */
/* ========================================================================== */

ST7796S_StatusTypeDef ST7796S_WriteCommand(ST7796S_HandleTypeDef *pLcd, uint8_t cmd)
{
    if (pLcd == NULL || pLcd->init.pHSpi == NULL)
    {
        return ST7796S_ERR_PARAM;
    }

    ST7796S_SetCommandMode(pLcd);
    ST7796S_Select(pLcd);

    HAL_StatusTypeDef halStatus = HAL_SPI_Transmit(pLcd->init.pHSpi, &cmd, 1U, HAL_MAX_DELAY);

    ST7796S_Deselect(pLcd);

    return (halStatus == HAL_OK) ? ST7796S_OK : ST7796S_ERR_COMM;
}

ST7796S_StatusTypeDef ST7796S_WriteCommandWithByte(ST7796S_HandleTypeDef *pLcd, uint8_t cmd, uint8_t data)
{
    return ST7796S_WriteCommandWithData(pLcd, cmd, &data, 1U);
}

ST7796S_StatusTypeDef ST7796S_WriteCommandWithData(ST7796S_HandleTypeDef *pLcd, uint8_t cmd, const uint8_t *pData, uint32_t length)
{
    if (pLcd == NULL || pLcd->init.pHSpi == NULL)
    {
        return ST7796S_ERR_PARAM;
    }

    if (length > 0U && (pData == NULL || length > ST7796S_DMA_MAX_TRANSFER_BYTES))
    {
        return ST7796S_ERR_PARAM;
    }

    /* CS activo de forma continua durante toda la transacción (Comando + Parámetros) */
    ST7796S_Select(pLcd);

    /* 1. Enviar byte de comando con DC = 0 */
    ST7796S_SetCommandMode(pLcd);
    HAL_StatusTypeDef halStatus = HAL_SPI_Transmit(pLcd->init.pHSpi, &cmd, 1U, HAL_MAX_DELAY);

    /* 2. Enviar parámetros con DC = 1 sin desasertar CS */
    if (halStatus == HAL_OK && pData != NULL && length > 0U)
    {
        ST7796S_SetDataMode(pLcd);
        halStatus = HAL_SPI_Transmit(pLcd->init.pHSpi, (uint8_t *)pData, (uint16_t)length, HAL_MAX_DELAY);
    }

    /* 3. Finalizar transacción con CS = 1 */
    ST7796S_Deselect(pLcd);

    return (halStatus == HAL_OK) ? ST7796S_OK : ST7796S_ERR_COMM;
}

ST7796S_StatusTypeDef ST7796S_WriteDataByte(ST7796S_HandleTypeDef *pLcd, uint8_t data)
{
    if (pLcd == NULL || pLcd->init.pHSpi == NULL)
    {
        return ST7796S_ERR_PARAM;
    }

    ST7796S_SetDataMode(pLcd);
    ST7796S_Select(pLcd);

    HAL_StatusTypeDef halStatus = HAL_SPI_Transmit(pLcd->init.pHSpi, &data, 1U, HAL_MAX_DELAY);

    ST7796S_Deselect(pLcd);

    return (halStatus == HAL_OK) ? ST7796S_OK : ST7796S_ERR_COMM;
}

ST7796S_StatusTypeDef ST7796S_WriteData(ST7796S_HandleTypeDef *pLcd, const uint8_t *pData, uint32_t length)
{
    if (pLcd == NULL || pLcd->init.pHSpi == NULL || pData == NULL || length == 0U || length > ST7796S_DMA_MAX_TRANSFER_BYTES)
    {
        return ST7796S_ERR_PARAM;
    }

    ST7796S_SetDataMode(pLcd);
    ST7796S_Select(pLcd);

    HAL_StatusTypeDef halStatus = HAL_SPI_Transmit(pLcd->init.pHSpi, (uint8_t *)pData, (uint16_t)length, HAL_MAX_DELAY);

    ST7796S_Deselect(pLcd);

    return (halStatus == HAL_OK) ? ST7796S_OK : ST7796S_ERR_COMM;
}

/* ========================================================================== */
/* INICIALIZACIÓN Y CONFIGURACIÓN FÍSICA                                      */
/* ========================================================================== */

ST7796S_StatusTypeDef ST7796S_Reset(ST7796S_HandleTypeDef *pLcd)
{
    if (pLcd == NULL)
    {
        return ST7796S_ERR_PARAM;
    }

    if (pLcd->init.pins.rstPort != NULL)
    {
        HAL_GPIO_WritePin(pLcd->init.pins.rstPort, pLcd->init.pins.rstPin, GPIO_PIN_SET);
        HAL_Delay(ST7796S_RST_PULSE_DELAY_MS);
        HAL_GPIO_WritePin(pLcd->init.pins.rstPort, pLcd->init.pins.rstPin, GPIO_PIN_RESET);
        HAL_Delay(ST7796S_RST_PULSE_DELAY_MS);
        HAL_GPIO_WritePin(pLcd->init.pins.rstPort, pLcd->init.pins.rstPin, GPIO_PIN_SET);
        HAL_Delay(ST7796S_RST_WAIT_DELAY_MS);
    }
    else
    {
        ST7796S_WriteCommand(pLcd, ST7796S_CMD_SWRESET);
        HAL_Delay(ST7796S_RST_WAIT_DELAY_MS);
    }

    return ST7796S_OK;
}

ST7796S_StatusTypeDef ST7796S_SetOrientation(ST7796S_HandleTypeDef *pLcd, ST7796S_OrientationTypeDef orientation)
{
    if (pLcd == NULL)
    {
        return ST7796S_ERR_PARAM;
    }

    uint8_t madctl = (pLcd->isBgr) ? ST7796S_MADCTL_BGR : ST7796S_MADCTL_RGB;

    switch (orientation)
    {
        case ST7796S_ORIENTATION_PORTRAIT:
            pLcd->currentWidth  = ST7796S_TFTWIDTH;
            pLcd->currentHeight = ST7796S_TFTHEIGHT;
            break;

        case ST7796S_ORIENTATION_LANDSCAPE:
            madctl |= (ST7796S_MADCTL_MV);
            pLcd->currentWidth  = ST7796S_TFTHEIGHT;
            pLcd->currentHeight = ST7796S_TFTWIDTH;
            break;

        case ST7796S_ORIENTATION_PORTRAIT_INVERTED:
            madctl |= (ST7796S_MADCTL_MX | ST7796S_MADCTL_MY);
            pLcd->currentWidth  = ST7796S_TFTWIDTH;
            pLcd->currentHeight = ST7796S_TFTHEIGHT;
            break;

        case ST7796S_ORIENTATION_LANDSCAPE_INVERTED:
            madctl |= (ST7796S_MADCTL_MX | ST7796S_MADCTL_MY | ST7796S_MADCTL_MV);
            pLcd->currentWidth  = ST7796S_TFTHEIGHT;
            pLcd->currentHeight = ST7796S_TFTWIDTH;
            break;

        default:
            return ST7796S_ERR_PARAM;
    }

    pLcd->init.orientation = orientation;

    return ST7796S_WriteCommandWithByte(pLcd, ST7796S_CMD_MADCTL, madctl);
}

ST7796S_StatusTypeDef ST7796S_ToggleColorOrder(ST7796S_HandleTypeDef *pLcd)
{
    if (pLcd == NULL)
    {
        return ST7796S_ERR_PARAM;
    }

    pLcd->isBgr = !pLcd->isBgr;
    return ST7796S_SetOrientation(pLcd, pLcd->init.orientation);
}

ST7796S_StatusTypeDef ST7796S_Init(ST7796S_HandleTypeDef *pLcd, const ST7796S_InitTypeDef *pConfig)
{
    if (pLcd == NULL || pConfig == NULL || pConfig->pHSpi == NULL)
    {
        return ST7796S_ERR_PARAM;
    }

    pLcd->init          = *pConfig;
    pLcd->isInitialized = false;
    pLcd->isDmaBusy     = false;
    pLcd->hasDmaError   = false;
    pLcd->dmaTxCount    = 0U;
    pLcd->isBgr         = true; /* Valor por defecto oficial Waveshare (BGR) */

    /* Asegurar líneas en estado inactivo (CS=HIGH, DC=HIGH, BL=OFF) antes del Reset */
    ST7796S_Deselect(pLcd);
    ST7796S_SetDataMode(pLcd);
    ST7796S_SetBacklight(pLcd, 0U);

    /* 1. Ciclo de reset del display (100 ms bajo, 120 ms alto) */
    ST7796S_Reset(pLcd);

    /* 2. Salir de modo Sleep (SLPOUT) */
    if (ST7796S_WriteCommand(pLcd, ST7796S_CMD_SLPOUT) != ST7796S_OK)
    {
        return ST7796S_ERR_COMM;
    }
    HAL_Delay(ST7796S_SLPOUT_DELAY_MS);

    /* 3. Orientación inicial (MADCTL 0x36) con orden BGR */
    if (ST7796S_SetOrientation(pLcd, pConfig->orientation) != ST7796S_OK)
    {
        return ST7796S_ERR_COMM;
    }

    /* 4. Formato de píxel de la interfaz MCU: 16 bits/píxel RGB565 (COLMOD 0x3A = 0x05) */
    ST7796S_WriteCommandWithByte(pLcd, ST7796S_CMD_COLMOD, 0x05U);

    /* 5. Desbloqueo de comandos extendidos de Sitronix */
    ST7796S_WriteCommandWithByte(pLcd, ST7796S_CMD_CSCON, 0xC3U);
    ST7796S_WriteCommandWithByte(pLcd, ST7796S_CMD_CSCON, 0x96U);

    /* 6. Control de inversión de pantalla (1-dot inversion) */
    ST7796S_WriteCommandWithByte(pLcd, ST7796S_CMD_INVCCTR, 0x01U);

    /* 6b. Display Function Control (0xB6) - S1..S960, G1..G480, 480 líneas */
    static const uint8_t dfcData[3] = {0x80U, 0x02U, 0x3BU};
    ST7796S_WriteCommandWithData(pLcd, ST7796S_CMD_DFUNCTR, dfcData, 3U);

    /* 7. Entry Mode Set */
    ST7796S_WriteCommandWithByte(pLcd, ST7796S_CMD_ENTRYMODE, 0xC6U);

    /* 8. Power Control 1, 2 y 3 */
    static const uint8_t pw1Data[2] = {0x80U, 0x45U};
    ST7796S_WriteCommandWithData(pLcd, ST7796S_CMD_PWCTR1, pw1Data, 2U);
    ST7796S_WriteCommandWithByte(pLcd, ST7796S_CMD_PWCTR2, 0x13U);
    ST7796S_WriteCommandWithByte(pLcd, ST7796S_CMD_PWCTR3, 0xA7U);

    /* 9. VCOM Control */
    ST7796S_WriteCommandWithByte(pLcd, ST7796S_CMD_VMCTR1, 0x0AU);

    /* 10. Display Output Control Adjust */
    static const uint8_t docaData[8] = {0x40U, 0x8AU, 0x00U, 0x00U, 0x29U, 0x19U, 0xA5U, 0x33U};
    ST7796S_WriteCommandWithData(pLcd, ST7796S_CMD_DOCA, docaData, 8U);

    /* 11. Curvas Gamma Positiva y Negativa del panel Waveshare 3.5" IPS */
    static const uint8_t gammaPData[14] = {0xD0U, 0x08U, 0x0FU, 0x06U, 0x06U, 0x33U, 0x30U,
                                           0x33U, 0x47U, 0x17U, 0x13U, 0x13U, 0x2BU, 0x31U};
    ST7796S_WriteCommandWithData(pLcd, ST7796S_CMD_GMCTRP1, gammaPData, 14U);

    static const uint8_t gammaNData[14] = {0xD0U, 0x0AU, 0x11U, 0x0BU, 0x09U, 0x07U, 0x2FU,
                                           0x33U, 0x47U, 0x38U, 0x15U, 0x16U, 0x2CU, 0x32U};
    ST7796S_WriteCommandWithData(pLcd, ST7796S_CMD_GMCTRN1, gammaNData, 14U);

    /* 12. Bloquear comandos extendidos */
    ST7796S_WriteCommandWithByte(pLcd, ST7796S_CMD_CSCON, 0x3CU);
    ST7796S_WriteCommandWithByte(pLcd, ST7796S_CMD_CSCON, 0x69U);

    HAL_Delay(ST7796S_SLPOUT_DELAY_MS);

    /* 13. Inversión de visualización (paneles IPS) */
    if (pConfig->isIps)
    {
        ST7796S_WriteCommand(pLcd, ST7796S_CMD_INVON);
    }
    else
    {
        ST7796S_WriteCommand(pLcd, ST7796S_CMD_INVOFF);
    }

    /* 14. Activar display y modo normal de pantalla completa */
    ST7796S_WriteCommand(pLcd, ST7796S_CMD_DISPON);
    HAL_Delay(20U);
    ST7796S_WriteCommand(pLcd, ST7796S_CMD_NORON);
    HAL_Delay(10U);

    /* 15. Limpiar GRAM a negro antes de encender la retroiluminación */
    ST7796S_FillScreen(pLcd, ST7796S_COLOR_BLACK);

    /* 16. Encender backlight al 100% */
    ST7796S_SetBacklight(pLcd, 100U);

    pLcd->isInitialized = true;
    return ST7796S_OK;
}

/* ========================================================================== */
/* PRIMITIVAS GRÁFICAS Y MANEJO DE MEMORIA                                    */
/* ========================================================================== */

ST7796S_StatusTypeDef ST7796S_SetAddressWindow(ST7796S_HandleTypeDef *pLcd, uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1)
{
    if (pLcd == NULL)
    {
        return ST7796S_ERR_PARAM;
    }

    uint8_t colData[4] = {
        (uint8_t)(x0 >> 8U), (uint8_t)(x0 & 0xFFU),
        (uint8_t)(x1 >> 8U), (uint8_t)(x1 & 0xFFU)
    };

    uint8_t rowData[4] = {
        (uint8_t)(y0 >> 8U), (uint8_t)(y0 & 0xFFU),
        (uint8_t)(y1 >> 8U), (uint8_t)(y1 & 0xFFU)
    };

    ST7796S_StatusTypeDef st = ST7796S_WriteCommandWithData(pLcd, ST7796S_CMD_CASET, colData, 4U);
    if (st != ST7796S_OK)
    {
        return st;
    }

    return ST7796S_WriteCommandWithData(pLcd, ST7796S_CMD_RASET, rowData, 4U);
}

ST7796S_StatusTypeDef ST7796S_DrawPixel(ST7796S_HandleTypeDef *pLcd, uint16_t x, uint16_t y, uint16_t rgb565Color)
{
    if (pLcd == NULL || x >= pLcd->currentWidth || y >= pLcd->currentHeight)
    {
        return ST7796S_ERR_PARAM;
    }

    ST7796S_SetAddressWindow(pLcd, x, y, x, y);

    uint8_t pixelData[2] = {
        (uint8_t)(rgb565Color >> 8U),
        (uint8_t)(rgb565Color & 0xFFU)
    };

    return ST7796S_WriteCommandWithData(pLcd, ST7796S_CMD_RAMWR, pixelData, 2U);
}

ST7796S_StatusTypeDef ST7796S_FillRect(ST7796S_HandleTypeDef *pLcd, uint16_t x0, uint16_t y0, uint16_t w, uint16_t h, uint16_t rgb565Color)
{
    if (pLcd == NULL || w == 0U || h == 0U || x0 >= pLcd->currentWidth || y0 >= pLcd->currentHeight)
    {
        return ST7796S_ERR_PARAM;
    }

    uint16_t x1 = (uint16_t)(x0 + w - 1U);
    uint16_t y1 = (uint16_t)(y0 + h - 1U);

    if (x1 >= pLcd->currentWidth)  x1 = (uint16_t)(pLcd->currentWidth - 1U);
    if (y1 >= pLcd->currentHeight) y1 = (uint16_t)(pLcd->currentHeight - 1U);

    uint16_t rectW = (uint16_t)(x1 - x0 + 1U);
    uint16_t rectH = (uint16_t)(y1 - y0 + 1U);

    ST7796S_SetAddressWindow(pLcd, x0, y0, x1, y1);

    /* Buffer de línea de escaneo bloqueante (hasta 480 píxeles = 960 bytes) */
    #define ST7796S_SCANLINE_MAX (480U)
    static uint8_t s_scanlineBuf[ST7796S_SCANLINE_MAX * 2U];
    uint8_t hiByte = (uint8_t)(rgb565Color >> 8U);
    uint8_t loByte = (uint8_t)(rgb565Color & 0xFFU);

    uint16_t fillCols = (rectW <= ST7796S_SCANLINE_MAX) ? rectW : ST7796S_SCANLINE_MAX;
    for (uint16_t i = 0U; i < fillCols; i++)
    {
        s_scanlineBuf[i * 2U]      = hiByte;
        s_scanlineBuf[i * 2U + 1U] = loByte;
    }

    uint8_t cmdRamwr = ST7796S_CMD_RAMWR;
    ST7796S_SetCommandMode(pLcd);
    ST7796S_Select(pLcd);
    HAL_StatusTypeDef halStatus = HAL_SPI_Transmit(pLcd->init.pHSpi, &cmdRamwr, 1U, HAL_MAX_DELAY);

    if (halStatus == HAL_OK)
    {
        ST7796S_SetDataMode(pLcd);
        uint16_t lineBytes = (uint16_t)(fillCols * 2U);
        for (uint16_t row = 0U; row < rectH; row++)
        {
            halStatus = HAL_SPI_Transmit(pLcd->init.pHSpi, s_scanlineBuf, lineBytes, HAL_MAX_DELAY);
            if (halStatus != HAL_OK)
            {
                break;
            }
        }
    }

    ST7796S_Deselect(pLcd);

    return (halStatus == HAL_OK) ? ST7796S_OK : ST7796S_ERR_COMM;
}

ST7796S_StatusTypeDef ST7796S_FillScreen(ST7796S_HandleTypeDef *pLcd, uint16_t rgb565Color)
{
    if (pLcd == NULL)
    {
        return ST7796S_ERR_PARAM;
    }

    return ST7796S_FillRect(pLcd, 0U, 0U, pLcd->currentWidth, pLcd->currentHeight, rgb565Color);
}

ST7796S_StatusTypeDef ST7796S_DrawBitmap(ST7796S_HandleTypeDef *pLcd, uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1, const uint8_t *pBitmap, uint32_t byteSize)
{
    if (pLcd == NULL || pBitmap == NULL || byteSize == 0U)
    {
        return ST7796S_ERR_PARAM;
    }

    if (x1 >= pLcd->currentWidth)  x1 = (uint16_t)(pLcd->currentWidth - 1U);
    if (y1 >= pLcd->currentHeight) y1 = (uint16_t)(pLcd->currentHeight - 1U);

    ST7796S_SetAddressWindow(pLcd, x0, y0, x1, y1);

    uint8_t cmdRamwr = ST7796S_CMD_RAMWR;
    ST7796S_SetCommandMode(pLcd);
    ST7796S_Select(pLcd);
    HAL_StatusTypeDef halStatus = HAL_SPI_Transmit(pLcd->init.pHSpi, &cmdRamwr, 1U, HAL_MAX_DELAY);

    if (halStatus == HAL_OK)
    {
        ST7796S_SetDataMode(pLcd);
        const uint8_t *pData = pBitmap;
        while (byteSize > 0U)
        {
            uint16_t chunkSize = (byteSize > 32768U) ? 32768U : (uint16_t)byteSize;
            halStatus = HAL_SPI_Transmit(pLcd->init.pHSpi, (uint8_t *)pData, chunkSize, HAL_MAX_DELAY);
            if (halStatus != HAL_OK)
            {
                break;
            }
            pData    += chunkSize;
            byteSize -= chunkSize;
        }
    }

    ST7796S_Deselect(pLcd);

    return (halStatus == HAL_OK) ? ST7796S_OK : ST7796S_ERR_COMM;
}

/* ========================================================================== */
/* INTEGRACIÓN DMA NO BLOQUEANTE (SPI1 + DMA1_Stream0)                        */
/* ========================================================================== */

ST7796S_StatusTypeDef ST7796S_WriteBufferDMA(ST7796S_HandleTypeDef *pLcd, const uint8_t *pBuffer, uint32_t byteSize)
{
    if (pLcd == NULL || pLcd->init.pHSpi == NULL || pBuffer == NULL ||
        byteSize == 0U || byteSize > ST7796S_DMA_MAX_TRANSFER_BYTES)
    {
        return ST7796S_ERR_PARAM;
    }

    if (pLcd->isDmaBusy)
    {
        return ST7796S_ERR_BUSY;
    }

    pLcd->isDmaBusy   = true;
    pLcd->hasDmaError = false;

    /* Enviar comando RAMWR y mantener CS activo (LOW) durante todo el flujo DMA */
    uint8_t cmdRamwr = ST7796S_CMD_RAMWR;
    ST7796S_SetCommandMode(pLcd);
    ST7796S_Select(pLcd);
    if (HAL_SPI_Transmit(pLcd->init.pHSpi, &cmdRamwr, 1U, HAL_MAX_DELAY) != HAL_OK)
    {
        ST7796S_Deselect(pLcd);
        pLcd->isDmaBusy = false;
        return ST7796S_ERR_COMM;
    }

    ST7796S_SetDataMode(pLcd);

    /* Limpiar banderas de Overrun previas para evitar bloqueos en el SPI de STM32H7 */
    __HAL_SPI_CLEAR_OVRFLAG(pLcd->init.pHSpi);

    HAL_StatusTypeDef halStatus = HAL_SPI_Transmit_DMA(pLcd->init.pHSpi, (uint8_t *)pBuffer, (uint16_t)byteSize);
    if (halStatus != HAL_OK)
    {
        ST7796S_Deselect(pLcd);
        pLcd->isDmaBusy = false;
        return ST7796S_ERR_COMM;
    }

    return ST7796S_OK;
}

ST7796S_StatusTypeDef ST7796S_WaitDmaComplete(ST7796S_HandleTypeDef *pLcd, uint32_t timeoutMs)
{
    if (pLcd == NULL)
    {
        return ST7796S_ERR_PARAM;
    }

    uint32_t tStart = HAL_GetTick();
    while (pLcd->isDmaBusy)
    {
        if ((HAL_GetTick() - tStart) >= timeoutMs)
        {
            /* Recuperación defensiva ante timeout de interrupción DMA/EOT */
            (void)HAL_SPI_Abort(pLcd->init.pHSpi);
            ST7796S_Deselect(pLcd);
            pLcd->isDmaBusy = false;
            return ST7796S_ERR_TIMEOUT;
        }
    }

    return pLcd->hasDmaError ? ST7796S_ERR_COMM : ST7796S_OK;
}

ST7796S_StatusTypeDef ST7796S_FillRectDMA(ST7796S_HandleTypeDef *pLcd,
                                          uint16_t x0, uint16_t y0, uint16_t w, uint16_t h,
                                          uint16_t rgb565Color,
                                          uint8_t *pDmaBuf, uint32_t dmaBufBytes)
{
    if (pLcd == NULL || pDmaBuf == NULL || w == 0U || h == 0U ||
        x0 >= pLcd->currentWidth || y0 >= pLcd->currentHeight)
    {
        return ST7796S_ERR_PARAM;
    }

    uint16_t x1 = (uint16_t)(x0 + w - 1U);
    uint16_t y1 = (uint16_t)(y0 + h - 1U);

    if (x1 >= pLcd->currentWidth)  x1 = (uint16_t)(pLcd->currentWidth - 1U);
    if (y1 >= pLcd->currentHeight) y1 = (uint16_t)(pLcd->currentHeight - 1U);

    uint16_t rectW     = (uint16_t)(x1 - x0 + 1U);
    uint16_t rectH     = (uint16_t)(y1 - y0 + 1U);
    uint32_t rowBytes  = (uint32_t)rectW * 2U;
    uint32_t maxChunk  = (dmaBufBytes > ST7796S_DMA_MAX_TRANSFER_BYTES)
                           ? ST7796S_DMA_MAX_TRANSFER_BYTES
                           : dmaBufBytes;

    /* El buffer inyectado debe alojar al menos una fila completa del rectángulo */
    if (maxChunk < rowBytes)
    {
        return ST7796S_ERR_PARAM;
    }

    uint16_t rowsPerStrip = (uint16_t)(maxChunk / rowBytes);
    if (rowsPerStrip > rectH)
    {
        rowsPerStrip = rectH;
    }

    /* Pre-llenar una sola vez la franja DMA en RAM accesible a DMA (ej. RAM_D2) */
    uint32_t stripPixels = (uint32_t)rectW * (uint32_t)rowsPerStrip;
    uint8_t  hiByte      = (uint8_t)(rgb565Color >> 8U);
    uint8_t  loByte      = (uint8_t)(rgb565Color & 0xFFU);

    for (uint32_t i = 0U; i < stripPixels; i++)
    {
        pDmaBuf[i * 2U]      = hiByte;
        pDmaBuf[i * 2U + 1U] = loByte;
    }

    /* Despachar por franjas horizontales idénticas al patrón disp_flush de LVGL */
    uint16_t curY      = y0;
    uint16_t remaining = rectH;
    while (remaining > 0U)
    {
        uint16_t stripRows  = (remaining > rowsPerStrip) ? rowsPerStrip : remaining;
        uint32_t stripBytes = (uint32_t)stripRows * rowBytes;

        ST7796S_StatusTypeDef st = ST7796S_SetAddressWindow(pLcd, x0, curY, x1, (uint16_t)(curY + stripRows - 1U));
        if (st != ST7796S_OK)
        {
            return st;
        }

        st = ST7796S_WriteBufferDMA(pLcd, pDmaBuf, stripBytes);
        if (st != ST7796S_OK)
        {
            return st;
        }

        st = ST7796S_WaitDmaComplete(pLcd, ST7796S_DMA_DEFAULT_TIMEOUT_MS);
        if (st != ST7796S_OK)
        {
            return st;
        }

        curY      = (uint16_t)(curY + stripRows);
        remaining = (uint16_t)(remaining - stripRows);
    }

    return ST7796S_OK;
}

void ST7796S_TxCpltCallback(ST7796S_HandleTypeDef *pLcd, SPI_HandleTypeDef *pHSpi)
{
    if (pLcd != NULL && pLcd->init.pHSpi == pHSpi)
    {
        ST7796S_Deselect(pLcd);
        pLcd->dmaTxCount++;
        pLcd->isDmaBusy = false;
    }
}

void ST7796S_ErrorCallback(ST7796S_HandleTypeDef *pLcd, SPI_HandleTypeDef *pHSpi)
{
    if (pLcd != NULL && pLcd->init.pHSpi == pHSpi)
    {
        ST7796S_Deselect(pLcd);
        pLcd->hasDmaError = true;
        pLcd->isDmaBusy   = false;
    }
}

/* ========================================================================== */
/* CONTROL DE RETROILUMINACIÓN (PWM CONDICIONAL / GPIO DIGITAL)               */
/* ========================================================================== */

ST7796S_StatusTypeDef ST7796S_SetBacklight(ST7796S_HandleTypeDef *pLcd, uint8_t brightnessPercent)
{
    if (pLcd == NULL)
    {
        return ST7796S_ERR_PARAM;
    }

    if (brightnessPercent > 100U)
    {
        brightnessPercent = 100U;
    }

#ifdef HAL_TIM_MODULE_ENABLED
    if (pLcd->init.pHTimBl != NULL)
    {
        uint32_t period = __HAL_TIM_GET_AUTORELOAD(pLcd->init.pHTimBl);
        uint32_t pulse  = ((period + 1U) * brightnessPercent) / 100U;
        if (pulse > period)
        {
            pulse = period;
        }

        __HAL_TIM_SET_COMPARE(pLcd->init.pHTimBl, pLcd->init.channelBl, pulse);
        if (!pLcd->isPwmStarted)
        {
            if (HAL_TIM_PWM_Start(pLcd->init.pHTimBl, pLcd->init.channelBl) == HAL_OK)
            {
                pLcd->isPwmStarted = true;
            }
        }
        return ST7796S_OK;
    }
#endif

    if (pLcd->init.pins.blPort != NULL)
    {
        GPIO_PinState state = (brightnessPercent > 0U) ? GPIO_PIN_SET : GPIO_PIN_RESET;
        HAL_GPIO_WritePin(pLcd->init.pins.blPort, pLcd->init.pins.blPin, state);
    }

    return ST7796S_OK;
}
