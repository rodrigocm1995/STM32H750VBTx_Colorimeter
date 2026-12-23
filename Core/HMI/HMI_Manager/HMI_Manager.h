/**
  ******************************************************************************
  * @file           : HMI_Manager.h
  * @brief          : Coordinador de alto nivel del subsistema HMI (Display TFT
  *                   ST7796S sobre SPI1 + DMA1_Stream0 en RAM_D2 y Panel Táctil
  *                   Capacitivo FT6336U sobre I2C1).
  ******************************************************************************
  */

#ifndef HMI_MANAGER_H_
#define HMI_MANAGER_H_

#ifdef __cplusplus
extern "C" {
#endif

#include "ST7796S.h"
#include "FT6336U.h"

/* ========================================================================== */
/* TIPOS Y ESTRUCTURAS DE DATOS (CONVENCIÓN ST)                               */
/* ========================================================================== */

/**
  * @brief Códigos de estado del subsistema HMI.
  */
typedef enum
{
    HMI_OK          = 0x00U, /**< Operación exitosa */
    HMI_ERR_PARAM   = 0x01U, /**< Puntero nulo o parámetro fuera de rango */
    HMI_ERR_DISPLAY = 0x02U, /**< Fallo de comunicación o inicialización del display */
    HMI_ERR_TOUCH   = 0x03U  /**< Fallo de comunicación o inicialización del touch */
} HMI_StatusTypeDef;

/**
  * @brief Configuración estática agregada del subsistema HMI (.rodata).
  */
typedef struct
{
    const ST7796S_InitTypeDef *pLcdInit;   /**< Configuración física del display ST7796S */
    const FT6336U_InitTypeDef *pTouchInit; /**< Configuración física del táctil FT6336U */
} HMI_Manager_InitTypeDef;

/**
  * @brief Contexto dinámico (Handle) del subsistema HMI.
  */
typedef struct
{
    HMI_Manager_InitTypeDef init;          /**< Configuración estática inyectada */
    ST7796S_HandleTypeDef   hLcd;          /**< Handle del display ST7796S */
    FT6336U_HandleTypeDef   hTouch;        /**< Handle del panel táctil FT6336U */
    bool                    isInitialized; /**< Bandera de subsistema listo */
} HMI_Manager_HandleTypeDef;

/* ========================================================================== */
/* PROTOTIPOS DE LA API PÚBLICA                                               */
/* ========================================================================== */

HMI_StatusTypeDef HMI_Manager_Init(HMI_Manager_HandleTypeDef *pHmi, const HMI_Manager_InitTypeDef *pConfig);
HMI_StatusTypeDef HMI_Manager_SetBrightness(HMI_Manager_HandleTypeDef *pHmi, uint8_t brightnessPercent);
HMI_StatusTypeDef HMI_Manager_SetOrientation(HMI_Manager_HandleTypeDef *pHmi, ST7796S_OrientationTypeDef orientation);
HMI_StatusTypeDef HMI_Manager_ClearScreen(HMI_Manager_HandleTypeDef *pHmi, uint16_t rgb565Color);
HMI_StatusTypeDef HMI_Manager_ToggleColorOrder(HMI_Manager_HandleTypeDef *pHmi);
HMI_StatusTypeDef HMI_Manager_GetTouch(HMI_Manager_HandleTypeDef *pHmi, uint16_t *pX, uint16_t *pY, bool *pIsPressed);
HMI_StatusTypeDef HMI_Manager_DrawTouchMarker(HMI_Manager_HandleTypeDef *pHmi, uint16_t x, uint16_t y, uint16_t rgb565Color);
HMI_StatusTypeDef HMI_Manager_UpdateColorSwatch(HMI_Manager_HandleTypeDef *pHmi, uint8_t r, uint8_t g, uint8_t b);
HMI_StatusTypeDef HMI_Manager_RunSelfTest(HMI_Manager_HandleTypeDef *pHmi);

/* Enrutamiento de interrupciones SPI1/DMA1_Stream0 */
void HMI_Manager_SPI_TxCpltCallback(HMI_Manager_HandleTypeDef *pHmi, SPI_HandleTypeDef *pHSpi);
void HMI_Manager_SPI_ErrorCallback(HMI_Manager_HandleTypeDef *pHmi, SPI_HandleTypeDef *pHSpi);

#ifdef __cplusplus
}
#endif

#endif /* HMI_MANAGER_H_ */
