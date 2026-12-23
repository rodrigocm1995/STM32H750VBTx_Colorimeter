/**
  ******************************************************************************
  * @file           : boot_qspi_uart.h
  * @brief          : Protocolo binario CRC-32 para grabar firmware XIP en la
  *                   Flash externa W25Q64JV a traves de USART1 (COM5).
  ******************************************************************************
  */

#ifndef BOOT_QSPI_UART_H_
#define BOOT_QSPI_UART_H_

#include "main.h"
#include "storage_manager.h"
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Longitud maxima de aplicacion XIP (protege sectores 0x7FE000 Calib y 0x7FF000 SelfTest) */
#define BOOT_XIP_MAX_APP_BYTES   (0x007FE000U)
#define BOOT_UART_CHUNK_BYTES    (4096U)

/**
  * @brief  Espera la secuencia de sincronizacion "QFLH" por UART durante timeoutMs.
  * @retval true si el PC inicio sesion de flasheo, false si expiro el tiempo.
  */
bool Boot_WaitForSync(UART_HandleTypeDef *pHuart, uint32_t timeoutMs);

/**
  * @brief  Ejecuta la recepcion, borrado, escritura y verificacion CRC-32 en W25Q64JV.
  * @retval true si la imagen completa se grabo y verifico sin errores.
  */
bool Boot_RunUartUpdater(UART_HandleTypeDef *pHuart, StorageManager_HandleTypeDef *pStorage);

#ifdef __cplusplus
}
#endif

#endif /* BOOT_QSPI_UART_H_ */
