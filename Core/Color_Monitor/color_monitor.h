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
  * @brief Modo de medicion colorimetrico activo.
  */
typedef enum
{
    COLOR_MONITOR_MODE_REFLECTIVE = 0U, /* Superficies (Calib W/K + CCM 3x3 + Lab + Pantone) */
    COLOR_MONITOR_MODE_EMISSIVE   = 1U  /* Fuentes de luz (Lux Min/Max + CCT + CIE xyz + sRGB LUM/CHR) */
} ColorMonitor_ModeTypeDef;

/**
  * @brief Metricas colorimetricas procesadas en tiempo real (FPU float 32-bit).
  */
typedef struct
{
    float    lux;           /* Iluminancia fotopica bruta en Lux */
    float    luxMin;        /* Iluminancia minima acumulada en modo emisivo */
    float    luxMax;        /* Iluminancia maxima acumulada en modo emisivo */
    float    reflectanceY;  /* Reflectancia luminosa relativa Y% (0.0f - 100.0f) */
    float    cct;           /* Temperatura de color correlacionada en Kelvin (McCamy) */
    float    x;             /* Coordenada cromatica CIE 1931 x */
    float    y;             /* Coordenada cromatica CIE 1931 y */
    float    z;             /* Coordenada cromatica CIE 1931 z (1 - x - y) */
    float    X;             /* Triestimulo CIE X (D65 en reflectivo, crudo en emisivo) */
    float    Y;             /* Triestimulo CIE Y (D65 en reflectivo, crudo en emisivo) */
    float    Z;             /* Triestimulo CIE Z (D65 en reflectivo, crudo en emisivo) */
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
    uint32_t                        i2cErrorCount;     /* Contador de errores de bus I2C2 */
    uint16_t                        deviceId;          /* Device ID leido del OPT4048 (0x0821) */
    OPT4048_ConvTime_TypeDef        convTime;          /* Tiempo de integracion activo (0..11) */
    float                           lastRawX;          /* Ultimo triestimulo X crudo */
    float                           lastRawY;          /* Ultimo triestimulo Y crudo */
    float                           lastRawZ;          /* Ultimo triestimulo Z crudo */
    float                           whiteX;            /* Referencia blanca calibrada X (Calib W) */
    float                           whiteY;            /* Referencia blanca calibrada Y (Calib W) */
    float                           whiteZ;            /* Referencia blanca calibrada Z (Calib W) */
    float                           whiteLux;          /* Iluminancia registrada durante Calib W */
    float                           darkX;             /* Offset de oscuridad calibrado X (Calib K) */
    float                           darkY;             /* Offset de oscuridad calibrado Y (Calib K) */
    float                           darkZ;             /* Offset de oscuridad calibrado Z (Calib K) */
    float                           darkLux;           /* Iluminancia registrada durante Calib K */
    ColorMonitor_ModeTypeDef        mode;              /* Modo operativo activo (Reflectivo / Emisivo) */
    OPT4048_SRGB_Mode_TypeDef       emissiveSrgbMode;  /* Modo sRGB en emisivo (LUMINANCE / CHROMATICITY) */
    float                           emissiveWhiteRefY; /* Referencia escalar blanca en Lux para modo emisivo */
    uint8_t                         savedBrightness;   /* Brillo PWM persistido en QSPI (0 = no definido) */
    bool                            ccmEnabled;        /* Habilitacion dinamica de matriz CCM 3x3 */
    bool                            isQspiCalibValid;  /* True si registro en QSPI tiene CRC-32 valido */
    bool                            hasEmissiveStats;  /* Flag de inicializacion de estadisticas Lux Min/Max */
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
void                            ColorMonitor_SetMode(ColorMonitor_HandleTypeDef *hMon,
                                                     ColorMonitor_ModeTypeDef mode);
ColorMonitor_ModeTypeDef        ColorMonitor_GetMode(const ColorMonitor_HandleTypeDef *hMon);
Sensor_StatusTypeDef            ColorMonitor_SetSrgbMode(ColorMonitor_HandleTypeDef *hMon,
                                                         OPT4048_SRGB_Mode_TypeDef srgbMode);
Sensor_StatusTypeDef            ColorMonitor_SetConvTime(ColorMonitor_HandleTypeDef *hMon,
                                                         OPT4048_ConvTime_TypeDef convTime);
OPT4048_ConvTime_TypeDef        ColorMonitor_GetConvTime(const ColorMonitor_HandleTypeDef *hMon);
void                            ColorMonitor_SetCcmEnabled(ColorMonitor_HandleTypeDef *hMon, bool enabled);
bool                            ColorMonitor_IsCcmEnabled(const ColorMonitor_HandleTypeDef *hMon);
void                            ColorMonitor_SetSavedBrightness(ColorMonitor_HandleTypeDef *hMon, uint8_t brightness);
uint8_t                         ColorMonitor_GetSavedBrightness(const ColorMonitor_HandleTypeDef *hMon, uint8_t fallback);
Sensor_StatusTypeDef            ColorMonitor_CalibrateWhite(ColorMonitor_HandleTypeDef *hMon);
Sensor_StatusTypeDef            ColorMonitor_CalibrateDark(ColorMonitor_HandleTypeDef *hMon);
Sensor_StatusTypeDef            ColorMonitor_ResetCalibration(ColorMonitor_HandleTypeDef *hMon);
Sensor_StatusTypeDef            ColorMonitor_CalibrateEmissiveWhite(ColorMonitor_HandleTypeDef *hMon);
void                            ColorMonitor_ResetEmissiveStats(ColorMonitor_HandleTypeDef *hMon);

#ifdef __cplusplus
}
#endif

#endif /* COLOR_MONITOR_H_ */
