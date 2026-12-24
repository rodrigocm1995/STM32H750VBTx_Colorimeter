#include "ui_manager.h"
#include "console_uart.h"
#include <stdio.h>
#include <string.h>

/* Dimensiones del diagrama CIE 1931 integrado en ctn_img_holder */
#define CIE_IMG_WIDTH       147.0f
#define CIE_IMG_HEIGHT      165.0f
#define CIE_X_MAX           0.80f
#define CIE_Y_MAX           0.90f
#define CIE_DOT_RADIUS      4

/* Escala perceptual Mired (10^6 / CCT) para emi_bar_cct_dynamic [0..1000] */
#define CCT_BAR_MIRED_MAX   (1000000.0f / 2000.0f)   /* 500.0 Mired -> pos 0    (2000 K)  */
#define CCT_BAR_MIRED_MIN   (1000000.0f / 25000.0f)  /*  40.0 Mired -> pos 1000 (25000 K) */
#define CCT_BAR_SCALE_MAX   (1000.0f)

/* Duracion de animacion direccional entre pantallas (SPI1 @ 25 MHz ~99 ms/frame) */
#define UI_SCREEN_TRANS_MS  (320U)
#define UI_SETTINGS_DIAG_MS (1000U)
#define UI_CONV_TIME_COUNT  (12U)

static const char *const s_convCycleLabels[UI_CONV_TIME_COUNT] = {
    "4 ch: 2.4 ms",
    "4 ch: 4.0 ms",
    "4 ch: 7.2 ms",
    "4 ch: 13.6 ms",
    "4 ch: 26 ms",
    "4 ch: 50.8 ms",
    "4 ch: 100 ms",
    "4 ch: 200 ms",
    "4 ch: 400 ms",
    "4 ch: 800 ms",
    "4 ch: 1.6 s",
    "4 ch: 3.2 s"
};

static uint32_t      s_calibWFeedbackTick    = 0U;
static uint32_t      s_calibKFeedbackTick    = 0U;
static uint32_t      s_emiCalibFeedbackTick  = 0U;
static uint32_t      s_rstCalibFeedbackTick  = 0U;
static uint32_t      s_brightnessSaveTick    = 0U;
static bool          s_brightnessSavePending = false;
static lv_grad_dsc_t s_emiCctGrad;

static void UI_RefreshSettingsScreen(UIManager_HandleTypeDef *hUi);
static void UI_RefreshSettingsDiagnostics(UIManager_HandleTypeDef *hUi);

/**
 * @brief Espera a que SPI1/DMA1_Stream0 termine cualquier transferencia activa antes
 *        de ejecutar operaciones QSPI XIP (que enmascaran IRQs durante ~50 ms).
 */
static void UI_WaitDmaIdle(UIManager_HandleTypeDef *hUi)
{
    if (hUi != NULL && hUi->hHmi.hLcd.isDmaBusy)
    {
        (void)ST7796S_WaitDmaComplete(&hUi->hHmi.hLcd, ST7796S_DMA_DEFAULT_TIMEOUT_MS);
    }
}

/* ========================================================================== */
/* EVENT HANDLERS DE NAVEGACION Y BOTONES TACTILES                            */
/* ========================================================================== */

/**
 * @brief Carga una pantalla con transicion direccional LVGL v9 (sin depender de ui.c).
 */
static void UI_LoadScreenAnim(lv_obj_t *targetScreen, lv_screen_load_anim_t animType)
{
    if (targetScreen != NULL && lv_screen_active() != targetScreen)
    {
        lv_screen_load_anim(targetScreen, animType, UI_SCREEN_TRANS_MS, 0U, false);
    }
}

/**
 * @brief Boton en home_screen para entrar al modo Reflectivo (reflective_screen).
 */
static void UI_BtnGoToReflective_EventHandler(lv_event_t *e)
{
    UIManager_HandleTypeDef *hUi = (UIManager_HandleTypeDef *)lv_event_get_user_data(e);
    if (hUi != NULL)
    {
        if (hUi->hColor != NULL)
        {
            ColorMonitor_SetMode(hUi->hColor, COLOR_MONITOR_MODE_REFLECTIVE);
        }
        hUi->activeScreen    = SCREEN_ID_REFLECTIVE_SCREEN;
        hUi->lastSampleCount = 0xFFFFFFFFU; /* Forzar refresco inmediato al entrar */
        UI_LoadScreenAnim(objects.reflective_screen, LV_SCREEN_LOAD_ANIM_MOVE_LEFT);
        Console_Printf("[UI] Cambio de pantalla -> reflective_screen (MOVE_LEFT)\r\n");
    }
}

/**
 * @brief Boton en home_screen para entrar al modo Emisivo (emissive_screen).
 */
static void UI_BtnGoToEmissive_EventHandler(lv_event_t *e)
{
    UIManager_HandleTypeDef *hUi = (UIManager_HandleTypeDef *)lv_event_get_user_data(e);
    if (hUi != NULL)
    {
        if (hUi->hColor != NULL)
        {
            ColorMonitor_SetMode(hUi->hColor, COLOR_MONITOR_MODE_EMISSIVE);
        }
        hUi->activeScreen    = SCREEN_ID_EMISSIVE_SCREEN;
        hUi->lastSampleCount = 0xFFFFFFFFU; /* Forzar refresco inmediato al entrar */
        UI_LoadScreenAnim(objects.emissive_screen, LV_SCREEN_LOAD_ANIM_MOVE_LEFT);
        Console_Printf("[UI] Cambio de pantalla -> emissive_screen (MOVE_LEFT)\r\n");
    }
}

/**
 * @brief Boton ATRAS (en reflective_screen o emissive_screen) para volver a home_screen.
 */
static void UI_BtnGoToHome_EventHandler(lv_event_t *e)
{
    UIManager_HandleTypeDef *hUi = (UIManager_HandleTypeDef *)lv_event_get_user_data(e);
    if (hUi != NULL)
    {
        hUi->activeScreen = SCREEN_ID_HOME_SCREEN;
        UI_LoadScreenAnim(objects.home_screen, LV_SCREEN_LOAD_ANIM_MOVE_RIGHT);
        Console_Printf("[UI] Cambio de pantalla -> home_screen (MOVE_RIGHT)\r\n");
    }
}

/**
 * @brief Boton en home_screen para abrir Ajustes y Diagnostico (settings_screen).
 */
static void UI_BtnGoToSettings_EventHandler(lv_event_t *e)
{
    UIManager_HandleTypeDef *hUi = (UIManager_HandleTypeDef *)lv_event_get_user_data(e);
    if (hUi != NULL)
    {
        UI_RefreshSettingsScreen(hUi);
        hUi->activeScreen = SCREEN_ID_SETTINGS_SCREEN;
        hUi->lastDiagTick = HAL_GetTick();
        UI_LoadScreenAnim(objects.settings_screen, LV_SCREEN_LOAD_ANIM_OVER_TOP);
        Console_Printf("[UI] Cambio de pantalla -> settings_screen (OVER_TOP)\r\n");
    }
}

/**
 * @brief Boton ATRAS en settings_screen para volver a home_screen (cierre hacia abajo).
 */
static void UI_BtnSettingsBack_EventHandler(lv_event_t *e)
{
    UIManager_HandleTypeDef *hUi = (UIManager_HandleTypeDef *)lv_event_get_user_data(e);
    if (hUi != NULL)
    {
        if (hUi->isLedTestOn)
        {
            hUi->isLedTestOn = false;
            if (objects.lbl_btn_test_button != NULL)
            {
                lv_label_set_text_static(objects.lbl_btn_test_button, "Test LEDs 519A: OFF");
            }
            if (objects.btn_test_leds != NULL)
            {
                lv_obj_set_style_bg_color(objects.btn_test_leds, lv_color_hex(0x0f56bd), LV_PART_MAIN | LV_STATE_DEFAULT);
            }
            Console_Printf("[LED-TEST] 519A -> OFF (al salir de Ajustes)\r\n");
        }
        hUi->activeScreen = SCREEN_ID_HOME_SCREEN;
        UI_LoadScreenAnim(objects.home_screen, LV_SCREEN_LOAD_ANIM_OUT_BOTTOM);
        Console_Printf("[UI] Cambio de pantalla -> home_screen (OUT_BOTTOM)\r\n");
    }
}

/* ========================================================================== */
/* EVENT HANDLERS Y HELPERS DE SETTINGS_SCREEN                                */
/* ========================================================================== */

static void UI_ApplyBrightnessUi(UIManager_HandleTypeDef *hUi, uint8_t pct, bool updateSlider)
{
    if (pct < 10U)  pct = 10U;
    if (pct > 100U) pct = 100U;
    hUi->currentBrightness = pct;

    (void)HMI_Manager_SetBrightness(&hUi->hHmi, pct);

    if (updateSlider && objects.slider_brightness != NULL)
    {
        lv_slider_set_value(objects.slider_brightness, (int32_t)pct, LV_ANIM_OFF);
    }
    if (objects.lbl_brightness_value != NULL)
    {
        char buf[16];
        snprintf(buf, sizeof(buf), "%u %%", (unsigned int)pct);
        lv_label_set_text(objects.lbl_brightness_value, buf);
    }
}

static void UI_ApplyConvTimeIndex(UIManager_HandleTypeDef *hUi, uint32_t idx, bool persistToSensor)
{
    if (idx >= UI_CONV_TIME_COUNT)
    {
        idx = UI_CONV_TIME_COUNT - 1U;
    }

    if (objects.dropdown_conv_time != NULL)
    {
        lv_dropdown_set_selected(objects.dropdown_conv_time, idx);
    }
    if (objects.lbl_ch_conv_time != NULL)
    {
        lv_label_set_text_static(objects.lbl_ch_conv_time, s_convCycleLabels[idx]);
    }
    if (persistToSensor && hUi->hColor != NULL)
    {
        UI_WaitDmaIdle(hUi);
        (void)ColorMonitor_SetConvTime(hUi->hColor, (OPT4048_ConvTime_TypeDef)idx);
    }
}

static void UI_RefreshSettingsDiagnostics(UIManager_HandleTypeDef *hUi)
{
    char buf[40];

    /* 1. MCU / Reloj */
    if (objects.lbl_mcu_value != NULL)
    {
        uint32_t sysMhz = HAL_RCC_GetSysClockFreq() / 1000000UL;
        snprintf(buf, sizeof(buf), "H750 - %lu MHz", (unsigned long)sysMhz);
        lv_label_set_text(objects.lbl_mcu_value, buf);
    }

    /* 2. OPT4048 (I2C2) */
    if (objects.lbl_opt4048_value != NULL)
    {
        if (hUi->hColor != NULL && hUi->hColor->isReady)
        {
            snprintf(buf, sizeof(buf), "0x%04X OK", (unsigned int)hUi->hColor->deviceId);
            lv_label_set_text(objects.lbl_opt4048_value, buf);
            lv_obj_set_style_text_color(objects.lbl_opt4048_value, lv_color_hex(0x58dc31), LV_PART_MAIN | LV_STATE_DEFAULT);
        }
        else
        {
            lv_label_set_text_static(objects.lbl_opt4048_value, "OFFLINE");
            lv_obj_set_style_text_color(objects.lbl_opt4048_value, lv_color_hex(0xef4444), LV_PART_MAIN | LV_STATE_DEFAULT);
        }
    }

    /* 3. FT6336U (I2C1) */
    if (objects.lbl_touch_driver_value != NULL)
    {
        if (hUi->hHmi.hTouch.isInitialized)
        {
            snprintf(buf, sizeof(buf), "0x%02X OK", (unsigned int)hUi->hHmi.hTouch.chipId);
            lv_label_set_text(objects.lbl_touch_driver_value, buf);
            lv_obj_set_style_text_color(objects.lbl_touch_driver_value, lv_color_hex(0x58dc31), LV_PART_MAIN | LV_STATE_DEFAULT);
        }
        else
        {
            lv_label_set_text_static(objects.lbl_touch_driver_value, "ERR");
            lv_obj_set_style_text_color(objects.lbl_touch_driver_value, lv_color_hex(0xef4444), LV_PART_MAIN | LV_STATE_DEFAULT);
        }
    }

    /* 4. Memoria externa W25Q64JV XIP */
    if (objects.lbl_ext_memory_value != NULL)
    {
        if (hUi->hColor != NULL && hUi->hColor->pStorage != NULL && hUi->hColor->pStorage->isReady)
        {
            uint32_t jedec = hUi->hColor->pStorage->hFlash.jedecId.rawId;
            if (jedec != 0UL)
            {
                snprintf(buf, sizeof(buf), "0x%06lX", (unsigned long)jedec);
            }
            else
            {
                snprintf(buf, sizeof(buf), "0xEF4017");
            }
            lv_label_set_text(objects.lbl_ext_memory_value, buf);
            lv_obj_set_style_text_color(objects.lbl_ext_memory_value, lv_color_hex(0x58dc31), LV_PART_MAIN | LV_STATE_DEFAULT);
        }
        else
        {
            lv_label_set_text_static(objects.lbl_ext_memory_value, "N/A");
            lv_obj_set_style_text_color(objects.lbl_ext_memory_value, lv_color_hex(0xf59e0b), LV_PART_MAIN | LV_STATE_DEFAULT);
        }
    }

    /* 5. Errores I2C2 */
    if (objects.lbl_i2c_error_value != NULL)
    {
        uint32_t errs = (hUi->hColor != NULL) ? hUi->hColor->i2cErrorCount : 0UL;
        snprintf(buf, sizeof(buf), "%lu", (unsigned long)errs);
        lv_label_set_text(objects.lbl_i2c_error_value, buf);
        lv_obj_set_style_text_color(objects.lbl_i2c_error_value,
                                    (errs == 0UL) ? lv_color_hex(0x58dc31) : lv_color_hex(0xf59e0b),
                                    LV_PART_MAIN | LV_STATE_DEFAULT);
    }

    /* 6. Heap LVGL en AXI SRAM (D1) */
    lv_mem_monitor_t mon;
    lv_mem_monitor(&mon);
    if (objects.heap_space_value != NULL)
    {
        uint32_t totalKb = (uint32_t)((mon.total_size + 512U) / 1024U);
        uint32_t usedKb  = (uint32_t)(((mon.total_size - mon.free_size) + 512U) / 1024U);
        snprintf(buf, sizeof(buf), "%lu / %lu KB (%u%%)",
                 (unsigned long)usedKb, (unsigned long)totalKb, (unsigned int)mon.used_pct);
        lv_label_set_text(objects.heap_space_value, buf);
    }
    if (objects.bar_memory_space != NULL)
    {
        lv_slider_set_value(objects.bar_memory_space, (int32_t)mon.used_pct, LV_ANIM_OFF);
    }
}

static void UI_RefreshSettingsCalibCards(UIManager_HandleTypeDef *hUi)
{
    char buf[40];
    const ColorMonitor_HandleTypeDef *hColor = hUi->hColor;

    /* Estado QSPI (obj4) */
    if (objects.obj4 != NULL)
    {
        if (hColor != NULL && (hColor->isWhiteCalibrated || hColor->isDarkCalibrated))
        {
            snprintf(buf, sizeof(buf), "Activa: W:%c K:%c (%s)",
                     hColor->isWhiteCalibrated ? '1' : '0',
                     hColor->isDarkCalibrated  ? '1' : '0',
                     hColor->isQspiCalibValid ? "CRC OK" : "RAM");
            lv_label_set_text(objects.obj4, buf);
            lv_obj_set_style_text_color(objects.obj4,
                                        (hColor->isWhiteCalibrated && hColor->isDarkCalibrated)
                                            ? lv_color_hex(0x67f47d)
                                            : lv_color_hex(0xf59e0b),
                                        LV_PART_MAIN | LV_STATE_DEFAULT);
        }
        else
        {
            lv_label_set_text_static(objects.obj4, "Sin calibrar (W:0 K:0)");
            lv_obj_set_style_text_color(objects.obj4, lv_color_hex(0x94a3b8), LV_PART_MAIN | LV_STATE_DEFAULT);
        }
    }

    /* Referencias White / Black (Lux + Tripletas XYZ) */
    if (objects.lbl_white_value_lux != NULL)
    {
        if (hColor != NULL && hColor->isWhiteCalibrated)
        {
            if (hColor->whiteLux > 0.1f)
            {
                snprintf(buf, sizeof(buf), "White: %.0f lx", (double)hColor->whiteLux);
            }
            else
            {
                snprintf(buf, sizeof(buf), "White: OK");
            }
            lv_label_set_text(objects.lbl_white_value_lux, buf);
        }
        else
        {
            lv_label_set_text_static(objects.lbl_white_value_lux, "White: ---");
        }
    }
    if (objects.lbl_tristimulus_white != NULL)
    {
        if (hColor != NULL && hColor->isWhiteCalibrated)
        {
            snprintf(buf, sizeof(buf), "(%.1f, %.1f, %.1f)",
                     (double)hColor->whiteX, (double)hColor->whiteY, (double)hColor->whiteZ);
            lv_label_set_text(objects.lbl_tristimulus_white, buf);
        }
        else
        {
            lv_label_set_text_static(objects.lbl_tristimulus_white, "(---, ---, ---)");
        }
    }
    if (objects.lbl_black_value_lux != NULL)
    {
        if (hColor != NULL && hColor->isDarkCalibrated)
        {
            snprintf(buf, sizeof(buf), "Black: %.2f lx", (double)hColor->darkLux);
            lv_label_set_text(objects.lbl_black_value_lux, buf);
        }
        else
        {
            lv_label_set_text_static(objects.lbl_black_value_lux, "Black: ---");
        }
    }
    if (objects.lbl_tristimulus_black != NULL)
    {
        if (hColor != NULL && hColor->isDarkCalibrated)
        {
            snprintf(buf, sizeof(buf), "(%.3f, %.3f, %.3f)",
                     (double)hColor->darkX, (double)hColor->darkY, (double)hColor->darkZ);
            lv_label_set_text(objects.lbl_tristimulus_black, buf);
        }
        else
        {
            lv_label_set_text_static(objects.lbl_tristimulus_black, "(---, ---, ---)");
        }
    }
}

static void UI_RefreshSettingsScreen(UIManager_HandleTypeDef *hUi)
{
    /* Sincronizar brillo */
    UI_ApplyBrightnessUi(hUi, hUi->currentBrightness, true);

    /* Sincronizar tiempo de integracion OPT4048 */
    uint32_t convIdx = (hUi->hColor != NULL) ? (uint32_t)ColorMonitor_GetConvTime(hUi->hColor)
                                             : (uint32_t)OPT4048_CONV_TIME_200_MS;
    UI_ApplyConvTimeIndex(hUi, convIdx, false);

    /* Sincronizar switch CCM 3x3 */
    if (objects.sw_ccm != NULL)
    {
        bool ccmOn = (hUi->hColor != NULL) ? ColorMonitor_IsCcmEnabled(hUi->hColor) : true;
        if (ccmOn)
        {
            lv_obj_add_state(objects.sw_ccm, LV_STATE_CHECKED);
        }
        else
        {
            lv_obj_remove_state(objects.sw_ccm, LV_STATE_CHECKED);
        }
    }

    UI_RefreshSettingsCalibCards(hUi);
    UI_RefreshSettingsDiagnostics(hUi);
}

static void UI_SliderBrightness_EventHandler(lv_event_t *e)
{
    UIManager_HandleTypeDef *hUi = (UIManager_HandleTypeDef *)lv_event_get_user_data(e);
    if (hUi == NULL || objects.slider_brightness == NULL)
    {
        return;
    }

    int32_t val = lv_slider_get_value(objects.slider_brightness);
    if (val < 10)  val = 10;
    if (val > 100) val = 100;

    lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_VALUE_CHANGED)
    {
        UI_ApplyBrightnessUi(hUi, (uint8_t)val, false);
        s_brightnessSavePending = true;
        s_brightnessSaveTick    = HAL_GetTick();
    }
    else if (code == LV_EVENT_RELEASED)
    {
        /* Diferir el guardado en QSPI fuera del callback de LVGL y sin DMA SPI1 en vuelo */
        s_brightnessSavePending = true;
        s_brightnessSaveTick    = HAL_GetTick();
    }
}

static void UI_DropdownConvTime_EventHandler(lv_event_t *e)
{
    UIManager_HandleTypeDef *hUi = (UIManager_HandleTypeDef *)lv_event_get_user_data(e);
    if (hUi == NULL || objects.dropdown_conv_time == NULL)
    {
        return;
    }

    lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_READY)
    {
        /* Estilizar lista desplegable acorde al tema oscuro */
        lv_obj_t *list = lv_dropdown_get_list(objects.dropdown_conv_time);
        if (list != NULL)
        {
            lv_obj_set_style_bg_color(list, lv_color_hex(0x12161f), LV_PART_MAIN | LV_STATE_DEFAULT);
            lv_obj_set_style_bg_opa(list, LV_OPA_COVER, LV_PART_MAIN | LV_STATE_DEFAULT);
            lv_obj_set_style_text_color(list, lv_color_hex(0xffffff), LV_PART_MAIN | LV_STATE_DEFAULT);
            lv_obj_set_style_border_color(list, lv_color_hex(0x334155), LV_PART_MAIN | LV_STATE_DEFAULT);
            lv_obj_set_style_bg_color(list, lv_color_hex(0x2196f3), LV_PART_SELECTED | LV_STATE_CHECKED);
        }
    }
    else if (code == LV_EVENT_VALUE_CHANGED)
    {
        uint32_t idx = lv_dropdown_get_selected(objects.dropdown_conv_time);
        UI_ApplyConvTimeIndex(hUi, idx, true);
    }
}

static void UI_BtnConvTimeDec_EventHandler(lv_event_t *e)
{
    UIManager_HandleTypeDef *hUi = (UIManager_HandleTypeDef *)lv_event_get_user_data(e);
    if (hUi != NULL && objects.dropdown_conv_time != NULL)
    {
        uint32_t idx = lv_dropdown_get_selected(objects.dropdown_conv_time);
        if (idx > 0U)
        {
            UI_ApplyConvTimeIndex(hUi, idx - 1U, true);
        }
    }
}

static void UI_BtnConvTimeInc_EventHandler(lv_event_t *e)
{
    UIManager_HandleTypeDef *hUi = (UIManager_HandleTypeDef *)lv_event_get_user_data(e);
    if (hUi != NULL && objects.dropdown_conv_time != NULL)
    {
        uint32_t idx = lv_dropdown_get_selected(objects.dropdown_conv_time);
        if ((idx + 1U) < UI_CONV_TIME_COUNT)
        {
            UI_ApplyConvTimeIndex(hUi, idx + 1U, true);
        }
    }
}

static void UI_SwitchCcm_EventHandler(lv_event_t *e)
{
    UIManager_HandleTypeDef *hUi = (UIManager_HandleTypeDef *)lv_event_get_user_data(e);
    if (hUi != NULL && hUi->hColor != NULL && objects.sw_ccm != NULL)
    {
        bool checked = lv_obj_has_state(objects.sw_ccm, LV_STATE_CHECKED);
        UI_WaitDmaIdle(hUi);
        ColorMonitor_SetCcmEnabled(hUi->hColor, checked);
    }
}

static void UI_BtnResetCalib_EventHandler(lv_event_t *e)
{
    UIManager_HandleTypeDef *hUi = (UIManager_HandleTypeDef *)lv_event_get_user_data(e);
    if (hUi != NULL && hUi->hColor != NULL)
    {
        UI_WaitDmaIdle(hUi);
        if (ColorMonitor_ResetCalibration(hUi->hColor) == SENSOR_OK)
        {
            if (objects.lbl_btn_test_button_1 != NULL)
            {
                lv_label_set_text_static(objects.lbl_btn_test_button_1, "OK!");
            }
            s_rstCalibFeedbackTick = HAL_GetTick();
            UI_RefreshSettingsCalibCards(hUi);
        }
    }
}

static void UI_BtnTestLeds_EventHandler(lv_event_t *e)
{
    UIManager_HandleTypeDef *hUi = (UIManager_HandleTypeDef *)lv_event_get_user_data(e);
    if (hUi != NULL)
    {
        hUi->isLedTestOn = !hUi->isLedTestOn;
        if (hUi->isLedTestOn)
        {
            if (objects.lbl_btn_test_button != NULL)
            {
                lv_label_set_text_static(objects.lbl_btn_test_button, "Test LEDs 519A: ON");
            }
            if (objects.btn_test_leds != NULL)
            {
                lv_obj_set_style_bg_color(objects.btn_test_leds, lv_color_hex(0x16a34a), LV_PART_MAIN | LV_STATE_DEFAULT);
            }
            Console_Printf("[LED-TEST] 519A -> ON (GPIO LED_BOOST_EN pendiente en PCB v2.0)\r\n");
        }
        else
        {
            if (objects.lbl_btn_test_button != NULL)
            {
                lv_label_set_text_static(objects.lbl_btn_test_button, "Test LEDs 519A: OFF");
            }
            if (objects.btn_test_leds != NULL)
            {
                lv_obj_set_style_bg_color(objects.btn_test_leds, lv_color_hex(0x0f56bd), LV_PART_MAIN | LV_STATE_DEFAULT);
            }
            Console_Printf("[LED-TEST] 519A -> OFF\r\n");
        }
    }
}

/**
 * @brief Boton CAL. WHITE en emissive_screen (calibracion escalar de referencia blanca).
 */
static void UI_EmiBtnCalibWhite_EventHandler(lv_event_t *e)
{
    UIManager_HandleTypeDef *hUi = (UIManager_HandleTypeDef *)lv_event_get_user_data(e);
    if (hUi != NULL && hUi->hColor != NULL)
    {
        if (ColorMonitor_CalibrateEmissiveWhite(hUi->hColor) == SENSOR_OK)
        {
            if (objects.emi_lbl_btn_cal != NULL)
            {
                lv_label_set_text_static(objects.emi_lbl_btn_cal, "OK!");
            }
            s_emiCalibFeedbackTick = HAL_GetTick();
        }
    }
}

/**
 * @brief Boton Modo: LUM / CHR en emissive_screen.
 */
static void UI_EmiBtnToggleMode_EventHandler(lv_event_t *e)
{
    UIManager_HandleTypeDef *hUi = (UIManager_HandleTypeDef *)lv_event_get_user_data(e);
    if (hUi != NULL && hUi->hColor != NULL)
    {
        if (hUi->emiSrgbMode == OPT4048_SRGB_MODE_LUMINANCE)
        {
            hUi->emiSrgbMode = OPT4048_SRGB_MODE_CHROMATICITY;
            (void)ColorMonitor_SetSrgbMode(hUi->hColor, OPT4048_SRGB_MODE_CHROMATICITY);
            if (objects.emi_header_lbl_mode != NULL)
            {
                lv_label_set_text_static(objects.emi_header_lbl_mode, "sRGB_CHR");
            }
            if (objects.emi_lbl_btn_mode != NULL)
            {
                lv_label_set_text_static(objects.emi_lbl_btn_mode, "Modo: CHR");
            }
        }
        else
        {
            hUi->emiSrgbMode = OPT4048_SRGB_MODE_LUMINANCE;
            (void)ColorMonitor_SetSrgbMode(hUi->hColor, OPT4048_SRGB_MODE_LUMINANCE);
            if (objects.emi_header_lbl_mode != NULL)
            {
                lv_label_set_text_static(objects.emi_header_lbl_mode, "sRGB_LUM");
            }
            if (objects.emi_lbl_btn_mode != NULL)
            {
                lv_label_set_text_static(objects.emi_lbl_btn_mode, "Modo: LUM");
            }
        }
        hUi->lastSampleCount = 0xFFFFFFFFU;
    }
}

/**
 * @brief Boton LIVE / PAUSE en emissive_screen.
 */
static void UI_EmiBtnHoldLive_EventHandler(lv_event_t *e)
{
    UIManager_HandleTypeDef *hUi = (UIManager_HandleTypeDef *)lv_event_get_user_data(e);
    if (hUi != NULL)
    {
        hUi->isEmiHold = !hUi->isEmiHold;
        if (hUi->isEmiHold)
        {
            if (objects.emi_lbl_btn_live != NULL)
            {
                lv_label_set_text_static(objects.emi_lbl_btn_live, "PAUSE");
            }
            if (objects.emi_btn_hold_live != NULL)
            {
                lv_obj_set_style_bg_color(objects.emi_btn_hold_live, lv_color_hex(0xb91c1c), LV_PART_MAIN | LV_STATE_DEFAULT);
            }
            if (objects.emi_header_badge_ready != NULL)
            {
                lv_label_set_text_static(objects.emi_header_badge_ready, "HOLD");
                lv_obj_set_style_bg_color(objects.emi_header_badge_ready, lv_color_hex(0x7f1d1d), LV_PART_MAIN | LV_STATE_DEFAULT);
                lv_obj_set_style_text_color(objects.emi_header_badge_ready, lv_color_hex(0xf87171), LV_PART_MAIN | LV_STATE_DEFAULT);
            }
        }
        else
        {
            hUi->lastSampleCount = 0xFFFFFFFFU;
            if (objects.emi_lbl_btn_live != NULL)
            {
                lv_label_set_text_static(objects.emi_lbl_btn_live, "LIVE");
            }
            if (objects.emi_btn_hold_live != NULL)
            {
                lv_obj_set_style_bg_color(objects.emi_btn_hold_live, lv_color_hex(0x1e293b), LV_PART_MAIN | LV_STATE_DEFAULT);
            }
            if (objects.emi_header_badge_ready != NULL)
            {
                lv_label_set_text_static(objects.emi_header_badge_ready, "READY");
                lv_obj_set_style_bg_color(objects.emi_header_badge_ready, lv_color_hex(0x064e3b), LV_PART_MAIN | LV_STATE_DEFAULT);
                lv_obj_set_style_text_color(objects.emi_header_badge_ready, lv_color_hex(0x34d399), LV_PART_MAIN | LV_STATE_DEFAULT);
            }
        }
    }
}

/**
 * @brief Toque sobre la tarjeta emi_card_luminance para reiniciar Lux Min/Max.
 */
static void UI_EmiCardLuminance_EventHandler(lv_event_t *e)
{
    UIManager_HandleTypeDef *hUi = (UIManager_HandleTypeDef *)lv_event_get_user_data(e);
    if (hUi != NULL && hUi->hColor != NULL)
    {
        ColorMonitor_ResetEmissiveStats(hUi->hColor);
        hUi->lastSampleCount = 0xFFFFFFFFU;
    }
}

/**
 * @brief Boton Calib W (calibracion vectorial de blanco hacia D65).
 */
static void UI_BtnCalibW_EventHandler(lv_event_t *e)
{
    UIManager_HandleTypeDef *hUi = (UIManager_HandleTypeDef *)lv_event_get_user_data(e);
    if (hUi != NULL && hUi->hColor != NULL)
    {
        UI_WaitDmaIdle(hUi);
        if (ColorMonitor_CalibrateWhite(hUi->hColor) == SENSOR_OK)
        {
            if (objects.lbl_btn_calib_w != NULL)
            {
                lv_label_set_text_static(objects.lbl_btn_calib_w, "W OK!");
            }
            s_calibWFeedbackTick = HAL_GetTick();
        }
    }
}

/**
 * @brief Boton Calib K (calibracion de referencia negra / offset de oscuridad).
 */
static void UI_BtnCalibK_EventHandler(lv_event_t *e)
{
    UIManager_HandleTypeDef *hUi = (UIManager_HandleTypeDef *)lv_event_get_user_data(e);
    if (hUi != NULL && hUi->hColor != NULL)
    {
        UI_WaitDmaIdle(hUi);
        if (ColorMonitor_CalibrateDark(hUi->hColor) == SENSOR_OK)
        {
            if (objects.lbl_btn_calib_k != NULL)
            {
                lv_label_set_text_static(objects.lbl_btn_calib_k, "K OK!");
            }
            s_calibKFeedbackTick = HAL_GetTick();
        }
    }
}

/**
 * @brief Boton HOLD / LIVE (en EEZ Studio su etiqueta conservo el ID lbl_btn_rst).
 */
static void UI_BtnHoldLive_EventHandler(lv_event_t *e)
{
    UIManager_HandleTypeDef *hUi = (UIManager_HandleTypeDef *)lv_event_get_user_data(e);
    if (hUi != NULL)
    {
        hUi->isHold = !hUi->isHold;
        if (hUi->isHold)
        {
            if (objects.lbl_btn_rst != NULL)
            {
                lv_label_set_text_static(objects.lbl_btn_rst, "HOLD");
            }
            if (objects.btn_hold_live != NULL)
            {
                lv_obj_set_style_bg_color(objects.btn_hold_live, lv_color_hex(0xb91c1c), LV_PART_MAIN | LV_STATE_DEFAULT);
            }
            if (objects.header_badge_ready != NULL)
            {
                lv_label_set_text_static(objects.header_badge_ready, "HOLD");
                lv_obj_set_style_bg_color(objects.header_badge_ready, lv_color_hex(0x7f1d1d), LV_PART_MAIN | LV_STATE_DEFAULT);
                lv_obj_set_style_text_color(objects.header_badge_ready, lv_color_hex(0xf87171), LV_PART_MAIN | LV_STATE_DEFAULT);
            }
        }
        else
        {
            hUi->lastSampleCount = 0xFFFFFFFFU; /* Forzar refresco inmediato al salir de HOLD */
            if (objects.lbl_btn_rst != NULL)
            {
                lv_label_set_text_static(objects.lbl_btn_rst, "LIVE");
            }
            if (objects.btn_hold_live != NULL)
            {
                lv_obj_set_style_bg_color(objects.btn_hold_live, lv_color_hex(0x1e293b), LV_PART_MAIN | LV_STATE_DEFAULT);
            }
            if (objects.header_badge_ready != NULL)
            {
                lv_label_set_text_static(objects.header_badge_ready, "READY");
                lv_obj_set_style_bg_color(objects.header_badge_ready, lv_color_hex(0x064e3b), LV_PART_MAIN | LV_STATE_DEFAULT);
                lv_obj_set_style_text_color(objects.header_badge_ready, lv_color_hex(0x34d399), LV_PART_MAIN | LV_STATE_DEFAULT);
            }
        }
    }
}

/* ========================================================================== */
/* INICIALIZACION DEL GESTOR DE INTERFAZ                                      */
/* ========================================================================== */

Sensor_StatusTypeDef UIManager_Init(UIManager_HandleTypeDef *hUi, const UIManager_InitTypeDef *pInit)
{
    if (hUi == NULL || pInit == NULL || pInit->pHmiConfig == NULL)
    {
        return SENSOR_ERR_PARAM;
    }

    hUi->pInit             = pInit;
    hUi->hColor            = NULL;
    hUi->activeScreen      = SCREEN_ID_HOME_SCREEN;
    hUi->emiSrgbMode       = OPT4048_SRGB_MODE_LUMINANCE;
    hUi->lastRefreshTick   = 0U;
    hUi->lastSampleCount   = 0xFFFFFFFFU;
    hUi->lastDiagTick      = 0U;
    hUi->currentBrightness = pInit->defaultBrightness;
    hUi->isReady           = false;
    hUi->isHold            = false;
    hUi->isEmiHold         = false;
    hUi->isLedTestOn       = false;

    /* 1. Inicializar hardware HMI (Display ST7796S y Touch FT6336U) */
    HMI_StatusTypeDef hmiStatus = HMI_Manager_Init(&hUi->hHmi, pInit->pHmiConfig);
    if (hmiStatus != HMI_OK && hmiStatus != HMI_ERR_TOUCH)
    {
        Console_Printf("UI ERROR: Fallo al inicializar Display ST7796S (Cod. 0x%02X)\r\n", hmiStatus);
        return SENSOR_ERR_COMM;
    }

    /* 2. Inicializar adaptador de LVGL (Display, buffers, indev) */
    LVGL_Port_Init(&hUi->hHmi);

    /* 3. Crear pantallas generadas por EEZ Studio */
    ui_init();

    /* Deshabilitar scroll accidental en contenedores de iconos/barras de home_screen */
    if (objects.ctn_home_settings != NULL)   lv_obj_remove_flag(objects.ctn_home_settings, LV_OBJ_FLAG_SCROLLABLE);
    if (objects.ctn_reflective_icon != NULL) lv_obj_remove_flag(objects.ctn_reflective_icon, LV_OBJ_FLAG_SCROLLABLE);
    if (objects.cnt_emissive_icon != NULL)   lv_obj_remove_flag(objects.cnt_emissive_icon, LV_OBJ_FLAG_SCROLLABLE);

    /* Deshabilitar interaccion tactil y asegurar opacidad de pista (LV_PART_MAIN) en barras.
     * El tema por defecto de LVGL aplica LV_OPA_20 a LV_PART_MAIN en lv_slider, lo que vuelve
     * casi invisible el track #1E293B sobre tarjetas #12161F cuando el valor es 0%. */
    if (objects.bar_r != NULL)
    {
        lv_obj_remove_flag(objects.bar_r, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_style_bg_opa(objects.bar_r, LV_OPA_COVER, LV_PART_MAIN | LV_STATE_DEFAULT);
    }
    if (objects.bar_g != NULL)
    {
        lv_obj_remove_flag(objects.bar_g, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_style_bg_opa(objects.bar_g, LV_OPA_COVER, LV_PART_MAIN | LV_STATE_DEFAULT);
    }
    if (objects.bar_b != NULL)
    {
        lv_obj_remove_flag(objects.bar_b, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_style_bg_opa(objects.bar_b, LV_OPA_COVER, LV_PART_MAIN | LV_STATE_DEFAULT);
    }
    if (objects.bar_ref_coincidence != NULL)
    {
        lv_obj_remove_flag(objects.bar_ref_coincidence, LV_OBJ_FLAG_CLICKABLE);
        lv_slider_set_range(objects.bar_ref_coincidence, 0, 100);
        lv_obj_set_style_bg_opa(objects.bar_ref_coincidence, LV_OPA_COVER, LV_PART_MAIN | LV_STATE_DEFAULT);
    }

    /* Configurar barras y degradado CCT de 3 paradas en emissive_screen */
    if (objects.emi_bar_r != NULL)
    {
        lv_obj_remove_flag(objects.emi_bar_r, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_style_bg_opa(objects.emi_bar_r, LV_OPA_COVER, LV_PART_MAIN | LV_STATE_DEFAULT);
    }
    if (objects.emi_bar_g != NULL)
    {
        lv_obj_remove_flag(objects.emi_bar_g, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_style_bg_opa(objects.emi_bar_g, LV_OPA_COVER, LV_PART_MAIN | LV_STATE_DEFAULT);
    }
    if (objects.emi_bar_b != NULL)
    {
        lv_obj_remove_flag(objects.emi_bar_b, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_style_bg_opa(objects.emi_bar_b, LV_OPA_COVER, LV_PART_MAIN | LV_STATE_DEFAULT);
    }
    if (objects.emi_bar_cct_static != NULL)
    {
        const lv_color_t cctColors[3] = {
            lv_color_hex(0xea6300),
            lv_color_hex(0xffffff),
            lv_color_hex(0x3b82f6)
        };
        const uint8_t cctFracs[3] = { 0U, 166U, 255U };

        lv_obj_remove_flag(objects.emi_bar_cct_static, LV_OBJ_FLAG_CLICKABLE);
        lv_grad_init_stops(&s_emiCctGrad, cctColors, NULL, cctFracs, 3U);
        lv_grad_horizontal_init(&s_emiCctGrad);
        lv_obj_set_style_bg_grad(objects.emi_bar_cct_static, &s_emiCctGrad, LV_PART_INDICATOR | LV_STATE_DEFAULT);
    }
    if (objects.emi_bar_cct_dynamic != NULL)
    {
        lv_obj_remove_flag(objects.emi_bar_cct_dynamic, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_style_bg_opa(objects.emi_bar_cct_dynamic, LV_OPA_TRANSP, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_slider_set_value(objects.emi_bar_cct_dynamic, 652, LV_ANIM_OFF);
    }

    /* Ajustes de estilo y anti-scroll en tarjetas y barras de settings_screen */
    if (objects.header_ctn_1 != NULL)     lv_obj_remove_flag(objects.header_ctn_1, LV_OBJ_FLAG_SCROLLABLE);
    if (objects.card_brillo != NULL)      lv_obj_remove_flag(objects.card_brillo, LV_OBJ_FLAG_SCROLLABLE);
    if (objects.card_conv_time != NULL)   lv_obj_remove_flag(objects.card_conv_time, LV_OBJ_FLAG_SCROLLABLE);
    if (objects.card_ccm_qspi != NULL)    lv_obj_remove_flag(objects.card_ccm_qspi, LV_OBJ_FLAG_SCROLLABLE);
    if (objects.card_black_white != NULL) lv_obj_remove_flag(objects.card_black_white, LV_OBJ_FLAG_SCROLLABLE);

    if (objects.slider_brightness != NULL)
    {
        lv_obj_set_style_bg_color(objects.slider_brightness, lv_color_hex(0x1e293b), LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_bg_opa(objects.slider_brightness, LV_OPA_COVER, LV_PART_MAIN | LV_STATE_DEFAULT);
    }
    if (objects.bar_memory_space != NULL)
    {
        lv_obj_remove_flag(objects.bar_memory_space, LV_OBJ_FLAG_CLICKABLE);
        lv_slider_set_range(objects.bar_memory_space, 0, 100);
        lv_obj_set_style_bg_opa(objects.bar_memory_space, LV_OPA_COVER, LV_PART_MAIN | LV_STATE_DEFAULT);
    }

    /* Boton ATRAS en header_ctn_1 de settings_screen (respaldo hasta agregarlo en EEZ Studio) */
    if (objects.header_ctn_1 != NULL)
    {
        lv_obj_t *btnBack = lv_button_create(objects.header_ctn_1);
        lv_obj_set_pos(btnBack, 400, 3);
        lv_obj_set_size(btnBack, 74, 22);
        lv_obj_set_style_bg_color(btnBack, lv_color_hex(0xa62732), LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_bg_opa(btnBack, LV_OPA_COVER, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_radius(btnBack, 4, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_shadow_width(btnBack, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_pad_all(btnBack, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_add_event_cb(btnBack, UI_BtnSettingsBack_EventHandler, LV_EVENT_CLICKED, hUi);

        lv_obj_t *lblBack = lv_label_create(btnBack);
        lv_obj_set_style_align(lblBack, LV_ALIGN_CENTER, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_text_color(lblBack, lv_color_hex(0xffffff), LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_text_font(lblBack, &lv_font_montserrat_12, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_label_set_text_static(lblBack, "ATRAS");
    }

    /* Evitar saltos de linea o solapamiento con lbl_delta_e en nombres Pantone largos */
    if (objects.lbl_pantone_ref_number != NULL)
    {
        lv_obj_set_width(objects.lbl_pantone_ref_number, 142);
        lv_obj_set_style_text_align(objects.lbl_pantone_ref_number, LV_TEXT_ALIGN_LEFT, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_label_set_long_mode(objects.lbl_pantone_ref_number, LV_LABEL_LONG_SCROLL_CIRCULAR);
    }
    if (objects.lbl_pantone_ref_name != NULL)
    {
        lv_obj_set_width(objects.lbl_pantone_ref_name, 94);
        lv_obj_set_style_text_align(objects.lbl_pantone_ref_name, LV_TEXT_ALIGN_LEFT, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_label_set_long_mode(objects.lbl_pantone_ref_name, LV_LABEL_LONG_SCROLL_CIRCULAR);
    }

    /* Sincronizar texto inicial del boton HOLD/LIVE */
    if (objects.lbl_btn_rst != NULL)
    {
        lv_label_set_text_static(objects.lbl_btn_rst, "LIVE");
    }

    lv_mem_monitor_t mon;
    lv_mem_monitor(&mon);
    Console_Printf("LVGL MEM: Total=%lu, Free=%lu, Used=%lu (%d%%)\r\n",
                   (unsigned long)mon.total_size,
                   (unsigned long)mon.free_size,
                   (unsigned long)(mon.total_size - mon.free_size),
                   (int)mon.used_pct);

    /* 4. Enlazar callbacks de navegacion y botones tactiles */
    if (objects.btn_go_to_reflective_screen != NULL)
    {
        lv_obj_add_event_cb(objects.btn_go_to_reflective_screen, UI_BtnGoToReflective_EventHandler, LV_EVENT_CLICKED, hUi);
    }
    if (objects.btn_go_to_emissive_screen != NULL)
    {
        lv_obj_add_event_cb(objects.btn_go_to_emissive_screen, UI_BtnGoToEmissive_EventHandler, LV_EVENT_CLICKED, hUi);
    }
    if (objects.btn_go_to_settings_screen != NULL)
    {
        lv_obj_add_event_cb(objects.btn_go_to_settings_screen, UI_BtnGoToSettings_EventHandler, LV_EVENT_CLICKED, hUi);
    }
    if (objects.btn_go_to_home_screen != NULL)
    {
        lv_obj_add_event_cb(objects.btn_go_to_home_screen, UI_BtnGoToHome_EventHandler, LV_EVENT_CLICKED, hUi);
    }
    if (objects.btn_calib_w != NULL)
    {
        lv_obj_add_event_cb(objects.btn_calib_w, UI_BtnCalibW_EventHandler, LV_EVENT_CLICKED, hUi);
    }
    if (objects.btn_calib_k != NULL)
    {
        lv_obj_add_event_cb(objects.btn_calib_k, UI_BtnCalibK_EventHandler, LV_EVENT_CLICKED, hUi);
    }
    if (objects.btn_hold_live != NULL)
    {
        lv_obj_add_event_cb(objects.btn_hold_live, UI_BtnHoldLive_EventHandler, LV_EVENT_CLICKED, hUi);
    }

    /* Callbacks de emissive_screen */
    if (objects.emi_btn_go_to_home_screen != NULL)
    {
        lv_obj_add_event_cb(objects.emi_btn_go_to_home_screen, UI_BtnGoToHome_EventHandler, LV_EVENT_CLICKED, hUi);
    }
    if (objects.emi_btn_calib_white != NULL)
    {
        lv_obj_add_event_cb(objects.emi_btn_calib_white, UI_EmiBtnCalibWhite_EventHandler, LV_EVENT_CLICKED, hUi);
    }
    if (objects.emi_btn_toggle_mode != NULL)
    {
        lv_obj_add_event_cb(objects.emi_btn_toggle_mode, UI_EmiBtnToggleMode_EventHandler, LV_EVENT_CLICKED, hUi);
    }
    if (objects.emi_btn_hold_live != NULL)
    {
        lv_obj_add_event_cb(objects.emi_btn_hold_live, UI_EmiBtnHoldLive_EventHandler, LV_EVENT_CLICKED, hUi);
    }
    if (objects.emi_card_luminance != NULL)
    {
        lv_obj_add_flag(objects.emi_card_luminance, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(objects.emi_card_luminance, UI_EmiCardLuminance_EventHandler, LV_EVENT_CLICKED, hUi);
    }

    /* Callbacks de settings_screen */
    if (objects.slider_brightness != NULL)
    {
        lv_obj_add_event_cb(objects.slider_brightness, UI_SliderBrightness_EventHandler, LV_EVENT_VALUE_CHANGED, hUi);
        lv_obj_add_event_cb(objects.slider_brightness, UI_SliderBrightness_EventHandler, LV_EVENT_RELEASED, hUi);
    }
    if (objects.dropdown_conv_time != NULL)
    {
        lv_obj_add_event_cb(objects.dropdown_conv_time, UI_DropdownConvTime_EventHandler, LV_EVENT_READY, hUi);
        lv_obj_add_event_cb(objects.dropdown_conv_time, UI_DropdownConvTime_EventHandler, LV_EVENT_VALUE_CHANGED, hUi);
    }
    if (objects.btn_conv_time_dec != NULL)
    {
        lv_obj_add_event_cb(objects.btn_conv_time_dec, UI_BtnConvTimeDec_EventHandler, LV_EVENT_CLICKED, hUi);
    }
    if (objects.btn_conv_time_inc != NULL)
    {
        lv_obj_add_event_cb(objects.btn_conv_time_inc, UI_BtnConvTimeInc_EventHandler, LV_EVENT_CLICKED, hUi);
    }
    if (objects.sw_ccm != NULL)
    {
        lv_obj_add_event_cb(objects.sw_ccm, UI_SwitchCcm_EventHandler, LV_EVENT_VALUE_CHANGED, hUi);
    }
    if (objects.btn_test_leds_1 != NULL)
    {
        lv_obj_add_event_cb(objects.btn_test_leds_1, UI_BtnResetCalib_EventHandler, LV_EVENT_CLICKED, hUi);
    }
    if (objects.btn_test_leds != NULL)
    {
        lv_obj_add_event_cb(objects.btn_test_leds, UI_BtnTestLeds_EventHandler, LV_EVENT_CLICKED, hUi);
    }

    /* 5. Establecer brillo inicial de pantalla (0-100%) */
    UI_ApplyBrightnessUi(hUi, pInit->defaultBrightness, true);

    hUi->isReady = true;
    Console_Printf("UI INFO: Display ST7796S e interfaz EEZ/LVGL inicializados correctamente.\r\n");

    return SENSOR_OK;
}

Sensor_StatusTypeDef UIManager_AttachSensor(UIManager_HandleTypeDef *hUi, ColorMonitor_HandleTypeDef *hColor)
{
    if (hUi == NULL)
    {
        return SENSOR_ERR_PARAM;
    }
    hUi->hColor = hColor;

    /* Restaurar brillo guardado en QSPI si existe un ajuste previo valido */
    if (hColor != NULL)
    {
        uint8_t savedBr = ColorMonitor_GetSavedBrightness(hColor, hUi->pInit->defaultBrightness);
        UI_ApplyBrightnessUi(hUi, savedBr, true);
    }
    return SENSOR_OK;
}

/* ========================================================================== */
/* TAREA PRINCIPAL DE REFRESCO DE INTERFAZ                                    */
/* ========================================================================== */

void UIManager_Task(UIManager_HandleTypeDef *hUi)
{
    if (hUi == NULL || !hUi->isReady)
    {
        return;
    }

    uint32_t currentTick = HAL_GetTick();

    /* Restaurar etiquetas de botones tras feedback temporal */
    if (s_calibWFeedbackTick > 0U && (currentTick - s_calibWFeedbackTick) >= 1500U)
    {
        s_calibWFeedbackTick = 0U;
        if (objects.lbl_btn_calib_w != NULL)
        {
            lv_label_set_text_static(objects.lbl_btn_calib_w, "Calib W");
        }
    }
    if (s_calibKFeedbackTick > 0U && (currentTick - s_calibKFeedbackTick) >= 1500U)
    {
        s_calibKFeedbackTick = 0U;
        if (objects.lbl_btn_calib_k != NULL)
        {
            lv_label_set_text_static(objects.lbl_btn_calib_k, "Calib K");
        }
    }
    if (s_emiCalibFeedbackTick > 0U && (currentTick - s_emiCalibFeedbackTick) >= 1500U)
    {
        s_emiCalibFeedbackTick = 0U;
        if (objects.emi_lbl_btn_cal != NULL)
        {
            lv_label_set_text_static(objects.emi_lbl_btn_cal, "CAL. WHITE");
        }
    }
    if (s_rstCalibFeedbackTick > 0U && (currentTick - s_rstCalibFeedbackTick) >= 1500U)
    {
        s_rstCalibFeedbackTick = 0U;
        if (objects.lbl_btn_test_button_1 != NULL)
        {
            lv_label_set_text_static(objects.lbl_btn_test_button_1, "RST B/K");
        }
    }

    /* Actualizacion reactiva de reflective_screen: solo cuando esta activa y llega muestra nueva */
    if (hUi->activeScreen == SCREEN_ID_REFLECTIVE_SCREEN &&
        hUi->hColor != NULL &&
        !hUi->isHold)
    {
        if (hUi->hColor->sampleCount != hUi->lastSampleCount)
        {
            hUi->lastRefreshTick = currentTick;
            hUi->lastSampleCount = hUi->hColor->sampleCount;

            const ColorMonitor_DataTypeDef *pColor = ColorMonitor_GetData(hUi->hColor);
            if (pColor != NULL)
            {
                char strBuf[32];

                /* 1. Tarjeta Color Medido: Swatch izquierdo, HEX y barras sRGB */
                if (objects.box_color_medido != NULL)
                {
                    lv_color_t swatchColor = lv_color_make(pColor->r, pColor->g, pColor->b);
                    lv_obj_set_style_bg_color(objects.box_color_medido, swatchColor, LV_PART_MAIN | LV_STATE_DEFAULT);
                }

                if (objects.lbl_hex_med_value != NULL)
                {
                    snprintf(strBuf, sizeof(strBuf), "#%02X%02X%02X", pColor->r, pColor->g, pColor->b);
                    lv_label_set_text(objects.lbl_hex_med_value, strBuf);
                }

                if (objects.bar_r != NULL) lv_slider_set_value(objects.bar_r, pColor->r, LV_ANIM_OFF);
                if (objects.bar_g != NULL) lv_slider_set_value(objects.bar_g, pColor->g, LV_ANIM_OFF);
                if (objects.bar_b != NULL) lv_slider_set_value(objects.bar_b, pColor->b, LV_ANIM_OFF);

                if (objects.red_color_value != NULL)
                {
                    snprintf(strBuf, sizeof(strBuf), "%u", pColor->r);
                    lv_label_set_text(objects.red_color_value, strBuf);
                }
                if (objects.green_color_value != NULL)
                {
                    snprintf(strBuf, sizeof(strBuf), "%u", pColor->g);
                    lv_label_set_text(objects.green_color_value, strBuf);
                }
                if (objects.blue_color_value != NULL)
                {
                    snprintf(strBuf, sizeof(strBuf), "%u", pColor->b);
                    lv_label_set_text(objects.blue_color_value, strBuf);
                }

                if (objects.red_srgb_value != NULL)
                {
                    snprintf(strBuf, sizeof(strBuf), "%.2f", (double)pColor->r_norm);
                    lv_label_set_text(objects.red_srgb_value, strBuf);
                }
                if (objects.green_srgb_value != NULL)
                {
                    snprintf(strBuf, sizeof(strBuf), "%.2f", (double)pColor->g_norm);
                    lv_label_set_text(objects.green_srgb_value, strBuf);
                }
                if (objects.blue_srgb_value != NULL)
                {
                    snprintf(strBuf, sizeof(strBuf), "%.2f", (double)pColor->b_norm);
                    lv_label_set_text(objects.blue_srgb_value, strBuf);
                }

                /* 2. Tarjeta CIE L*a*b* (calculados en ColorMonitor con FPU float) */
                if (objects.lab_l_value != NULL)
                {
                    snprintf(strBuf, sizeof(strBuf), "%.1f", (double)pColor->labL);
                    lv_label_set_text(objects.lab_l_value, strBuf);
                }
                if (objects.lab_a_value != NULL)
                {
                    snprintf(strBuf, sizeof(strBuf), "%+.1f", (double)pColor->labA);
                    lv_label_set_text(objects.lab_a_value, strBuf);
                }
                if (objects.lab_b_value != NULL)
                {
                    snprintf(strBuf, sizeof(strBuf), "%+.1f", (double)pColor->labB);
                    lv_label_set_text(objects.lab_b_value, strBuf);
                }

                /* 3. Split Swatch derecho + Tarjeta REF. PANTONE */
                const Pantone_MatchResult_t *pMatch = &pColor->pantone;

                if (objects.lbl_hex_ref_value != NULL)
                {
                    lv_color_t refColor = lv_color_make(pMatch->r, pMatch->g, pMatch->b);
                    lv_obj_set_style_bg_color(objects.lbl_hex_ref_value, refColor, LV_PART_MAIN | LV_STATE_DEFAULT);
                }
                if (objects.lbl_swatch_hex_1 != NULL)
                {
                    snprintf(strBuf, sizeof(strBuf), "#%02X%02X%02X", pMatch->r, pMatch->g, pMatch->b);
                    lv_label_set_text(objects.lbl_swatch_hex_1, strBuf);
                }

                if (objects.lbl_pantone_ref_number != NULL && pMatch->code != NULL)
                {
                    lv_label_set_text_static(objects.lbl_pantone_ref_number, pMatch->code);
                }
                if (objects.lbl_pantone_ref_name != NULL && pMatch->name != NULL)
                {
                    lv_label_set_text_static(objects.lbl_pantone_ref_name, pMatch->name);
                }
                if (objects.lbl_ref_percent != NULL)
                {
                    snprintf(strBuf, sizeof(strBuf), "%u %%", (unsigned int)pMatch->matchPct);
                    lv_label_set_text(objects.lbl_ref_percent, strBuf);
                }

                /* Semaforo visual de coincidencia segun Delta-E (<2.0, <4.5, >=4.5) */
                lv_color_t  barColor;
                lv_color_t  statusColor;
                lv_color_t  badgeBgColor;
                lv_color_t  badgeBorderColor;
                const char *statusText;

                if (pMatch->deltaE < 2.0f)
                {
                    barColor         = lv_color_hex(0x1dad33);
                    statusColor      = lv_color_hex(0x34d399);
                    badgeBgColor     = lv_color_hex(0x179124);
                    badgeBorderColor = lv_color_hex(0x75e88c);
                    statusText       = "COINC. EXACTA";
                }
                else if (pMatch->deltaE < 4.5f)
                {
                    barColor         = lv_color_hex(0xf59e0b);
                    statusColor      = lv_color_hex(0xfcd34d);
                    badgeBgColor     = lv_color_hex(0xb45309);
                    badgeBorderColor = lv_color_hex(0xfcd34d);
                    statusText       = "COINC. CERCANA";
                }
                else
                {
                    barColor         = lv_color_hex(0xef4444);
                    statusColor      = lv_color_hex(0xf87171);
                    badgeBgColor     = lv_color_hex(0xbe123c);
                    badgeBorderColor = lv_color_hex(0xfda4af);
                    statusText       = "DESVIADO";
                }

                /* Badge Delta-E con simbolo griego Δ (UTF-8: 0xCE 0x94) */
                if (objects.lbl_delta_e != NULL)
                {
                    if (pMatch->deltaE < 10.0f)
                    {
                        snprintf(strBuf, sizeof(strBuf), "\xCE\x94" "E %.1f", (double)pMatch->deltaE);
                    }
                    else
                    {
                        snprintf(strBuf, sizeof(strBuf), "\xCE\x94" "E %.0f", (double)pMatch->deltaE);
                    }
                    lv_obj_set_style_bg_color(objects.lbl_delta_e, badgeBgColor, LV_PART_MAIN | LV_STATE_DEFAULT);
                    lv_obj_set_style_border_color(objects.lbl_delta_e, badgeBorderColor, LV_PART_MAIN | LV_STATE_DEFAULT);
                    lv_label_set_text(objects.lbl_delta_e, strBuf);
                }

                if (objects.lbl_deviation != NULL)
                {
                    lv_obj_set_style_text_color(objects.lbl_deviation, statusColor, LV_PART_MAIN | LV_STATE_DEFAULT);
                    lv_label_set_text_static(objects.lbl_deviation, statusText);
                }
                if (objects.bar_ref_coincidence != NULL)
                {
                    lv_obj_set_style_bg_color(objects.bar_ref_coincidence, barColor, LV_PART_INDICATOR | LV_STATE_DEFAULT);
                    lv_slider_set_value(objects.bar_ref_coincidence, (int32_t)pMatch->matchPct, LV_ANIM_OFF);
                }

                /* 4. Tarjeta Espacio CIE 1931: Coordenadas x, y, Y% y Cursor */
                if (objects.lbl_cie_x_value != NULL)
                {
                    snprintf(strBuf, sizeof(strBuf), "%.4f", (double)pColor->x);
                    lv_label_set_text(objects.lbl_cie_x_value, strBuf);
                }
                if (objects.lbl_cie_y_value != NULL)
                {
                    snprintf(strBuf, sizeof(strBuf), "%.4f", (double)pColor->y);
                    lv_label_set_text(objects.lbl_cie_y_value, strBuf);
                }
                if (objects.lbl_cie_z_value != NULL)
                {
                    snprintf(strBuf, sizeof(strBuf), "%.1f%%", (double)pColor->reflectanceY);
                    lv_label_set_text(objects.lbl_cie_z_value, strBuf);
                }

                /* Posicionamiento dinamico del cursor sobre el diagrama CIE 1931 */
                if (objects.cursor_cie_dot != NULL && pColor->x >= 0.0f && pColor->y >= 0.0f)
                {
                    float px_x = (pColor->x / CIE_X_MAX) * CIE_IMG_WIDTH;
                    float px_y = CIE_IMG_HEIGHT - ((pColor->y / CIE_Y_MAX) * CIE_IMG_HEIGHT);

                    int32_t dot_x = (int32_t)(px_x - (float)CIE_DOT_RADIUS + 0.5f);
                    int32_t dot_y = (int32_t)(px_y - (float)CIE_DOT_RADIUS + 0.5f);

                    if (dot_x < 0) dot_x = 0;
                    if (dot_x > (int32_t)(CIE_IMG_WIDTH - 8.0f)) dot_x = (int32_t)(CIE_IMG_WIDTH - 8.0f);
                    if (dot_y < 0) dot_y = 0;
                    if (dot_y > (int32_t)(CIE_IMG_HEIGHT - 8.0f)) dot_y = (int32_t)(CIE_IMG_HEIGHT - 8.0f);

                    lv_obj_set_pos(objects.cursor_cie_dot, dot_x, dot_y);
                }
            }
        }
    }
    /* Actualizacion reactiva de emissive_screen: solo cuando esta activa y llega muestra nueva */
    else if (hUi->activeScreen == SCREEN_ID_EMISSIVE_SCREEN &&
             hUi->hColor != NULL &&
             !hUi->isEmiHold)
    {
        if (hUi->hColor->sampleCount != hUi->lastSampleCount)
        {
            hUi->lastRefreshTick = currentTick;
            hUi->lastSampleCount = hUi->hColor->sampleCount;

            const ColorMonitor_DataTypeDef *pColor = ColorMonitor_GetData(hUi->hColor);
            if (pColor != NULL)
            {
                char strBuf[32];

                /* 1. Tarjeta Color Medido: Swatch, HEX y barras sRGB */
                if (objects.emi_swatch_box != NULL)
                {
                    lv_color_t swatchColor = lv_color_make(pColor->r, pColor->g, pColor->b);
                    lv_obj_set_style_bg_color(objects.emi_swatch_box, swatchColor, LV_PART_MAIN | LV_STATE_DEFAULT);
                }
                if (objects.emi_lbl_swatch_hex != NULL)
                {
                    snprintf(strBuf, sizeof(strBuf), "#%02X%02X%02X", pColor->r, pColor->g, pColor->b);
                    lv_label_set_text(objects.emi_lbl_swatch_hex, strBuf);
                }

                if (objects.emi_bar_r != NULL) lv_slider_set_value(objects.emi_bar_r, pColor->r, LV_ANIM_OFF);
                if (objects.emi_bar_g != NULL) lv_slider_set_value(objects.emi_bar_g, pColor->g, LV_ANIM_OFF);
                if (objects.emi_bar_b != NULL) lv_slider_set_value(objects.emi_bar_b, pColor->b, LV_ANIM_OFF);

                if (objects.emi_red_color_value != NULL)
                {
                    snprintf(strBuf, sizeof(strBuf), "%u", pColor->r);
                    lv_label_set_text(objects.emi_red_color_value, strBuf);
                }
                if (objects.emi_green_color_value != NULL)
                {
                    snprintf(strBuf, sizeof(strBuf), "%u", pColor->g);
                    lv_label_set_text(objects.emi_green_color_value, strBuf);
                }
                if (objects.emi_blue_color_value != NULL)
                {
                    snprintf(strBuf, sizeof(strBuf), "%u", pColor->b);
                    lv_label_set_text(objects.emi_blue_color_value, strBuf);
                }

                if (objects.emi_red_srgb_value != NULL)
                {
                    snprintf(strBuf, sizeof(strBuf), "%.2f", (double)pColor->r_norm);
                    lv_label_set_text(objects.emi_red_srgb_value, strBuf);
                }
                if (objects.emi_green_srgb_value != NULL)
                {
                    snprintf(strBuf, sizeof(strBuf), "%.2f", (double)pColor->g_norm);
                    lv_label_set_text(objects.emi_green_srgb_value, strBuf);
                }
                if (objects.emi_blue_srgb_value != NULL)
                {
                    snprintf(strBuf, sizeof(strBuf), "%.2f", (double)pColor->b_norm);
                    lv_label_set_text(objects.emi_blue_srgb_value, strBuf);
                }

                /* 2. Tarjeta Iluminancia (Actual, Min y Max) */
                if (objects.emi_lbl_lux_value != NULL)
                {
                    snprintf(strBuf, sizeof(strBuf), "%.1f", (double)pColor->lux);
                    lv_label_set_text(objects.emi_lbl_lux_value, strBuf);
                }
                if (objects.emi_lbl_lux_min_value != NULL)
                {
                    snprintf(strBuf, sizeof(strBuf), "%.1f", (double)pColor->luxMin);
                    lv_label_set_text(objects.emi_lbl_lux_min_value, strBuf);
                }
                if (objects.emi_lbl_lux_max_value != NULL)
                {
                    snprintf(strBuf, sizeof(strBuf), "%.1f", (double)pColor->luxMax);
                    lv_label_set_text(objects.emi_lbl_lux_max_value, strBuf);
                }

                /* 3. Tarjeta Temperatura de Color (CCT + indicador Mired) */
                if (objects.emi_lbl_temp_value != NULL)
                {
                    if (pColor->cct > 0.0f)
                    {
                        snprintf(strBuf, sizeof(strBuf), "%lu", (unsigned long)(pColor->cct + 0.5f));
                        lv_label_set_text(objects.emi_lbl_temp_value, strBuf);
                    }
                    else
                    {
                        lv_label_set_text_static(objects.emi_lbl_temp_value, "---");
                    }
                }
                if (objects.emi_bar_cct_dynamic != NULL)
                {
                    int32_t barVal = 0;
                    if (pColor->cct > 0.0f)
                    {
                        float mired = 1000000.0f / pColor->cct;
                        float norm  = (CCT_BAR_MIRED_MAX - mired) / (CCT_BAR_MIRED_MAX - CCT_BAR_MIRED_MIN);
                        if (norm < 0.0f) norm = 0.0f;
                        if (norm > 1.0f) norm = 1.0f;
                        barVal = (int32_t)(norm * CCT_BAR_SCALE_MAX + 0.5f);
                    }
                    lv_slider_set_value(objects.emi_bar_cct_dynamic, barVal, LV_ANIM_OFF);
                }

                /* 4. Tarjeta Espacio CIE 1931: Coordenadas x, y, z y Cursor */
                if (objects.emi_lbl_cie_x_value != NULL)
                {
                    snprintf(strBuf, sizeof(strBuf), "%.4f", (double)pColor->x);
                    lv_label_set_text(objects.emi_lbl_cie_x_value, strBuf);
                }
                if (objects.emi_lbl_cie_y_value != NULL)
                {
                    snprintf(strBuf, sizeof(strBuf), "%.4f", (double)pColor->y);
                    lv_label_set_text(objects.emi_lbl_cie_y_value, strBuf);
                }
                if (objects.emi_lbl_cie_z_value != NULL)
                {
                    snprintf(strBuf, sizeof(strBuf), "%.4f", (double)pColor->z);
                    lv_label_set_text(objects.emi_lbl_cie_z_value, strBuf);
                }

                if (objects.emi_cursor_cie_dot != NULL && pColor->x >= 0.0f && pColor->y >= 0.0f)
                {
                    float px_x = (pColor->x / CIE_X_MAX) * CIE_IMG_WIDTH;
                    float px_y = CIE_IMG_HEIGHT - ((pColor->y / CIE_Y_MAX) * CIE_IMG_HEIGHT);

                    int32_t dot_x = (int32_t)(px_x - (float)CIE_DOT_RADIUS + 0.5f);
                    int32_t dot_y = (int32_t)(px_y - (float)CIE_DOT_RADIUS + 0.5f);

                    if (dot_x < 0) dot_x = 0;
                    if (dot_x > (int32_t)(CIE_IMG_WIDTH - 8.0f)) dot_x = (int32_t)(CIE_IMG_WIDTH - 8.0f);
                    if (dot_y < 0) dot_y = 0;
                    if (dot_y > (int32_t)(CIE_IMG_HEIGHT - 8.0f)) dot_y = (int32_t)(CIE_IMG_HEIGHT - 8.0f);

                    lv_obj_set_pos(objects.emi_cursor_cie_dot, dot_x, dot_y);
                }
            }
        }
    }
    /* Refresco periodico (1 Hz) de diagnostico de hardware mientras settings_screen este activa */
    else if (hUi->activeScreen == SCREEN_ID_SETTINGS_SCREEN)
    {
        if ((currentTick - hUi->lastDiagTick) >= UI_SETTINGS_DIAG_MS)
        {
            hUi->lastDiagTick = currentTick;
            UI_RefreshSettingsDiagnostics(hUi);
        }
    }

    /* Ejecutar bucle interno de temporizacion y renderizado de LVGL */
    LVGL_Port_Task();

    /* Guardado diferido de brillo en QSPI (450 ms tras el ultimo movimiento, con DMA SPI1 libre) */
    if (s_brightnessSavePending &&
        !hUi->hHmi.hLcd.isDmaBusy &&
        (HAL_GetTick() - s_brightnessSaveTick) >= 450U)
    {
        s_brightnessSavePending = false;
        if (hUi->hColor != NULL)
        {
            UI_WaitDmaIdle(hUi);
            Console_Printf("[SETTINGS] Guardando brillo=%u%% en QSPI...\r\n",
                           (unsigned int)hUi->currentBrightness);
            ColorMonitor_SetSavedBrightness(hUi->hColor, hUi->currentBrightness);
        }
    }
}
