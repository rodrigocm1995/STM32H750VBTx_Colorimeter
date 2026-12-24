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

/* Registro persistente de calibracion W/K y ajustes en Flash externa QSPI (sector 0x7FE000) */
#define CM_CALIB_MAGIC_V1      (0x434D4331U) /* "CMC1": ColorMonitor Calib v1 (legado) */
#define CM_CALIB_VERSION_V1    (1U)
#define CM_CALIB_MAGIC_V2      (0x434D4332U) /* "CMC2": ColorMonitor Calib + Settings v2 */
#define CM_CALIB_VERSION_V2    (2U)
#define CM_CALIB_FLAG_WHITE    (1U << 0)
#define CM_CALIB_FLAG_DARK     (1U << 1)
#define CM_CALIB_FLAG_SETTINGS (1U << 2)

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
} CM_CalibRecordV1_t;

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
    float    whiteLux;
    float    darkLux;
    uint8_t  brightness;
    uint8_t  convTime;
    uint8_t  ccmEnabled;
    uint8_t  reserved;
    uint32_t crc32;
} CM_CalibRecord_t;

_Static_assert((sizeof(CM_CalibRecord_t) % sizeof(uint32_t)) == 0U,
               "CM_CalibRecord_t debe ser multiplo exacto de 4 bytes");

/* Matriz de Correccion de Color 3x3 (CCM) con preservacion exacta de punto blanco D65 */
static const float s_ccm3x3[3][3] = {
    {  0.982669f,  0.000807f,  0.014387f },
    {  0.003159f,  1.018716f, -0.019946f },
    { -0.021964f, -0.012550f,  1.030699f }
};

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

static void CM_ProcessEmissiveColor(ColorMonitor_HandleTypeDef *hMon,
                                    const OPT4048_ColorData_TypeDef *raw)
{
    float lux = (float)raw->lux;

    if (!hMon->hasEmissiveStats)
    {
        hMon->data.luxMin      = lux;
        hMon->data.luxMax      = lux;
        hMon->hasEmissiveStats = true;
    }
    else
    {
        if (lux < hMon->data.luxMin) hMon->data.luxMin = lux;
        if (lux > hMon->data.luxMax) hMon->data.luxMax = lux;
    }

    hMon->data.lux          = lux;
    hMon->data.reflectanceY = 0.0f;
    hMon->data.cct          = (float)raw->cct;
    hMon->data.x            = (float)raw->x;
    hMon->data.y            = (float)raw->y;
    hMon->data.z            = (float)raw->z;
    hMon->data.X            = (float)raw->X;
    hMon->data.Y            = (float)raw->Y;
    hMon->data.Z            = (float)raw->Z;
    hMon->data.r            = raw->r;
    hMon->data.g            = raw->g;
    hMon->data.b            = raw->b;
    hMon->data.r_norm       = raw->r_norm;
    hMon->data.g_norm       = raw->g_norm;
    hMon->data.b_norm       = raw->b_norm;
    hMon->data.isOverload   = OPT4048_IsOverloadFlagSet(&hMon->opt4048);
}

static void CM_ProcessColor(ColorMonitor_HandleTypeDef *hMon,
                            const OPT4048_ColorData_TypeDef *raw)
{
    if (hMon->mode == COLOR_MONITOR_MODE_EMISSIVE)
    {
        CM_ProcessEmissiveColor(hMon, raw);
        return;
    }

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

        if (hMon->ccmEnabled)
        {
            Xn = CM_ClampF((s_ccm3x3[0][0] * xNorm) + (s_ccm3x3[0][1] * yNorm) + (s_ccm3x3[0][2] * zNorm), 0.0f, 1.2f);
            Yn = CM_ClampF((s_ccm3x3[1][0] * xNorm) + (s_ccm3x3[1][1] * yNorm) + (s_ccm3x3[1][2] * zNorm), 0.0f, 1.2f);
            Zn = CM_ClampF((s_ccm3x3[2][0] * xNorm) + (s_ccm3x3[2][1] * yNorm) + (s_ccm3x3[2][2] * zNorm), 0.0f, 1.4f);
        }
        else
        {
            Xn = xNorm;
            Yn = yNorm;
            Zn = zNorm;
        }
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
    hMon->data.z            = CM_ClampF(1.0f - cieX - cieY, 0.0f, 1.0f);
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

    if (rec.magic == CM_CALIB_MAGIC_V2 && rec.version == CM_CALIB_VERSION_V2)
    {
        uint32_t expectedCrc = CM_CalcCrc32(&rec, sizeof(rec) - sizeof(uint32_t));
        if (rec.crc32 != expectedCrc)
        {
            Console_Printf("[QSPI-CALIB] Registro v2 corrupto (CRC invalido), ignorando.\r\n");
            return false;
        }

        if (!isfinite(rec.whiteX) || !isfinite(rec.whiteY) || !isfinite(rec.whiteZ) ||
            !isfinite(rec.darkX)  || !isfinite(rec.darkY)  || !isfinite(rec.darkZ))
        {
            return false;
        }

        hMon->isQspiCalibValid = true;

        if ((rec.flags & CM_CALIB_FLAG_DARK) != 0U)
        {
            hMon->darkX            = rec.darkX;
            hMon->darkY            = rec.darkY;
            hMon->darkZ            = rec.darkZ;
            hMon->darkLux          = isfinite(rec.darkLux) ? rec.darkLux : 0.0f;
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
            hMon->whiteLux          = isfinite(rec.whiteLux) ? rec.whiteLux : 0.0f;
            hMon->isWhiteCalibrated = true;
        }

        if ((rec.flags & CM_CALIB_FLAG_SETTINGS) != 0U)
        {
            if (rec.brightness >= 10U && rec.brightness <= 100U)
            {
                hMon->savedBrightness = rec.brightness;
            }
            if (rec.convTime <= (uint8_t)OPT4048_CONV_TIME_800_MS)
            {
                hMon->convTime = (OPT4048_ConvTime_TypeDef)rec.convTime;
            }
            hMon->ccmEnabled = (rec.ccmEnabled != 0U);
        }

        return (hMon->isDarkCalibrated || hMon->isWhiteCalibrated || ((rec.flags & CM_CALIB_FLAG_SETTINGS) != 0U));
    }

    /* Compatibilidad retroactiva con registros v1 (CMC1) */
    CM_CalibRecordV1_t recV1;
    memcpy(&recV1, &rec, sizeof(recV1));
    if (recV1.magic != CM_CALIB_MAGIC_V1 || recV1.version != CM_CALIB_VERSION_V1)
    {
        return false;
    }

    uint32_t expectedCrcV1 = CM_CalcCrc32(&recV1, sizeof(recV1) - sizeof(uint32_t));
    if (recV1.crc32 != expectedCrcV1)
    {
        Console_Printf("[QSPI-CALIB] Registro v1 corrupto (CRC invalido), ignorando.\r\n");
        return false;
    }

    if (!isfinite(recV1.whiteX) || !isfinite(recV1.whiteY) || !isfinite(recV1.whiteZ) ||
        !isfinite(recV1.darkX)  || !isfinite(recV1.darkY)  || !isfinite(recV1.darkZ))
    {
        return false;
    }

    hMon->isQspiCalibValid = true;

    if ((recV1.flags & CM_CALIB_FLAG_DARK) != 0U)
    {
        hMon->darkX            = recV1.darkX;
        hMon->darkY            = recV1.darkY;
        hMon->darkZ            = recV1.darkZ;
        hMon->isDarkCalibrated = true;
    }

    if (((recV1.flags & CM_CALIB_FLAG_WHITE) != 0U) &&
        (recV1.whiteX - hMon->darkX) > CM_MIN_CALIB_SPAN &&
        (recV1.whiteY - hMon->darkY) > CM_MIN_CALIB_SPAN &&
        (recV1.whiteZ - hMon->darkZ) > CM_MIN_CALIB_SPAN)
    {
        hMon->whiteX            = recV1.whiteX;
        hMon->whiteY            = recV1.whiteY;
        hMon->whiteZ            = recV1.whiteZ;
        hMon->isWhiteCalibrated = true;
    }

    return (hMon->isDarkCalibrated || hMon->isWhiteCalibrated);
}

static bool CM_SaveCalibToQspi(ColorMonitor_HandleTypeDef *hMon)
{
    if (hMon->pStorage == NULL || !hMon->pStorage->isReady)
    {
        return false;
    }

    CM_CalibRecord_t rec;
    memset(&rec, 0, sizeof(rec));

    rec.magic      = CM_CALIB_MAGIC_V2;
    rec.version    = CM_CALIB_VERSION_V2;
    rec.flags      = (hMon->isWhiteCalibrated ? CM_CALIB_FLAG_WHITE : 0U) |
                     (hMon->isDarkCalibrated  ? CM_CALIB_FLAG_DARK  : 0U) |
                     CM_CALIB_FLAG_SETTINGS;
    rec.whiteX     = hMon->whiteX;
    rec.whiteY     = hMon->whiteY;
    rec.whiteZ     = hMon->whiteZ;
    rec.darkX      = hMon->darkX;
    rec.darkY      = hMon->darkY;
    rec.darkZ      = hMon->darkZ;
    rec.whiteLux   = hMon->whiteLux;
    rec.darkLux    = hMon->darkLux;
    rec.brightness = hMon->savedBrightness;
    rec.convTime   = (uint8_t)hMon->convTime;
    rec.ccmEnabled = hMon->ccmEnabled ? 1U : 0U;
    rec.reserved   = 0U;
    rec.crc32      = CM_CalcCrc32(&rec, sizeof(rec) - sizeof(uint32_t));

    W25Q64_StatusTypeDef st = StorageManager_WriteCalib(hMon->pStorage, &rec, (uint32_t)sizeof(rec));
    if (st != W25Q64_OK)
    {
        Console_Printf("[QSPI-CALIB] ERROR al guardar en W25Q64JV @ 0x%06lX (Cod: 0x%02X, solo en RAM).\r\n",
                       (unsigned long)hMon->pStorage->pInit->calibSectorAddr, (unsigned int)st);
        return false;
    }

    hMon->isQspiCalibValid = true;
    Console_Printf("[QSPI-CALIB] Guardado v2 verificado @ 0x%06lX (W:%c K:%c | Brillo:%u%% | Conv:%u | CCM:%c).\r\n",
                   (unsigned long)hMon->pStorage->pInit->calibSectorAddr,
                   hMon->isWhiteCalibrated ? '1' : '0',
                   hMon->isDarkCalibrated  ? '1' : '0',
                   (unsigned int)hMon->savedBrightness,
                   (unsigned int)hMon->convTime,
                   hMon->ccmEnabled ? '1' : '0');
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
    hMon->pInit             = pInit;
    hMon->pStorage          = pStorage;
    hMon->mode              = COLOR_MONITOR_MODE_REFLECTIVE;
    hMon->emissiveSrgbMode  = OPT4048_SRGB_MODE_LUMINANCE;
    hMon->emissiveWhiteRefY = 1000.0f;
    hMon->convTime          = pInit->convTime;
    hMon->ccmEnabled        = true;

    /* 1. Restaurar siempre calibracion W/K y ajustes (brillo, convTime, CCM) desde QSPI,
     *    incluso si el sensor OPT4048 esta desconectado en pruebas de escritorio. */
    if (CM_LoadCalibFromQspi(hMon))
    {
        Console_Printf("[QSPI-CALIB] Restaurado (W:%c K:%c | CCM:%c | Conv:%u | Brillo:%u%%) | W=(%.1f, %.1f, %.1f) | K=(%.3f, %.3f, %.3f)\r\n",
                       hMon->isWhiteCalibrated ? '1' : '0',
                       hMon->isDarkCalibrated  ? '1' : '0',
                       hMon->ccmEnabled ? '1' : '0',
                       (unsigned int)hMon->convTime,
                       (unsigned int)hMon->savedBrightness,
                       (double)hMon->whiteX, (double)hMon->whiteY, (double)hMon->whiteZ,
                       (double)hMon->darkX,  (double)hMon->darkY,  (double)hMon->darkZ);
    }
    else
    {
        Console_Printf("[QSPI-CALIB] Sin calibracion previa en W25Q64JV (usando respaldo %.0f Lux).\r\n",
                       (double)pInit->whiteRefY);
    }

    /* 2. Inicializar sensor fisico OPT4048 sobre I2C2 */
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
    hMon->deviceId = devId;

    status = OPT4048_SetRange(&hMon->opt4048, pInit->range);
    if (status != SENSOR_OK) return status;

    status = OPT4048_SetConvTime(&hMon->opt4048, hMon->convTime);
    if (status != SENSOR_OK) return status;

    status = OPT4048_SetMode(&hMon->opt4048, OPT4048_MODE_CONTINUOUS);
    if (status != SENSOR_OK) return status;

    status = OPT4048_SetSRGBMode(&hMon->opt4048, OPT4048_SRGB_MODE_LUMINANCE, (double)pInit->whiteRefY);
    if (status != SENSOR_OK) return status;

    hMon->isReady = true;
    Console_Printf("[OPT4048] OK | DeviceID=0x%04X | Addr=0x%02X | Pantone=%u | CCM 3x3=%s | Periodo=%lu ms\r\n",
                   (unsigned int)devId,
                   (unsigned int)pInit->devAddress,
                   (unsigned int)Pantone_GetCatalogCount(),
                   hMon->ccmEnabled ? "ON" : "OFF",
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

        if (hMon->mode == COLOR_MONITOR_MODE_EMISSIVE)
        {
            Console_Printf("[OPT4048-EMI #%lu] Lux=%7.1f (Min:%.1f Max:%.1f) | CCT=%5.0f K | xy=(%.4f,%.4f) | #%02X%02X%02X%s\r\n",
                           (unsigned long)hMon->sampleCount,
                           (double)hMon->data.lux,
                           (double)hMon->data.luxMin,
                           (double)hMon->data.luxMax,
                           (double)hMon->data.cct,
                           (double)hMon->data.x,
                           (double)hMon->data.y,
                           (unsigned int)hMon->data.r,
                           (unsigned int)hMon->data.g,
                           (unsigned int)hMon->data.b,
                           hMon->data.isOverload ? " [OVERLOAD]" : "");
        }
        else
        {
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
        }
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
        hMon->i2cErrorCount++;
        Console_Printf("[OPT4048] ERROR: %s (Cod: 0x%02X)\r\n",
                       Sensor_GetStatusString(status), (unsigned int)status);
    }

    return false;
}

const ColorMonitor_DataTypeDef *ColorMonitor_GetData(const ColorMonitor_HandleTypeDef *hMon)
{
    return (hMon != NULL) ? &hMon->data : NULL;
}

void ColorMonitor_SetMode(ColorMonitor_HandleTypeDef *hMon, ColorMonitor_ModeTypeDef mode)
{
    if (hMon == NULL || !hMon->isReady)
    {
        return;
    }

    hMon->mode = mode;
    if (mode == COLOR_MONITOR_MODE_EMISSIVE)
    {
        hMon->hasEmissiveStats = false;
        (void)OPT4048_SetSRGBMode(&hMon->opt4048, hMon->emissiveSrgbMode, (double)hMon->emissiveWhiteRefY);
        Console_Printf("[OPT4048] Modo -> EMISIVO (sRGB=%s, WhiteRef=%.1f Lux)\r\n",
                       (hMon->emissiveSrgbMode == OPT4048_SRGB_MODE_LUMINANCE) ? "LUM" : "CHR",
                       (double)hMon->emissiveWhiteRefY);
    }
    else
    {
        Console_Printf("[OPT4048] Modo -> REFLECTIVO (Calib W:%c K:%c, CCM 3x3=%s)\r\n",
                       hMon->isWhiteCalibrated ? '1' : '0',
                       hMon->isDarkCalibrated  ? '1' : '0',
                       hMon->ccmEnabled ? "ON" : "OFF");
    }
}

ColorMonitor_ModeTypeDef ColorMonitor_GetMode(const ColorMonitor_HandleTypeDef *hMon)
{
    return (hMon != NULL) ? hMon->mode : COLOR_MONITOR_MODE_REFLECTIVE;
}

Sensor_StatusTypeDef ColorMonitor_SetSrgbMode(ColorMonitor_HandleTypeDef *hMon,
                                              OPT4048_SRGB_Mode_TypeDef srgbMode)
{
    if (hMon == NULL || !hMon->isReady)
    {
        return SENSOR_ERR_PARAM;
    }

    hMon->emissiveSrgbMode = srgbMode;
    Sensor_StatusTypeDef st = OPT4048_SetSRGBMode(&hMon->opt4048, srgbMode, (double)hMon->emissiveWhiteRefY);
    if (st == SENSOR_OK)
    {
        Console_Printf("[OPT4048-EMI] Modo sRGB -> %s (WhiteRef=%.1f Lux)\r\n",
                       (srgbMode == OPT4048_SRGB_MODE_LUMINANCE) ? "sRGB_LUM" : "sRGB_CHR",
                       (double)hMon->emissiveWhiteRefY);
    }
    return st;
}

Sensor_StatusTypeDef ColorMonitor_SetConvTime(ColorMonitor_HandleTypeDef *hMon,
                                              OPT4048_ConvTime_TypeDef convTime)
{
    if (hMon == NULL || convTime > OPT4048_CONV_TIME_800_MS)
    {
        return SENSOR_ERR_PARAM;
    }

    if (hMon->isReady)
    {
        Sensor_StatusTypeDef st = OPT4048_SetConvTime(&hMon->opt4048, convTime);
        if (st != SENSOR_OK)
        {
            return st;
        }
    }

    hMon->convTime = convTime;
    Console_Printf("[SETTINGS] OPT4048 ConvTime -> idx %u%s\r\n",
                   (unsigned int)convTime,
                   hMon->isReady ? "" : " (sensor offline, guardado en QSPI)");
    (void)CM_SaveCalibToQspi(hMon);
    return SENSOR_OK;
}

OPT4048_ConvTime_TypeDef ColorMonitor_GetConvTime(const ColorMonitor_HandleTypeDef *hMon)
{
    return (hMon != NULL) ? hMon->convTime : OPT4048_CONV_TIME_200_MS;
}

void ColorMonitor_SetCcmEnabled(ColorMonitor_HandleTypeDef *hMon, bool enabled)
{
    if (hMon == NULL)
    {
        return;
    }
    hMon->ccmEnabled = enabled;
    Console_Printf("[SETTINGS] Matriz CCM 3x3 -> %s\r\n", enabled ? "ON" : "OFF");
    (void)CM_SaveCalibToQspi(hMon);
}

bool ColorMonitor_IsCcmEnabled(const ColorMonitor_HandleTypeDef *hMon)
{
    return (hMon != NULL) ? hMon->ccmEnabled : true;
}

void ColorMonitor_SetSavedBrightness(ColorMonitor_HandleTypeDef *hMon, uint8_t brightness)
{
    if (hMon == NULL)
    {
        return;
    }
    if (brightness < 10U)  brightness = 10U;
    if (brightness > 100U) brightness = 100U;
    if (hMon->savedBrightness != brightness)
    {
        hMon->savedBrightness = brightness;
        (void)CM_SaveCalibToQspi(hMon);
    }
}

uint8_t ColorMonitor_GetSavedBrightness(const ColorMonitor_HandleTypeDef *hMon, uint8_t fallback)
{
    if (hMon != NULL && hMon->savedBrightness >= 10U && hMon->savedBrightness <= 100U)
    {
        return hMon->savedBrightness;
    }
    return fallback;
}

Sensor_StatusTypeDef ColorMonitor_CalibrateEmissiveWhite(ColorMonitor_HandleTypeDef *hMon)
{
    if (hMon == NULL || !hMon->isReady)
    {
        return SENSOR_ERR_PARAM;
    }

    Sensor_StatusTypeDef st = OPT4048_CalibrateWhiteReference(&hMon->opt4048);
    if (st == SENSOR_OK)
    {
        double whiteRef = 0.0;
        OPT4048_SRGB_Mode_TypeDef curMode = hMon->emissiveSrgbMode;
        if (OPT4048_GetSRGBMode(&hMon->opt4048, &curMode, &whiteRef) == SENSOR_OK && whiteRef > 0.0)
        {
            hMon->emissiveWhiteRefY = (float)whiteRef;
        }
        Console_Printf("[CALIB EMI-W] Blanco de referencia emisivo: %.1f Lux\r\n",
                       (double)hMon->emissiveWhiteRefY);
    }
    return st;
}

void ColorMonitor_ResetEmissiveStats(ColorMonitor_HandleTypeDef *hMon)
{
    if (hMon != NULL)
    {
        hMon->hasEmissiveStats = false;
        Console_Printf("[OPT4048-EMI] Estadisticas Lux Min/Max reiniciadas.\r\n");
    }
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
    hMon->whiteLux          = hMon->data.lux;
    hMon->isWhiteCalibrated = true;

    Console_Printf("[CALIB W] Blanco vectorial D65: Lux=%.1f | W=(%.2f, %.2f, %.2f)\r\n",
                   (double)hMon->whiteLux,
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
    hMon->darkLux          = hMon->data.lux;
    hMon->isDarkCalibrated = true;

    Console_Printf("[CALIB K] Offset de oscuridad: Lux=%.2f | K=(%.4f, %.4f, %.4f)\r\n",
                   (double)hMon->darkLux,
                   (double)hMon->darkX, (double)hMon->darkY, (double)hMon->darkZ);
    (void)CM_SaveCalibToQspi(hMon);
    return SENSOR_OK;
}

Sensor_StatusTypeDef ColorMonitor_ResetCalibration(ColorMonitor_HandleTypeDef *hMon)
{
    if (hMon == NULL || !hMon->isReady)
    {
        return SENSOR_ERR_PARAM;
    }

    hMon->whiteX            = 0.0f;
    hMon->whiteY            = 0.0f;
    hMon->whiteZ            = 0.0f;
    hMon->whiteLux          = 0.0f;
    hMon->darkX             = 0.0f;
    hMon->darkY             = 0.0f;
    hMon->darkZ             = 0.0f;
    hMon->darkLux           = 0.0f;
    hMon->isWhiteCalibrated = false;
    hMon->isDarkCalibrated  = false;

    Console_Printf("[QSPI-CALIB] Calibracion W/K reiniciada (manteniendo brillo/conv/CCM).\r\n");
    (void)CM_SaveCalibToQspi(hMon);
    return SENSOR_OK;
}
