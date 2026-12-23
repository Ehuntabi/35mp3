file(GLOB SOURCES "*.c" "ui/*.c" "fonts/*.c" "icons/*.c")

idf_component_register(
    SRCS ${SOURCES}
    INCLUDE_DIRS "." "ui" "fonts"
    PRIV_REQUIRES
        lvgl
        esp_lcd
        driver
        fatfs
        sdmmc
        nvs_flash
        bt
)

target_compile_definitions(${COMPONENT_LIB} PRIVATE
    LV_LVGL_H_INCLUDE_SIMPLE
)
