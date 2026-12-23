#ifndef EEZ_LVGL_UI_SCREENS_H
#define EEZ_LVGL_UI_SCREENS_H

#include <lvgl/lvgl.h>

#ifdef __cplusplus
extern "C" {
#endif

// Screens

enum ScreensEnum {
    _SCREEN_ID_FIRST = 1,
    SCREEN_ID_MAIN = 1,
    _SCREEN_ID_LAST = 1
};

typedef struct _objects_t {
    lv_obj_t *main;
    lv_obj_t *header_ctn;
    lv_obj_t *header_lbl_mode_title;
    lv_obj_t *header_lbl_mode;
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
    lv_obj_t *btn_calib_white;
    lv_obj_t *lbl_btn_medir;
    lv_obj_t *btn_calib_w;
    lv_obj_t *lbl_btn_calib_w;
    lv_obj_t *btn_calib_k;
    lv_obj_t *lbl_btn_calib_k;
    lv_obj_t *btn_hold_live;
    lv_obj_t *lbl_btn_rst;
} objects_t;

extern objects_t objects;

void create_screen_main();
void tick_screen_main();

void tick_screen_by_id(enum ScreensEnum screenId);
void tick_screen(int screen_index);

void create_screens();

#ifdef __cplusplus
}
#endif

#endif /*EEZ_LVGL_UI_SCREENS_H*/