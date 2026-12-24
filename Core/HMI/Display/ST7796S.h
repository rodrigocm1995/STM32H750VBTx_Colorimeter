/**
  ******************************************************************************
  * @file           : ST7796S.h
  * @brief          : Driver modular del controlador TFT ST7796S (320x480).
  *                   Soporta interfaz SPI de 4 hilos, DMA no bloqueante y
  *                   control de backlight GPIO o PWM (condicional a HAL_TIM).
  *                   (Conforme al estándar de nomenclatura de STMicroelectronics).
  ******************************************************************************
  */

#ifndef ST7796S_H_
#define ST7796S_H_

#ifdef __cplusplus
extern "C" {
#endif

#include "main.h"
#include <stdbool.h>
#include <stdint.h>

/* ========================================================================== */
/* 1. DIMENSIONES FÍSICAS NATIVAS (ST7796S: 320x480)                          */
/* ========================================================================== */
#define ST7796S_TFTWIDTH                (320U)
#define ST7796S_TFTHEIGHT               (480U)

/* Límite de transferencia única en SPI/DMA de 16 bits (STM32H7 TSIZE/NDTR) */
#define ST7796S_DMA_MAX_TRANSFER_BYTES  (65534U)

/* Temporizaciones estándar del datasheet en milisegundos */
#define ST7796S_RST_PULSE_DELAY_MS      (100U)
#define ST7796S_RST_WAIT_DELAY_MS       (120U)
#define ST7796S_SLPOUT_DELAY_MS         (120U)
#define ST7796S_DMA_DEFAULT_TIMEOUT_MS  (500U)

/* ========================================================================== */
/* 2. REGISTROS Y COMANDOS DEL CONTROLADOR ST7796S                            */
/* ========================================================================== */
#define ST7796S_CMD_NOP                 (0x00U)
#define ST7796S_CMD_SWRESET             (0x01U)
#define ST7796S_CMD_RDDID               (0x04U)
#define ST7796S_CMD_RDDST               (0x09U)

#define ST7796S_CMD_SLPIN               (0x10U)
#define ST7796S_CMD_SLPOUT              (0x11U)
#define ST7796S_CMD_PTLON               (0x12U)
#define ST7796S_CMD_NORON               (0x13U)

#define ST7796S_CMD_INVOFF              (0x20U)
#define ST7796S_CMD_INVON               (0x21U)
#define ST7796S_CMD_DISPOFF             (0x28U)
#define ST7796S_CMD_DISPON              (0x29U)

#define ST7796S_CMD_CASET               (0x2AU)
#define ST7796S_CMD_RASET               (0x2BU)
#define ST7796S_CMD_RAMWR               (0x2CU)
#define ST7796S_CMD_RAMRD               (0x2EU)

#define ST7796S_CMD_PTLAR               (0x30U)
#define ST7796S_CMD_MADCTL              (0x36U)
#define ST7796S_CMD_COLMOD              (0x3AU)

/* Banderas de orientación del registro MADCTL (0x36) */
#define ST7796S_MADCTL_MY               (0x80U) /* Row Address Order (Invertir eje Y) */
#define ST7796S_MADCTL_MX               (0x40U) /* Column Address Order (Invertir eje X) */
#define ST7796S_MADCTL_MV               (0x20U) /* Row/Column Exchange (Intercambiar X/Y) */
#define ST7796S_MADCTL_ML               (0x10U) /* Vertical Refresh Order */
#define ST7796S_MADCTL_BGR              (0x08U) /* Orden de color BGR */
#define ST7796S_MADCTL_RGB              (0x00U) /* Orden de color RGB */

/* Comandos de configuración avanzada y curvas gamma */
#define ST7796S_CMD_INVCCTR             (0xB4U)
#define ST7796S_CMD_DFUNCTR             (0xB6U)
#define ST7796S_CMD_ENTRYMODE           (0xB7U)
#define ST7796S_CMD_PWCTR1              (0xC0U)
#define ST7796S_CMD_PWCTR2              (0xC1U)
#define ST7796S_CMD_PWCTR3              (0xC2U)
#define ST7796S_CMD_VMCTR1              (0xC5U)
#define ST7796S_CMD_DOCA                (0xE8U)
#define ST7796S_CMD_GMCTRP1             (0xE0U)
#define ST7796S_CMD_GMCTRN1             (0xE1U)
#define ST7796S_CMD_CSCON               (0xF0U)

/* ========================================================================== */
/* 3. PALETA DE COLORES RGB565 PREDEFINIDOS (16 BITS)                         */
/* ========================================================================== */
#define ST7796S_COLOR_BLACK             (0x0000U)
#define ST7796S_COLOR_NAVY              (0x000FU)
#define ST7796S_COLOR_DARKGREEN         (0x03E0U)
#define ST7796S_COLOR_DARKCYAN          (0x03EFU)
#define ST7796S_COLOR_MAROON            (0x7800U)
#define ST7796S_COLOR_PURPLE            (0x780FU)
#define ST7796S_COLOR_OLIVE             (0x7BE0U)
#define ST7796S_COLOR_LIGHTGREY         (0xC618U)
#define ST7796S_COLOR_DARKGREY          (0x7BEFU)
#define ST7796S_COLOR_BLUE              (0x001FU)
#define ST7796S_COLOR_GREEN             (0x07E0U)
#define ST7796S_COLOR_CYAN              (0x07FFU)
#define ST7796S_COLOR_RED               (0xF800U)
#define ST7796S_COLOR_MAGENTA           (0xF81FU)
#define ST7796S_COLOR_YELLOW            (0xFFE0U)
#define ST7796S_COLOR_WHITE             (0xFFFFU)
#define ST7796S_COLOR_ORANGE            (0xFD20U)
#define ST7796S_COLOR_GREENYELLOW       (0xAFE5U)

/* ========================================================================== */
/* 4. TIPOS Y ESTRUCTURAS DE DATOS (CONVENCIÓN ST)                            */
/* ========================================================================== */

/**
  * @brief Códigos de estado y resultado para el driver ST7796S.
  */
typedef enum
{
    ST7796S_OK          = 0x00U, /**< Operación completada exitosamente */
    ST7796S_ERR_PARAM   = 0x01U, /**< Puntero nulo o argumento fuera de rango */
    ST7796S_ERR_COMM    = 0x02U, /**< Fallo de comunicación en el bus SPI o DMA */
    ST7796S_ERR_BUSY    = 0x03U, /**< Canal DMA o interfaz SPI ocupada */
    ST7796S_ERR_TIMEOUT = 0x04U  /**< Tiempo de espera agotado */
} ST7796S_StatusTypeDef;

/**
  * @brief Modos de orientación de pantalla admitidos.
  */
typedef enum
{
    ST7796S_ORIENTATION_PORTRAIT           = 0x00U, /**< 320x480 (Vertical natural) */
    ST7796S_ORIENTATION_LANDSCAPE          = 0x01U, /**< 480x320 (Horizontal) */
    ST7796S_ORIENTATION_PORTRAIT_INVERTED  = 0x02U, /**< 320x480 (Vertical invertido) */
    ST7796S_ORIENTATION_LANDSCAPE_INVERTED = 0x03U  /**< 480x320 (Horizontal invertido) */
} ST7796S_OrientationTypeDef;

/**
  * @brief Configuración física de pines GPIO de control del display TFT.
  */
typedef struct
{
    GPIO_TypeDef *csPort;  /**< Puerto GPIO de Chip Select (CS) */
    uint16_t      csPin;   /**< Pin GPIO de Chip Select (CS) */
    GPIO_TypeDef *dcPort;  /**< Puerto GPIO de Data/Command (DC) */
    uint16_t      dcPin;   /**< Pin GPIO de Data/Command (DC) */
    GPIO_TypeDef *rstPort; /**< Puerto GPIO de Reset (RST) */
    uint16_t      rstPin;  /**< Pin GPIO de Reset (RST) */
    GPIO_TypeDef *blPort;  /**< Puerto GPIO de Backlight (control digital On/Off) */
    uint16_t      blPin;   /**< Pin GPIO de Backlight */
} ST7796S_PinConfig_InitTypeDef;

/**
  * @brief Parámetros estáticos de inicialización del driver ST7796S (.rodata).
  */
typedef struct
{
    SPI_HandleTypeDef            *pHSpi;       /**< Manejador SPI de STM32 HAL (ej: &hspi1) */
    ST7796S_PinConfig_InitTypeDef pins;        /**< Mapeo físico de pines de control */
#ifdef HAL_TIM_MODULE_ENABLED
    TIM_HandleTypeDef            *pHTimBl;     /**< Manejador Timer PWM Backlight (opcional) */
    uint32_t                      channelBl;   /**< Canal Timer PWM Backlight */
#endif
    uint16_t                      width;       /**< Ancho nativo en píxeles (320U) */
    uint16_t                      height;      /**< Alto nativo en píxeles (480U) */
    ST7796S_OrientationTypeDef    orientation; /**< Orientación inicial de la pantalla */
    bool                          isIps;       /**< Activar inversión de color (paneles IPS) */
} ST7796S_InitTypeDef;

/**
  * @brief Contexto de ejecución dinámico (Handle) del driver ST7796S.
  */
typedef struct
{
    ST7796S_InitTypeDef init;          /**< Configuración estática asignada */
    uint16_t            currentWidth;  /**< Ancho activo en píxeles según orientación */
    uint16_t            currentHeight; /**< Alto activo en píxeles según orientación */
    bool                isInitialized; /**< Bandera de estado de inicialización */
    volatile bool       isDmaBusy;     /**< Bandera atómica de transferencia DMA activa */
    volatile bool       hasDmaError;   /**< Bandera atómica de error DMA/SPI en última TX */
    volatile uint32_t   dmaTxCount;    /**< Contador de transferencias DMA completadas */
    bool                isBgr;         /**< true: orden BGR, false: orden RGB */
    bool                isPwmStarted;  /**< true: canal TIM PWM backlight ya iniciado */
} ST7796S_HandleTypeDef;

/* ========================================================================== */
/* 5. PROTOTIPOS DE LA API PÚBLICA                                            */
/* ========================================================================== */

ST7796S_StatusTypeDef ST7796S_Init(ST7796S_HandleTypeDef *pLcd, const ST7796S_InitTypeDef *pConfig);
ST7796S_StatusTypeDef ST7796S_Reset(ST7796S_HandleTypeDef *pLcd);
ST7796S_StatusTypeDef ST7796S_SetOrientation(ST7796S_HandleTypeDef *pLcd, ST7796S_OrientationTypeDef orientation);
ST7796S_StatusTypeDef ST7796S_SetAddressWindow(ST7796S_HandleTypeDef *pLcd, uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1);

/* Transmisión síncrona de bajo nivel */
ST7796S_StatusTypeDef ST7796S_WriteCommand(ST7796S_HandleTypeDef *pLcd, uint8_t cmd);
ST7796S_StatusTypeDef ST7796S_WriteCommandWithByte(ST7796S_HandleTypeDef *pLcd, uint8_t cmd, uint8_t data);
ST7796S_StatusTypeDef ST7796S_WriteCommandWithData(ST7796S_HandleTypeDef *pLcd, uint8_t cmd, const uint8_t *pData, uint32_t length);
ST7796S_StatusTypeDef ST7796S_WriteDataByte(ST7796S_HandleTypeDef *pLcd, uint8_t data);
ST7796S_StatusTypeDef ST7796S_WriteData(ST7796S_HandleTypeDef *pLcd, const uint8_t *pData, uint32_t length);

/* Transmisión asíncrona por DMA (buffer debe residir en RAM accesible a DMA, ej. RAM_D2) */
ST7796S_StatusTypeDef ST7796S_WriteBufferDMA(ST7796S_HandleTypeDef *pLcd, const uint8_t *pBuffer, uint32_t byteSize);
ST7796S_StatusTypeDef ST7796S_WaitDmaComplete(ST7796S_HandleTypeDef *pLcd, uint32_t timeoutMs);
ST7796S_StatusTypeDef ST7796S_FillRectDMA(ST7796S_HandleTypeDef *pLcd,
                                          uint16_t x0, uint16_t y0, uint16_t w, uint16_t h,
                                          uint16_t rgb565Color,
                                          uint8_t *pDmaBuf, uint32_t dmaBufBytes);

/* Primitivas gráficas bloqueantes y utilidades */
ST7796S_StatusTypeDef ST7796S_SetBacklight(ST7796S_HandleTypeDef *pLcd, uint8_t brightnessPercent);
ST7796S_StatusTypeDef ST7796S_DrawPixel(ST7796S_HandleTypeDef *pLcd, uint16_t x, uint16_t y, uint16_t rgb565Color);
ST7796S_StatusTypeDef ST7796S_FillRect(ST7796S_HandleTypeDef *pLcd, uint16_t x0, uint16_t y0, uint16_t w, uint16_t h, uint16_t rgb565Color);
ST7796S_StatusTypeDef ST7796S_FillScreen(ST7796S_HandleTypeDef *pLcd, uint16_t rgb565Color);
ST7796S_StatusTypeDef ST7796S_DrawBitmap(ST7796S_HandleTypeDef *pLcd, uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1, const uint8_t *pBitmap, uint32_t byteSize);
ST7796S_StatusTypeDef ST7796S_ToggleColorOrder(ST7796S_HandleTypeDef *pLcd);

/* Callbacks de interrupción SPI/DMA */
void ST7796S_TxCpltCallback(ST7796S_HandleTypeDef *pLcd, SPI_HandleTypeDef *pHSpi);
void ST7796S_ErrorCallback(ST7796S_HandleTypeDef *pLcd, SPI_HandleTypeDef *pHSpi);

#ifdef __cplusplus
}
#endif

#endif /* ST7796S_H_ */
