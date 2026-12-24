#ifndef EEZ_LVGL_UI_FONTS_H
#define EEZ_LVGL_UI_FONTS_H

#include <lvgl/lvgl.h>

#ifdef __cplusplus
extern "C" {
#endif

extern const lv_font_t ui_font_font_abeezee_regular_24;
extern const lv_font_t ui_font_font_abeezee_regular_18;
extern const lv_font_t ui_font_font_abeezee_regular_12;
extern const lv_font_t ui_font_font_abeezee_regular_28;
extern const lv_font_t ui_font_font_abeezee_regular_10;
extern const lv_font_t ui_font_font_amiko_bold_18px;
extern const lv_font_t ui_font_font_amiko_bold_16px;
extern const lv_font_t ui_font_font_amiko_regular_14px;
extern const lv_font_t ui_font_font_amiko_regular_12px;
extern const lv_font_t ui_font_font_amiko_regular_10px;
extern const lv_font_t ui_font_font_amiko_bold_24px;
extern const lv_font_t ui_font_font_amiko_regular_18px;
extern const lv_font_t ui_font_font_amiko_bold_14px;
extern const lv_font_t ui_font_font_amiko_bold_10_px;

#ifndef EXT_FONT_DESC_T
#define EXT_FONT_DESC_T
typedef struct _ext_font_desc_t {
    const char *name;
    const void *font_ptr;
} ext_font_desc_t;
#endif

extern ext_font_desc_t fonts[];

#ifdef __cplusplus
}
#endif

#endif /*EEZ_LVGL_UI_FONTS_H*/