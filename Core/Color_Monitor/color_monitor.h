/**
  ******************************************************************************
  * @file           : color_monitor.h
  * @brief          : Gestor de colorimetria reflectiva y emisiva OPT4048
  *                   con persistencia de calibracion W/K en QSPI W25Q64JV.
  ******************************************************************************
  */

#ifndef COLOR_MONITOR_H_
#define COLOR_MONITOR_H_

#include "main.h"
#include "OPT4048.h"
#include "pantone_lut.h"
#include "sensor_status.h"
#include "storage_manager.h"
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
  * @brief Metricas colorimetricas procesadas en tiempo real (FPU float 32-bit).
  */
typedef struct
{
    float    lux;           /* Iluminancia fotopica bruta en Lux */
    float    reflectanceY;  /* Reflectancia luminosa relativa Y% (0.0f - 100.0f) */
    float    cct;           /* Temperatura de color correlacionada en Kelvin (McCamy) */
    float    x;             /* Coordenada cromatica CIE 1931 x */
    float    y;             /* Coordenada cromatica CIE 1931 y */
    float    X;             /* Triestimulo CIE X normalizado D65 (0.0f - 0.95047f) */
    float    Y;             /* Triestimulo CIE Y normalizado D65 (0.0f - 1.00000f) */
    float    Z;             /* Triestimulo CIE Z normalizado D65 (0.0f - 1.08883f) */
    float    labL;          /* CIE L* luminosidad (0.0f - 100.0f, D65 / 2 deg) */
    float    labA;          /* CIE a* eje verde-rojo (-128.0f .. +128.0f) */
    float    labB;          /* CIE b* eje azul-amarillo (-128.0f .. +128.0f) */
    uint8_t  r;             /* Componente sRGB Red (0 - 255) */
    uint8_t  g;             /* Componente sRGB Green (0 - 255) */
    uint8_t  b;             /* Componente sRGB Blue (0 - 255) */
    float                 r_norm;        /* Componente sRGB Red normalizado (0.0f - 1.0f) */
    float                 g_norm;        /* Componente sRGB Green normalizado (0.0f - 1.0f) */
    float                 b_norm;        /* Componente sRGB Blue normalizado (0.0f - 1.0f) */
    Pantone_MatchResult_t pantone;       /* Coincidencia Pantone mas cercana (CIE76 Delta-E) */
    bool                  isOverload;    /* Indicador de saturacion optica / sobrecarga */
} ColorMonitor_DataTypeDef;

/**
  * @brief Configuracion estatica del monitor de color (.rodata en Flash).
  */
typedef struct
{
    I2C_HandleTypeDef        *hi2c;           /* Puntero al periferico HAL I2C (ej. &hi2c2) */
    uint8_t                   devAddress;     /* Direccion I2C 7-bit canonica (ej. 0x44) */
    uint32_t                  samplePeriodMs; /* Periodo de muestreo en milisegundos */
    OPT4048_Range_TypeDef     range;          /* Rango de escala completa (OPT4048_RANGE_AUTO) */
    OPT4048_ConvTime_TypeDef  convTime;       /* Tiempo de integracion por canal */
    float                     whiteRefY;      /* Luminancia de respaldo en Lux antes de Calib W */
} ColorMonitor_InitTypeDef;

/**
  * @brief Handle dinamico del monitor de color en tiempo de ejecucion (RAM).
  */
typedef struct
{
    const ColorMonitor_InitTypeDef *pInit;             /* Configuracion estatica inyectada */
    StorageManager_HandleTypeDef   *pStorage;          /* Persistencia QSPI opcional (sector 0x7FE000) */
    OPT4048_HandleTypeDef           opt4048;           /* Driver de bajo nivel OPT4048 */
    ColorMonitor_DataTypeDef        data;              /* Ultimas metricas procesadas */
    uint32_t                        lastTick;          /* Timestamp de la ultima lectura valida */
    uint32_t                        sampleCount;       /* Contador de muestras validas (CRC OK) */
    float                           lastRawX;          /* Ultimo triestimulo X crudo */
    float                           lastRawY;          /* Ultimo triestimulo Y crudo */
    float                           lastRawZ;          /* Ultimo triestimulo Z crudo */
    float                           whiteX;            /* Referencia blanca calibrada X (Calib W) */
    float                           whiteY;            /* Referencia blanca calibrada Y (Calib W) */
    float                           whiteZ;            /* Referencia blanca calibrada Z (Calib W) */
    float                           darkX;             /* Offset de oscuridad calibrado X (Calib K) */
    float                           darkY;             /* Offset de oscuridad calibrado Y (Calib K) */
    float                           darkZ;             /* Offset de oscuridad calibrado Z (Calib K) */
    bool                            isReady;           /* Flag de inicializacion exitosa */
    bool                            hasValidSample;    /* Flag de al menos una muestra valida */
    bool                            isWhiteCalibrated; /* Flag de calibracion W activa */
    bool                            isDarkCalibrated;  /* Flag de calibracion K activa */
} ColorMonitor_HandleTypeDef;

/* ========================================================================== */
/* API PUBLICA                                                                */
/* ========================================================================== */

Sensor_StatusTypeDef            ColorMonitor_Init(ColorMonitor_HandleTypeDef *hMon,
                                                  const ColorMonitor_InitTypeDef *pInit,
                                                  StorageManager_HandleTypeDef *pStorage);
bool                            ColorMonitor_Task(ColorMonitor_HandleTypeDef *hMon);
const ColorMonitor_DataTypeDef *ColorMonitor_GetData(const ColorMonitor_HandleTypeDef *hMon);
Sensor_StatusTypeDef            ColorMonitor_CalibrateWhite(ColorMonitor_HandleTypeDef *hMon);
Sensor_StatusTypeDef            ColorMonitor_CalibrateDark(ColorMonitor_HandleTypeDef *hMon);

#ifdef __cplusplus
}
#endif

#endif /* COLOR_MONITOR_H_ */
