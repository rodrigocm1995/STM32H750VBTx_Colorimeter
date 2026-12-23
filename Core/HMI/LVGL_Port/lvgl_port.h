/**
  ******************************************************************************
  * @file           : lvgl_port.h
  * @brief          : Adaptador LVGL v9.5.0 de alto rendimiento para STM32H750
  *                   con doble buffer DMA no bloqueante en RAM_D2 (MPU Region 2)
  *                   y panel tactil capacitivo FT6336U.
  ******************************************************************************
  */

#ifndef LVGL_PORT_H_
#define LVGL_PORT_H_

#ifdef __cplusplus
extern "C" {
#endif

#include "lvgl.h"
#include "HMI_Manager.h"

/**
  * @brief  Inicializa LVGL v9, crea el display 480x320 con doble buffer DMA
  *         en RAM_D2 y registra el panel tactil FT6336U.
  */
void LVGL_Port_Init(HMI_Manager_HandleTypeDef *pHmi);

/**
  * @brief  Ejecuta temporizadores y renderizado de LVGL + tick de EEZ Studio.
  */
void LVGL_Port_Task(void);

/**
  * @brief  Notifica a LVGL que la transferencia DMA de SPI1 finalizo.
  *         Debe invocarse desde HAL_SPI_TxCpltCallback / HAL_SPI_ErrorCallback
  *         inmediatamente despues de HMI_Manager_SPI_*Callback.
  */
void LVGL_Port_FlushComplete(SPI_HandleTypeDef *pHSpi);

#ifdef __cplusplus
}
#endif

#endif /* LVGL_PORT_H_ */
