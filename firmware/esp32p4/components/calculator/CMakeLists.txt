# calc.c: Kern's main/utils/calc.c, see ../../LICENSE-kern. The fonts: digits and
# signs of Montserrat Medium (SIL OFL 1.1) and one Font Awesome 5 icon (SIL OFL
# 1.1), from the files LVGL ships, with lv_font_conv 1.5.3 as their heads say.
idf_component_register(SRCS "calc.c" "calc_15.c" "calc_20.c" "calc_26.c" "calc_40.c" INCLUDE_DIRS "." REQUIRES lvgl)
