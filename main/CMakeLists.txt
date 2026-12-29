if(NOT CMAKE_BUILD_EARLY_EXPANSION)
	set(FC_ROMS_DIR "${CMAKE_CURRENT_LIST_DIR}/../roms")
	set(FC_GENERATED_DIR "${CMAKE_CURRENT_BINARY_DIR}/fc_embedded")
	file(GLOB FC_ROMS CONFIGURE_DEPENDS "${FC_ROMS_DIR}/*.[nN][eE][sS]")
	set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
		${FC_ROMS} "${CMAKE_CURRENT_LIST_DIR}/../tools/embed_nes.py")
	execute_process(
		COMMAND "${PYTHON}" "${CMAKE_CURRENT_LIST_DIR}/../tools/embed_nes.py" "${FC_ROMS_DIR}" "${FC_GENERATED_DIR}"
		RESULT_VARIABLE FC_EMBED_RESULT OUTPUT_VARIABLE FC_EMBED_LOG ERROR_VARIABLE FC_EMBED_ERROR
	)
	if(NOT FC_EMBED_RESULT EQUAL 0)
		message(FATAL_ERROR "${FC_EMBED_LOG}${FC_EMBED_ERROR}")
	endif()
	message(STATUS "${FC_EMBED_LOG}")
	set_source_files_properties("${FC_GENERATED_DIR}/nes_roms.S" PROPERTIES OBJECT_DEPENDS "${FC_ROMS}")

endif()

set(FC_ENGINE apps/nes/anemoia_engine.cpp)
set(FC_CORE
	apps/nes/anemoia/src/core/cpu6502.cpp
	apps/nes/anemoia/src/core/ppu2C02.cpp
	apps/nes/anemoia/src/core/apu2A03.cpp
	apps/nes/anemoia/src/core/bus.cpp
	apps/nes/anemoia/src/core/cartridge.cpp
	apps/nes/anemoia/src/core/mappers/mapper000.cpp)

idf_component_register(
	SRCS main.cpp
		system/launcher.cpp system/power.cpp system/display.cpp system/screen_calibration.cpp
		apps/codex/codex_app.cpp apps/codex/ui.cpp apps/codex/network.cpp apps/codex/account.cpp
		apps/audio/audio.cpp apps/audio/meter_ui.cpp apps/audio/spectrum_ui.cpp
		apps/wifi/scanner.cpp apps/wifi/wifi_app.cpp
		apps/sand/sand_app.cpp apps/sand/motion.cpp
		apps/hourglass/hourglass_app.cpp apps/snake/snake_app.cpp
		${FC_ENGINE} ${FC_CORE} apps/nes/runtime.cpp apps/nes/nes_app.cpp
		"${FC_GENERATED_DIR}/nes_catalog.cpp" "${FC_GENERATED_DIR}/nes_roms.S"
	INCLUDE_DIRS apps/nes/anemoia . system apps/codex apps/audio apps/wifi apps/sand apps/hourglass apps/nes apps/snake
	PRIV_REQUIRES esp_wifi esp_event esp_netif esp_http_client esp_http_server nvs_flash mbedtls esp_timer esp_driver_gpio esp_driver_i2c esp_hw_support waveshare__esp32_s3_touch_amoled_2_16 espressif__esp_codec_dev lvgl__lvgl espressif__esp_lvgl_adapter espressif__esp_lcd_touch esp_lcd
)
target_compile_features(${COMPONENT_LIB} PRIVATE cxx_std_20)
set_source_files_properties(${FC_CORE} PROPERTIES
	COMPILE_OPTIONS "-O3;-flto;-ffast-math;-funroll-loops;-fjump-tables;-ftree-switch-conversion;-Wno-unused-variable")
target_link_options(${COMPONENT_LIB} INTERFACE -flto)

option(AURORA_DISPLAY_SELF_TEST "Cycle audio screens on hardware for display regression checks" OFF)
if(AURORA_DISPLAY_SELF_TEST)
	target_compile_definitions(${COMPONENT_LIB} PRIVATE AURORA_DISPLAY_SELF_TEST=1)
endif()

option(AURORA_FC_SELF_TEST "Auto-launch FC and press Start for hardware validation" OFF)
if(AURORA_FC_SELF_TEST)
	target_compile_definitions(${COMPONENT_LIB} PRIVATE AURORA_FC_SELF_TEST=1)
endif()
