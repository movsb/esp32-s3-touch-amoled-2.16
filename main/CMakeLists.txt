idf_component_register(
	SRCS main.cpp
		system/launcher.cpp system/power.cpp system/display.cpp system/screen_calibration.cpp
		apps/codex/codex_app.cpp apps/codex/ui.cpp apps/codex/network.cpp apps/codex/account.cpp
		apps/audio/audio.cpp apps/audio/meter_ui.cpp apps/audio/spectrum_ui.cpp
		apps/wifi/scanner.cpp apps/wifi/wifi_app.cpp
		apps/sand/sand_app.cpp apps/sand/motion.cpp
		apps/hourglass/hourglass_app.cpp apps/snake/snake_app.cpp
	INCLUDE_DIRS . system apps/codex apps/audio apps/wifi apps/sand apps/hourglass apps/snake
	PRIV_REQUIRES esp_wifi esp_event esp_netif esp_http_client esp_http_server nvs_flash mbedtls esp_timer esp_driver_gpio esp_driver_i2c esp_hw_support waveshare__esp32_s3_touch_amoled_2_16 espressif__esp_codec_dev lvgl__lvgl espressif__esp_lvgl_adapter espressif__esp_lcd_touch esp_lcd
)
target_compile_features(${COMPONENT_LIB} PRIVATE cxx_std_20)

option(AURORA_DISPLAY_SELF_TEST "Cycle audio screens on hardware for display regression checks" OFF)
if(AURORA_DISPLAY_SELF_TEST)
	target_compile_definitions(${COMPONENT_LIB} PRIVATE AURORA_DISPLAY_SELF_TEST=1)
endif()
