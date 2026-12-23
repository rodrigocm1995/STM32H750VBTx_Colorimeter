#include "images.h"

const ext_img_desc_t images[4] = {
    { "img_cie_diagram", &img_img_cie_diagram },
    { "reflective_img", &img_reflective_img },
    { "emissive_img", &img_emissive_img },
    { "settings_img", &img_settings_img },
};