/**
  ******************************************************************************
  * @file    pantone_lut.h
  * @brief   Compact Flash-resident Pantone color lookup table (FHI + PMS + Pastels)
  *          and fast CIE76 Delta-E nearest-color matching engine for STM32.
  *
  *          Total catalog entries: 3656 colors (2,310 FHI + 1,341 PMS Coated + 5 Pastels 9xxx)
  *          Storage: 100% const in Flash (~104.6 KB), 0 bytes in static RAM.
  ******************************************************************************
  */

#ifndef PANTONE_LUT_H_
#define PANTONE_LUT_H_

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Catalog source identifier */
typedef enum
{
    PANTONE_CAT_FHI          = 0U, /**< Pantone Fashion, Home + Interiors (XX-XXXX) */
    PANTONE_CAT_PMS_COATED   = 1U, /**< Pantone Matching System Solid Coated */
    PANTONE_CAT_PASTELS      = 2U  /**< Pantone Pastels & Neons (9000-series) */
} Pantone_Catalog_TypeDef;

/** @brief Result structure returned by Pantone_FindClosest() */
typedef struct
{
    const char             *code;     /**< Official Pantone code (e.g. "17-1456" or "PMS 7548") */
    const char             *name;     /**< Official Pantone name (e.g. "Tigerlily" or "Solid Coated") */
    uint8_t                 r;        /**< Reference sRGB Red   (0 - 255) */
    uint8_t                 g;        /**< Reference sRGB Green (0 - 255) */
    uint8_t                 b;        /**< Reference sRGB Blue  (0 - 255) */
    float                   L;        /**< Reference CIE L* (D65 / 2 deg) */
    float                   a;        /**< Reference CIE a* (D65 / 2 deg) */
    float                   b_lab;    /**< Reference CIE b* (D65 / 2 deg) */
    float                   deltaE;   /**< Perceptual CIE76 Delta-E distance */
    uint8_t                 matchPct; /**< Match confidence percentage (0 - 100%) */
    uint16_t                index;    /**< Index inside the LUT */
    Pantone_Catalog_TypeDef catalog;  /**< Source Pantone catalog */
} Pantone_MatchResult_t;

/**
  * @brief  Find the closest Pantone color in CIE L*a*b* (D65 / 2 deg) space.
  * @param  L        Measured CIE L* lightness (0.0f .. 100.0f).
  * @param  a        Measured CIE a* green-red axis (-128.0f .. +128.0f).
  * @param  b_lab    Measured CIE b* blue-yellow axis (-128.0f .. +128.0f).
  * @param  outMatch Pointer to a Pantone_MatchResult_t structure to populate.
  */
void Pantone_FindClosest(float L, float a, float b_lab, Pantone_MatchResult_t *outMatch);

/**
  * @brief  Return total number of Pantone entries stored in Flash.
  * @retval Number of entries (3656U).
  */
uint16_t Pantone_GetCatalogCount(void);

#ifdef __cplusplus
}
#endif

#endif /* PANTONE_LUT_H_ */
