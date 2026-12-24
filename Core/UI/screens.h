#ifndef EEZ_LVGL_UI_SCREENS_H
#define EEZ_LVGL_UI_SCREENS_H

#include <lvgl/lvgl.h>

#ifdef __cplusplus
extern "C" {
#endif

// Screens

enum ScreensEnum {
    _SCREEN_ID_FIRST = 1,
    SCREEN_ID_HOME_SCREEN = 1,
    SCREEN_ID_REFLECTIVE_SCREEN = 2,
    SCREEN_ID_EMISSIVE_SCREEN = 3,
    SCREEN_ID_SETTINGS_SCREEN = 4,
    _SCREEN_ID_LAST = 4
};

typedef struct _objects_t {
    lv_obj_t *home_screen;
    lv_obj_t *reflective_screen;
    lv_obj_t *emissive_screen;
    lv_obj_t *settings_screen;
    lv_obj_t *obj0;
    lv_obj_t *ctn_home_header;
    lv_obj_t *header_lbl_title_1;
    lv_obj_t *cnt_reflective_mode;
    lv_obj_t *lbl_reflective_point3;
    lv_obj_t *lbl_reflective_point2;
    lv_obj_t *btn_go_to_reflective_screen;
    lv_obj_t *lbl_btn_reflective;
    lv_obj_t *ctn_reflective_icon;
    lv_obj_t *reflective_icon;
    lv_obj_t *lbl_reflective_title;
    lv_obj_t *lbl_reflective_subtitle;
    lv_obj_t *lbl_reflective_point1;
    lv_obj_t *lbl_home_leds_on;
    lv_obj_t *cnt_emissive_mode;
    lv_obj_t *cnt_emissive_icon;
    lv_obj_t *emissive_icon;
    lv_obj_t *lbl_home_leds_off;
    lv_obj_t *lbl_emissive_title;
    lv_obj_t *lbl_emissive_subtitle;
    lv_obj_t *lbl_emissive_point1;
    lv_obj_t *lbl_emissive_point2;
    lv_obj_t *lbl_emissive_point3;
    lv_obj_t *btn_go_to_emissive_screen;
    lv_obj_t *lbl_btn_emissive;
    lv_obj_t *ctn_home_settings;
    lv_obj_t *cnt_settings_icon;
    lv_obj_t *lbl_settings_title;
    lv_obj_t *btn_go_to_settings_screen;
    lv_obj_t *lbl_btn_settings;
    lv_obj_t *header_lbl_title_2;
    lv_obj_t *obj1;
    lv_obj_t *obj2;
    lv_obj_t *header_ctn;
    lv_obj_t *header_lbl_range;
    lv_obj_t *header_lbl_range_title;
    lv_obj_t *header_lbl_title;
    lv_obj_t *header_badge_ready;
    lv_obj_t *card_color;
    lv_obj_t *red_srgb_value;
    lv_obj_t *red_color_value;
    lv_obj_t *bar_b;
    lv_obj_t *lbl_rgb_b;
    lv_obj_t *lbl_rgb_g;
    lv_obj_t *lbl_rgb_r;
    lv_obj_t *bar_g;
    lv_obj_t *bar_r;
    lv_obj_t *lbl_color_title;
    lv_obj_t *lbl_hex_med_value;
    lv_obj_t *box_color_medido;
    lv_obj_t *green_color_value;
    lv_obj_t *blue_color_value;
    lv_obj_t *green_srgb_value;
    lv_obj_t *blue_srgb_value;
    lv_obj_t *lbl_hex_ref_value;
    lv_obj_t *lbl_swatch_hex_1;
    lv_obj_t *card_ref_pantone;
    lv_obj_t *lbl_delta_e;
    lv_obj_t *lbl_deviation;
    lv_obj_t *bar_ref_coincidence;
    lv_obj_t *lbl_pantone_ref_name;
    lv_obj_t *lbl_pantone_ref_number;
    lv_obj_t *lbl_ref_lpantone_title;
    lv_obj_t *lbl_ref_percent;
    lv_obj_t *card_cie_lab;
    lv_obj_t *lbl_temp_title;
    lv_obj_t *cnt_cie_lab_values;
    lv_obj_t *lbl_cie_l;
    lv_obj_t *lab_l_value;
    lv_obj_t *lbl_cie_a;
    lv_obj_t *lab_a_value;
    lv_obj_t *lbl_cie_b;
    lv_obj_t *lab_b_value;
    lv_obj_t *card_cie;
    lv_obj_t *cnt_xyz;
    lv_obj_t *lbl_cie_x;
    lv_obj_t *lbl_cie_x_value;
    lv_obj_t *lbl_cie_y;
    lv_obj_t *lbl_cie_y_value;
    lv_obj_t *lbl_cie_z;
    lv_obj_t *lbl_cie_z_value;
    lv_obj_t *ctn_img_holder;
    lv_obj_t *img_cie_diagram;
    lv_obj_t *cursor_cie_dot;
    lv_obj_t *lbl_cie_title;
    lv_obj_t *footer_ctn;
    lv_obj_t *btn_go_to_home_screen;
    lv_obj_t *lbl_btn_back;
    lv_obj_t *btn_calib_w;
    lv_obj_t *lbl_btn_calib_w;
    lv_obj_t *btn_calib_k;
    lv_obj_t *lbl_btn_calib_k;
    lv_obj_t *btn_hold_live;
    lv_obj_t *lbl_btn_rst;
    lv_obj_t *emi_header_ctn;
    lv_obj_t *emi_header_lbl_mode_title;
    lv_obj_t *emi_header_lbl_mode;
    lv_obj_t *emi_header_lbl_range;
    lv_obj_t *emi_header_lbl_range_title;
    lv_obj_t *emi_header_lbl_title;
    lv_obj_t *emi_header_badge_ready;
    lv_obj_t *emi_card_color;
    lv_obj_t *emi_red_srgb_value;
    lv_obj_t *emi_red_color_value;
    lv_obj_t *emi_bar_b;
    lv_obj_t *emi_lbl_rgb_b;
    lv_obj_t *emi_lbl_rgb_g;
    lv_obj_t *emi_lbl_rgb_r;
    lv_obj_t *emi_bar_g;
    lv_obj_t *emi_bar_r;
    lv_obj_t *emi_lbl_color_title;
    lv_obj_t *emi_lbl_swatch_hex;
    lv_obj_t *emi_swatch_box;
    lv_obj_t *emi_green_color_value;
    lv_obj_t *emi_blue_color_value;
    lv_obj_t *emi_green_srgb_value;
    lv_obj_t *emi_blue_srgb_value;
    lv_obj_t *emi_card_luminance;
    lv_obj_t *emi_lbl_lux_min;
    lv_obj_t *emi_lbl_lux_min_value;
    lv_obj_t *emi_lbl_lux_magnitude;
    lv_obj_t *emi_lbl_lux_value;
    lv_obj_t *emi_lbl_luminance_title;
    lv_obj_t *emi_lbl_lux_max;
    lv_obj_t *emi_lbl_lux_max_value;
    lv_obj_t *emi_card_temperature;
    lv_obj_t *emi_bar_cct_static;
    lv_obj_t *emi_bar_cct_dynamic;
    lv_obj_t *emi_lbl_temp_magnitude;
    lv_obj_t *emi_lbl_temp_value;
    lv_obj_t *emi_lbl_temp_title;
    lv_obj_t *emi_lbl_temp_indicator1;
    lv_obj_t *emi_lbl_temp_indicator2;
    lv_obj_t *emi_lbl_temp_indicator3;
    lv_obj_t *emi_card_cie;
    lv_obj_t *emi_cnt_xyz;
    lv_obj_t *emi_lbl_cie_x;
    lv_obj_t *emi_lbl_cie_x_value;
    lv_obj_t *emi_lbl_cie_y;
    lv_obj_t *emi_lbl_cie_y_value;
    lv_obj_t *emi_lbl_cie_z;
    lv_obj_t *emi_lbl_cie_z_value;
    lv_obj_t *emi_ctn_img_holder;
    lv_obj_t *emi_img_cie_diagram;
    lv_obj_t *emi_cursor_cie_dot;
    lv_obj_t *emi_lbl_cie_title;
    lv_obj_t *emi_footer_ctn;
    lv_obj_t *emi_btn_go_to_home_screen;
    lv_obj_t *emi_lbl_btn_calib;
    lv_obj_t *emi_btn_toggle_mode;
    lv_obj_t *emi_lbl_btn_mode;
    lv_obj_t *emi_btn_hold_live;
    lv_obj_t *emi_lbl_btn_live;
    lv_obj_t *emi_btn_calib_white;
    lv_obj_t *emi_lbl_btn_cal;
    lv_obj_t *header_ctn_1;
    lv_obj_t *header_lbl_diagnostig_title;
    lv_obj_t *card_brillo;
    lv_obj_t *lbl_min_brightness;
    lv_obj_t *lbl_color_title_1;
    lv_obj_t *lbl_brightness_value;
    lv_obj_t *lbl_max_brightness;
    lv_obj_t *slider_brightness;
    lv_obj_t *card_diagnostico;
    lv_obj_t *lbl_diagnostig_title;
    lv_obj_t *lbl_mcu;
    lv_obj_t *lbl_opt4048;
    lv_obj_t *lbl_touch_driver;
    lv_obj_t *lbl_ext_memory;
    lv_obj_t *lbl_i2c_error;
    lv_obj_t *lbl_opt4048_value;
    lv_obj_t *lbl_touch_driver_value;
    lv_obj_t *lbl_ext_memory_value;
    lv_obj_t *lbl_i2c_error_value;
    lv_obj_t *obj3;
    lv_obj_t *heap_space_value;
    lv_obj_t *bar_memory_space;
    lv_obj_t *card_conv_time;
    lv_obj_t *btn_conv_time_inc;
    lv_obj_t *btn_conv_time_dec;
    lv_obj_t *dropdown_conv_time;
    lv_obj_t *lbl_conv_time_title;
    lv_obj_t *lbl_ch_conv_time;
    lv_obj_t *card_ccm_qspi;
    lv_obj_t *btn_test_leds_1;
    lv_obj_t *lbl_btn_test_button_1;
    lv_obj_t *lbl_color_title_5;
    lv_obj_t *lbl_i2c_error_1;
    lv_obj_t *obj4;
    lv_obj_t *obj5;
    lv_obj_t *sw_ccm;
    lv_obj_t *obj6;
    lv_obj_t *card_black_white;
    lv_obj_t *btn_test_leds;
    lv_obj_t *lbl_btn_test_button;
    lv_obj_t *lbl_white_value_lux;
    lv_obj_t *lbl_black_value_lux;
    lv_obj_t *lbl_tristimulus_white;
    lv_obj_t *lbl_tristimulus_black;
    lv_obj_t *lbl_mcu_value;
} objects_t;

extern objects_t objects;

void create_screen_home_screen();
void tick_screen_home_screen();

void create_screen_reflective_screen();
void tick_screen_reflective_screen();

void create_screen_emissive_screen();
void tick_screen_emissive_screen();

void create_screen_settings_screen();
void tick_screen_settings_screen();

void tick_screen_by_id(enum ScreensEnum screenId);
void tick_screen(int screen_index);

void create_screens();

#ifdef __cplusplus
}
#endif

#endif /*EEZ_LVGL_UI_SCREENS_H*/