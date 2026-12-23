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

static uint32_t s_calibWFeedbackTick = 0U;
static uint32_t s_calibKFeedbackTick = 0U;

/* ========================================================================== */
/* EVENT HANDLERS DE NAVEGACION Y BOTONES TACTILES                            */
/* ========================================================================== */

/**
 * @brief Boton en home_screen para entrar al modo Reflectivo (reflective_screen).
 */
static void UI_BtnGoToReflective_EventHandler(lv_event_t *e)
{
    UIManager_HandleTypeDef *hUi = (UIManager_HandleTypeDef *)lv_event_get_user_data(e);
    if (hUi != NULL)
    {
        hUi->activeScreen    = SCREEN_ID_REFLECTIVE_SCREEN;
        hUi->lastSampleCount = 0xFFFFFFFFU; /* Forzar refresco inmediato al entrar */
        loadScreen(SCREEN_ID_REFLECTIVE_SCREEN);
        Console_Printf("[UI] Cambio de pantalla -> reflective_screen\r\n");
    }
}

/**
 * @brief Boton ATRAS en reflective_screen para volver al menu principal (home_screen).
 */
static void UI_BtnGoToHome_EventHandler(lv_event_t *e)
{
    UIManager_HandleTypeDef *hUi = (UIManager_HandleTypeDef *)lv_event_get_user_data(e);
    if (hUi != NULL)
    {
        hUi->activeScreen = SCREEN_ID_HOME_SCREEN;
        loadScreen(SCREEN_ID_HOME_SCREEN);
        Console_Printf("[UI] Cambio de pantalla -> home_screen\r\n");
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

    hUi->pInit           = pInit;
    hUi->hColor          = NULL;
    hUi->activeScreen    = SCREEN_ID_HOME_SCREEN;
    hUi->lastRefreshTick = 0U;
    hUi->lastSampleCount = 0xFFFFFFFFU;
    hUi->isReady         = false;
    hUi->isHold          = false;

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

    /* 4. Enlazar callbacks de navegacion en home_screen y botones tactiles de reflective_screen */
    if (objects.btn_go_to_reflective_screen != NULL)
    {
        lv_obj_add_event_cb(objects.btn_go_to_reflective_screen, UI_BtnGoToReflective_EventHandler, LV_EVENT_CLICKED, hUi);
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

    /* 5. Establecer brillo inicial de pantalla (0-100%) */
    HMI_Manager_SetBrightness(&hUi->hHmi, pInit->defaultBrightness);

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

    /* Ejecutar bucle interno de temporizacion y renderizado de LVGL */
    LVGL_Port_Task();
}
