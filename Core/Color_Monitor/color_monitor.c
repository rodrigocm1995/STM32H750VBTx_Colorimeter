/**
  ******************************************************************************
  * @file           : color_monitor.c
  * @brief          : Implementacion del monitor colorimetrico OPT4048 para
  *                   STM32H750 (I2C2 dedicado + persistencia QSPI W25Q64JV).
  ******************************************************************************
  */

#include "color_monitor.h"
#include "console_uart.h"
#include "i2c_bus.h"
#include <math.h>
#include <stddef.h>
#include <string.h>

/* Constantes estandar CIE 1931 / CIE L*a*b* (Iluminante D65 / Observador 2 deg) */
#define CM_D65_XN              (0.95047f)
#define CM_D65_YN              (1.00000f)
#define CM_D65_ZN              (1.08883f)
#define CM_D65_WHITE_X         (0.31271f)
#define CM_D65_WHITE_Y         (0.32902f)
#define CM_LAB_EPSILON         (0.008856451679f)
#define CM_LAB_KAPPA           (903.296296296f)
#define CM_MIN_CALIB_SPAN      (0.001f)

/* Registro persistente de calibracion W/K en Flash externa QSPI (sector 0x7FE000) */
#define CM_CALIB_MAGIC         (0x434D4331U) /* "CMC1": ColorMonitor Calib v1 */
#define CM_CALIB_VERSION       (1U)
#define CM_CALIB_FLAG_WHITE    (1U << 0)
#define CM_CALIB_FLAG_DARK     (1U << 1)

typedef struct
{
    uint32_t magic;
    uint32_t version;
    uint32_t flags;
    float    whiteX;
    float    whiteY;
    float    whiteZ;
    float    darkX;
    float    darkY;
    float    darkZ;
    uint32_t crc32;
} CM_CalibRecord_t;

_Static_assert((sizeof(CM_CalibRecord_t) % sizeof(uint32_t)) == 0U,
               "CM_CalibRecord_t debe ser multiplo exacto de 4 bytes");

/* Matriz de Correccion de Color 3x3 (CCM) con preservacion exacta de punto blanco D65 */
#define CM_ENABLE_CCM_3X3      (1U)

#if (CM_ENABLE_CCM_3X3 == 1U)
static const float s_ccm3x3[3][3] = {
    {  0.982669f,  0.000807f,  0.014387f },
    {  0.003159f,  1.018716f, -0.019946f },
    { -0.021964f, -0.012550f,  1.030699f }
};
#endif

/* ========================================================================== */
/* HELPERS DE COLORIMETRIA (FPU 32-bit)                                       */
/* ========================================================================== */

static float CM_ClampF(float v, float lo, float hi)
{
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

static float CM_LabF(float t)
{
    if (t > CM_LAB_EPSILON)
    {
        return cbrtf(t);
    }
    return ((CM_LAB_KAPPA * t) + 16.0f) / 116.0f;
}

static float CM_LinearToSrgb(float c)
{
    c = CM_ClampF(c, 0.0f, 1.0f);
    if (c <= 0.0031308f)
    {
        return 12.92f * c;
    }
    return (1.055f * powf(c, 1.0f / 2.4f)) - 0.055f;
}

static void CM_ScanI2CBus(I2C_HandleTypeDef *hi2c)
{
    Console_Printf("[OPT-I2C] Escaneando bus I2C2 (PB10/PB11, 7-bit: 0x08..0x77)...\r\n");
    uint8_t found = 0U;

    for (uint8_t addr = 0x08U; addr <= 0x77U; addr++)
    {
        if (I2C_Bus_IsDeviceReady(hi2c, addr, 2U, 10U) == HAL_OK)
        {
            Console_Printf(" -> Dispositivo I2C2 detectado: 7-bit 0x%02X (8-bit HAL: 0x%02X)\r\n",
                           (unsigned int)addr, (unsigned int)(addr << 1U));
            found++;
        }
    }

    if (found == 0U)
    {
        Console_Printf("[OPT-I2C] AVISO: Ningun dispositivo respondio en I2C2 (revisar PB10/PB11/pull-ups).\r\n");
    }
}

static void CM_ProcessColor(ColorMonitor_HandleTypeDef *hMon,
                            const OPT4048_ColorData_TypeDef *raw)
{
    float rawX = (float)raw->X;
    float rawY = (float)raw->Y;
    float rawZ = (float)raw->Z;

    /* 1. Compensacion de offset de oscuridad (Calib K) */
    float corrX = rawX - hMon->darkX;
    float corrY = rawY - hMon->darkY;
    float corrZ = rawZ - hMon->darkZ;
    if (corrX < 0.0f) corrX = 0.0f;
    if (corrY < 0.0f) corrY = 0.0f;
    if (corrZ < 0.0f) corrZ = 0.0f;

    /* 2. Normalizacion a triestimulos D65 (Calib W vectorial o respaldo por whiteRefY) */
    float Xn = 0.0f;
    float Yn = 0.0f;
    float Zn = 0.0f;

    float spanX = hMon->whiteX - hMon->darkX;
    float spanY = hMon->whiteY - hMon->darkY;
    float spanZ = hMon->whiteZ - hMon->darkZ;

    if (hMon->isWhiteCalibrated &&
        spanX > CM_MIN_CALIB_SPAN &&
        spanY > CM_MIN_CALIB_SPAN &&
        spanZ > CM_MIN_CALIB_SPAN)
    {
        float xNorm = CM_ClampF(corrX / spanX, 0.0f, 1.2f) * CM_D65_XN;
        float yNorm = CM_ClampF(corrY / spanY, 0.0f, 1.2f) * CM_D65_YN;
        float zNorm = CM_ClampF(corrZ / spanZ, 0.0f, 1.2f) * CM_D65_ZN;

#if (CM_ENABLE_CCM_3X3 == 1U)
        Xn = CM_ClampF((s_ccm3x3[0][0] * xNorm) + (s_ccm3x3[0][1] * yNorm) + (s_ccm3x3[0][2] * zNorm), 0.0f, 1.2f);
        Yn = CM_ClampF((s_ccm3x3[1][0] * xNorm) + (s_ccm3x3[1][1] * yNorm) + (s_ccm3x3[1][2] * zNorm), 0.0f, 1.2f);
        Zn = CM_ClampF((s_ccm3x3[2][0] * xNorm) + (s_ccm3x3[2][1] * yNorm) + (s_ccm3x3[2][2] * zNorm), 0.0f, 1.4f);
#else
        Xn = xNorm;
        Yn = yNorm;
        Zn = zNorm;
#endif
    }
    else
    {
        float refY = (hMon->pInit->whiteRefY > 0.0f) ? hMon->pInit->whiteRefY : 100.0f;
        float yRel = CM_ClampF((float)raw->lux / refY, 0.0f, 1.0f);
        float rx   = (float)raw->x;
        float ry   = (float)raw->y;

        if (ry > 1e-4f && yRel > 0.0f)
        {
            float invY = yRel / ry;
            Xn = CM_ClampF(rx * invY, 0.0f, 1.2f);
            Yn = yRel;
            Zn = CM_ClampF((1.0f - rx - ry) * invY, 0.0f, 1.4f);
        }
    }

    /* 3. Coordenadas cromaticas CIE 1931 (x, y) y Reflectancia Y% */
    float sumXYZ = Xn + Yn + Zn;
    float cieX   = CM_D65_WHITE_X;
    float cieY   = CM_D65_WHITE_Y;
    if (sumXYZ > 1e-5f)
    {
        cieX = Xn / sumXYZ;
        cieY = Yn / sumXYZ;
    }

    float yPct = CM_ClampF(Yn, 0.0f, 1.0f) * 100.0f;

    /* 4. Calculo directo de CIE L*a*b* (D65 / 2 deg) */
    float fx   = CM_LabF(CM_ClampF(Xn / CM_D65_XN, 0.0f, 1.0f));
    float fy   = CM_LabF(CM_ClampF(Yn / CM_D65_YN, 0.0f, 1.0f));
    float fz   = CM_LabF(CM_ClampF(Zn / CM_D65_ZN, 0.0f, 1.0f));
    float labL = (116.0f * fy) - 16.0f;
    float labA = 500.0f * (fx - fy);
    float labB = 200.0f * (fy - fz);

    /* 5. Conversion CIE XYZ (D65) -> sRGB lineal -> gamma IEC 61966-2-1 */
    float rLin = ( 3.2404542f * Xn) - (1.5371385f * Yn) - (0.4985314f * Zn);
    float gLin = (-0.9692660f * Xn) + (1.8760108f * Yn) + (0.0415560f * Zn);
    float bLin = ( 0.0556434f * Xn) - (0.2040259f * Yn) + (1.0572252f * Zn);

    float rNorm = CM_LinearToSrgb(rLin);
    float gNorm = CM_LinearToSrgb(gLin);
    float bNorm = CM_LinearToSrgb(bLin);

    /* 6. Almacenar resultados */
    hMon->data.lux          = (float)raw->lux;
    hMon->data.reflectanceY = yPct;
    hMon->data.cct          = (float)raw->cct;
    hMon->data.x            = cieX;
    hMon->data.y            = cieY;
    hMon->data.X            = Xn;
    hMon->data.Y            = Yn;
    hMon->data.Z            = Zn;
    hMon->data.labL         = labL;
    hMon->data.labA         = labA;
    hMon->data.labB         = labB;
    hMon->data.r_norm       = rNorm;
    hMon->data.g_norm       = gNorm;
    hMon->data.b_norm       = bNorm;
    hMon->data.r            = (uint8_t)(rNorm * 255.0f + 0.5f);
    hMon->data.g            = (uint8_t)(gNorm * 255.0f + 0.5f);
    hMon->data.b            = (uint8_t)(bNorm * 255.0f + 0.5f);
    hMon->data.isOverload   = OPT4048_IsOverloadFlagSet(&hMon->opt4048);

    /* 7. Busqueda del color Pantone mas cercano (3,656 entradas en Flash QSPI XIP) */
    Pantone_FindClosest(labL, labA, labB, &hMon->data.pantone);
}

/* ========================================================================== */
/* PERSISTENCIA DE CALIBRACION W/K EN FLASH EXTERNA QSPI (W25Q64JV)           */
/* ========================================================================== */

static uint32_t CM_CalcCrc32(const void *data, size_t len)
{
    const uint8_t *bytes = (const uint8_t *)data;
    uint32_t crc = 0xFFFFFFFFU;

    for (size_t i = 0U; i < len; i++)
    {
        crc ^= (uint32_t)bytes[i];
        for (uint8_t bit = 0U; bit < 8U; bit++)
        {
            if ((crc & 1U) != 0U)
            {
                crc = (crc >> 1) ^ 0xEDB88320U;
            }
            else
            {
                crc >>= 1;
            }
        }
    }
    return ~crc;
}

static bool CM_LoadCalibFromQspi(ColorMonitor_HandleTypeDef *hMon)
{
    if (hMon->pStorage == NULL || !hMon->pStorage->isReady)
    {
        return false;
    }

    CM_CalibRecord_t rec;
    memset(&rec, 0, sizeof(rec));
    if (StorageManager_ReadCalib(hMon->pStorage, &rec, (uint32_t)sizeof(rec)) != W25Q64_OK)
    {
        return false;
    }

    if (rec.magic != CM_CALIB_MAGIC || rec.version != CM_CALIB_VERSION)
    {
        return false;
    }

    uint32_t expectedCrc = CM_CalcCrc32(&rec, sizeof(rec) - sizeof(uint32_t));
    if (rec.crc32 != expectedCrc)
    {
        Console_Printf("[QSPI-CALIB] Registro corrupto (CRC invalido), ignorando.\r\n");
        return false;
    }

    if (!isfinite(rec.whiteX) || !isfinite(rec.whiteY) || !isfinite(rec.whiteZ) ||
        !isfinite(rec.darkX)  || !isfinite(rec.darkY)  || !isfinite(rec.darkZ))
    {
        return false;
    }

    if ((rec.flags & CM_CALIB_FLAG_DARK) != 0U)
    {
        hMon->darkX            = rec.darkX;
        hMon->darkY            = rec.darkY;
        hMon->darkZ            = rec.darkZ;
        hMon->isDarkCalibrated = true;
    }

    if (((rec.flags & CM_CALIB_FLAG_WHITE) != 0U) &&
        (rec.whiteX - hMon->darkX) > CM_MIN_CALIB_SPAN &&
        (rec.whiteY - hMon->darkY) > CM_MIN_CALIB_SPAN &&
        (rec.whiteZ - hMon->darkZ) > CM_MIN_CALIB_SPAN)
    {
        hMon->whiteX            = rec.whiteX;
        hMon->whiteY            = rec.whiteY;
        hMon->whiteZ            = rec.whiteZ;
        hMon->isWhiteCalibrated = true;
    }

    return (hMon->isDarkCalibrated || hMon->isWhiteCalibrated);
}

static bool CM_SaveCalibToQspi(const ColorMonitor_HandleTypeDef *hMon)
{
    if (hMon->pStorage == NULL || !hMon->pStorage->isReady)
    {
        return false;
    }

    CM_CalibRecord_t rec;
    memset(&rec, 0, sizeof(rec));

    rec.magic   = CM_CALIB_MAGIC;
    rec.version = CM_CALIB_VERSION;
    rec.flags   = (hMon->isWhiteCalibrated ? CM_CALIB_FLAG_WHITE : 0U) |
                  (hMon->isDarkCalibrated  ? CM_CALIB_FLAG_DARK  : 0U);
    rec.whiteX  = hMon->whiteX;
    rec.whiteY  = hMon->whiteY;
    rec.whiteZ  = hMon->whiteZ;
    rec.darkX   = hMon->darkX;
    rec.darkY   = hMon->darkY;
    rec.darkZ   = hMon->darkZ;
    rec.crc32   = CM_CalcCrc32(&rec, sizeof(rec) - sizeof(uint32_t));

    W25Q64_StatusTypeDef st = StorageManager_WriteCalib(hMon->pStorage, &rec, (uint32_t)sizeof(rec));
    if (st != W25Q64_OK)
    {
        Console_Printf("[QSPI-CALIB] ERROR al guardar en W25Q64JV @ 0x%06lX (Cod: 0x%02X, solo en RAM).\r\n",
                       (unsigned long)hMon->pStorage->pInit->calibSectorAddr, (unsigned int)st);
        return false;
    }

    Console_Printf("[QSPI-CALIB] Guardado y verificado en W25Q64JV @ 0x%06lX (W:%c K:%c).\r\n",
                   (unsigned long)hMon->pStorage->pInit->calibSectorAddr,
                   hMon->isWhiteCalibrated ? '1' : '0',
                   hMon->isDarkCalibrated  ? '1' : '0');
    return true;
}

/* ========================================================================== */
/* API PUBLICA DEL MONITOR DE COLOR                                           */
/* ========================================================================== */

Sensor_StatusTypeDef ColorMonitor_Init(ColorMonitor_HandleTypeDef *hMon,
                                       const ColorMonitor_InitTypeDef *pInit,
                                       StorageManager_HandleTypeDef *pStorage)
{
    if (hMon == NULL || pInit == NULL || pInit->hi2c == NULL)
    {
        return SENSOR_ERR_PARAM;
    }

    memset(hMon, 0, sizeof(*hMon));
    hMon->pInit    = pInit;
    hMon->pStorage = pStorage;

    Console_Printf("[OPT4048] Inicializando sensor colorimetrico sobre I2C2 (0x%02X)...\r\n",
                   (unsigned int)pInit->devAddress);
    CM_ScanI2CBus(pInit->hi2c);

    Sensor_StatusTypeDef status = OPT4048_Init(&hMon->opt4048, pInit->hi2c, pInit->devAddress);
    if (status != SENSOR_OK)
    {
        Console_Printf("[OPT4048] ERROR en OPT4048_Init: %s (Cod: 0x%02X)\r\n",
                       Sensor_GetStatusString(status), (unsigned int)status);
        return status;
    }

    uint16_t devId = 0U;
    (void)OPT4048_GetDeviceID(&hMon->opt4048, &devId);

    status = OPT4048_SetRange(&hMon->opt4048, pInit->range);
    if (status != SENSOR_OK) return status;

    status = OPT4048_SetConvTime(&hMon->opt4048, pInit->convTime);
    if (status != SENSOR_OK) return status;

    status = OPT4048_SetMode(&hMon->opt4048, OPT4048_MODE_CONTINUOUS);
    if (status != SENSOR_OK) return status;

    status = OPT4048_SetSRGBMode(&hMon->opt4048, OPT4048_SRGB_MODE_LUMINANCE, (double)pInit->whiteRefY);
    if (status != SENSOR_OK) return status;

    if (CM_LoadCalibFromQspi(hMon))
    {
        Console_Printf("[QSPI-CALIB] Calibracion restaurada (W:%c K:%c) | W=(%.1f, %.1f, %.1f) | K=(%.3f, %.3f, %.3f)\r\n",
                       hMon->isWhiteCalibrated ? '1' : '0',
                       hMon->isDarkCalibrated  ? '1' : '0',
                       (double)hMon->whiteX, (double)hMon->whiteY, (double)hMon->whiteZ,
                       (double)hMon->darkX,  (double)hMon->darkY,  (double)hMon->darkZ);
    }
    else
    {
        Console_Printf("[QSPI-CALIB] Sin calibracion previa en W25Q64JV (usando respaldo %.0f Lux).\r\n",
                       (double)pInit->whiteRefY);
    }

    hMon->isReady = true;
    Console_Printf("[OPT4048] OK | DeviceID=0x%04X | Addr=0x%02X | Pantone=%u | CCM 3x3=%s | Periodo=%lu ms\r\n",
                   (unsigned int)devId,
                   (unsigned int)pInit->devAddress,
                   (unsigned int)Pantone_GetCatalogCount(),
                   (CM_ENABLE_CCM_3X3 == 1U) ? "ON" : "OFF",
                   (unsigned long)pInit->samplePeriodMs);

    return SENSOR_OK;
}

bool ColorMonitor_Task(ColorMonitor_HandleTypeDef *hMon)
{
    if (hMon == NULL || !hMon->isReady)
    {
        return false;
    }

    uint32_t currentTick = HAL_GetTick();
    if ((currentTick - hMon->lastTick) < hMon->pInit->samplePeriodMs)
    {
        return false;
    }

    OPT4048_ColorData_TypeDef rawData;
    Sensor_StatusTypeDef status = OPT4048_GetColorData(&hMon->opt4048, &rawData);

    if (status == SENSOR_OK)
    {
        hMon->lastTick       = currentTick;
        hMon->lastRawX       = (float)rawData.X;
        hMon->lastRawY       = (float)rawData.Y;
        hMon->lastRawZ       = (float)rawData.Z;
        hMon->hasValidSample = true;
        hMon->sampleCount++;

        CM_ProcessColor(hMon, &rawData);

        Console_Printf("[OPT4048 #%lu] Lux=%7.1f | Y=%.1f%% | Lab=(%.1f,%+.1f,%+.1f) | #%02X%02X%02X | Pantone: %s (dE=%.2f, %u%%)%s\r\n",
                       (unsigned long)hMon->sampleCount,
                       (double)hMon->data.lux,
                       (double)hMon->data.reflectanceY,
                       (double)hMon->data.labL,
                       (double)hMon->data.labA,
                       (double)hMon->data.labB,
                       (unsigned int)hMon->data.r,
                       (unsigned int)hMon->data.g,
                       (unsigned int)hMon->data.b,
                       (hMon->data.pantone.code != NULL) ? hMon->data.pantone.code : "-",
                       (double)hMon->data.pantone.deltaE,
                       (unsigned int)hMon->data.pantone.matchPct,
                       hMon->data.isOverload ? " [OVERLOAD]" : "");
        return true;
    }
    else if (status == SENSOR_ERR_BUSY)
    {
        if (hMon->pInit->samplePeriodMs > 20U)
        {
            hMon->lastTick = currentTick - (hMon->pInit->samplePeriodMs - 20U);
        }
    }
    else
    {
        hMon->lastTick = currentTick;
        Console_Printf("[OPT4048] ERROR: %s (Cod: 0x%02X)\r\n",
                       Sensor_GetStatusString(status), (unsigned int)status);
    }

    return false;
}

const ColorMonitor_DataTypeDef *ColorMonitor_GetData(const ColorMonitor_HandleTypeDef *hMon)
{
    return (hMon != NULL) ? &hMon->data : NULL;
}

Sensor_StatusTypeDef ColorMonitor_CalibrateWhite(ColorMonitor_HandleTypeDef *hMon)
{
    if (hMon == NULL || !hMon->isReady || !hMon->hasValidSample)
    {
        return SENSOR_ERR_PARAM;
    }

    if ((hMon->lastRawX - hMon->darkX) <= CM_MIN_CALIB_SPAN ||
        (hMon->lastRawY - hMon->darkY) <= CM_MIN_CALIB_SPAN ||
        (hMon->lastRawZ - hMon->darkZ) <= CM_MIN_CALIB_SPAN)
    {
        return SENSOR_ERR_PARAM;
    }

    hMon->whiteX            = hMon->lastRawX;
    hMon->whiteY            = hMon->lastRawY;
    hMon->whiteZ            = hMon->lastRawZ;
    hMon->isWhiteCalibrated = true;

    Console_Printf("[CALIB W] Blanco vectorial D65: Lux=%.1f | W=(%.2f, %.2f, %.2f)\r\n",
                   (double)hMon->data.lux,
                   (double)hMon->whiteX, (double)hMon->whiteY, (double)hMon->whiteZ);
    (void)OPT4048_CalibrateWhiteReference(&hMon->opt4048);
    (void)CM_SaveCalibToQspi(hMon);
    return SENSOR_OK;
}

Sensor_StatusTypeDef ColorMonitor_CalibrateDark(ColorMonitor_HandleTypeDef *hMon)
{
    if (hMon == NULL || !hMon->isReady || !hMon->hasValidSample)
    {
        return SENSOR_ERR_PARAM;
    }

    hMon->darkX            = hMon->lastRawX;
    hMon->darkY            = hMon->lastRawY;
    hMon->darkZ            = hMon->lastRawZ;
    hMon->isDarkCalibrated = true;

    Console_Printf("[CALIB K] Offset de oscuridad: Lux=%.2f | K=(%.4f, %.4f, %.4f)\r\n",
                   (double)hMon->data.lux,
                   (double)hMon->darkX, (double)hMon->darkY, (double)hMon->darkZ);
    (void)CM_SaveCalibToQspi(hMon);
    return SENSOR_OK;
}
