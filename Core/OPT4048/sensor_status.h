/**
  * @file           : sensor_status.h
  * @brief          : Unified return codes and status enumeration for the sensor driver suite (I2C/SPI).
  * @details        : Common abstraction layer decoupling sensor drivers from specific silicon
  *                   and proprietary HALs (STM32 HAL, ESP-IDF, Arduino, Zephyr RTOS, etc.).
  */

#ifndef SENSOR_STATUS_H_
#define SENSOR_STATUS_H_

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>
#include "main.h"

/**
  * @brief Canonical status enumeration for the entire sensor suite.
  */
typedef enum
{
    SENSOR_OK           = 0x00, /* Operation completed successfully, valid data acquired */
    SENSOR_ERR_PARAM    = 0x01, /* Null pointer or parameter out of valid physical range */
    SENSOR_ERR_COMM     = 0x02, /* Physical bus communication failure (NACK, bus stuck, noise) */
    SENSOR_ERR_TIMEOUT  = 0x03, /* Communication or conversion timeout */
    SENSOR_ERR_DEV_ID   = 0x04, /* Device or Manufacturer ID mismatch (unexpected device) */
    SENSOR_ERR_BUSY     = 0x05, /* Sensor is actively performing an internal conversion */
    SENSOR_ERR_OVERFLOW = 0x06  /* Range overflow, ADC saturation, or mathematical calculation overflow */
} Sensor_StatusTypeDef;

/**
  * @brief  Converts a Sensor_StatusTypeDef code to a human-readable English string.
  * @param  status Status code of type Sensor_StatusTypeDef.
  * @retval Constant descriptive string in English.
  */
static inline const char* Sensor_GetStatusString(Sensor_StatusTypeDef status)
{
    switch (status)
    {
        case SENSOR_OK:           return "OK";
        case SENSOR_ERR_PARAM:    return "ERROR: Null pointer or parameter out of range";
        case SENSOR_ERR_COMM:     return "ERROR: Bus communication failure";
        case SENSOR_ERR_TIMEOUT:  return "ERROR: Operation timed out";
        case SENSOR_ERR_DEV_ID:   return "ERROR: Device ID mismatch / Sensor not detected";
        case SENSOR_ERR_BUSY:     return "WARNING: Sensor busy converting";
        case SENSOR_ERR_OVERFLOW: return "WARNING: Measurement overflow or saturation";
        default:                  return "ERROR: Unknown status";
    }
}

/**
  * @brief  Map STM32 HAL status codes to canonical Sensor_StatusTypeDef.
  * @param  halStatus Standard HAL status returned by STM32 HAL / I2C_Bus.
  * @retval Standardized Sensor_StatusTypeDef code.
  */
static inline Sensor_StatusTypeDef Sensor_MapHalStatus(HAL_StatusTypeDef halStatus)
{
    switch (halStatus)
    {
        case HAL_OK:      return SENSOR_OK;
        case HAL_TIMEOUT: return SENSOR_ERR_TIMEOUT;
        case HAL_BUSY:    return SENSOR_ERR_COMM;
        case HAL_ERROR:
        default:          return SENSOR_ERR_COMM;
    }
}

#ifdef __cplusplus
}
#endif

#endif /* SENSOR_STATUS_H_ */
