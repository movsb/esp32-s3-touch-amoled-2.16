cmake_minimum_required(VERSION 3.16)
project(desktop_preview C CXX)
set(CMAKE_CXX_STANDARD 20)
get_filename_component(ROOT "../.." ABSOLUTE)
add_subdirectory("${ROOT}/tests/audio/ui_preview" audio-preview)
add_executable(desktop desktop.cpp "${ROOT}/main/system/launcher.cpp" "${ROOT}/main/system/screen_calibration.cpp" "${ROOT}/main/apps/codex/ui.cpp"
	"${ROOT}/main/apps/audio/meter_ui.cpp" "${ROOT}/main/apps/audio/spectrum_ui.cpp" "${ROOT}/main/apps/wifi/wifi_app.cpp" "${ROOT}/main/apps/sand/sand_app.cpp" "${ROOT}/main/apps/hourglass/hourglass_app.cpp"
	"${ROOT}/main/apps/nes/nes_app.cpp" "${ROOT}/main/apps/snake/snake_app.cpp" nes_stub.cpp)
target_include_directories(desktop PRIVATE . "${ROOT}/tests/audio/ui_preview"
	"${ROOT}/main/system" "${ROOT}/main/apps/codex" "${ROOT}/main/apps/audio" "${ROOT}/main/apps/wifi" "${ROOT}/main/apps/sand" "${ROOT}/main/apps/hourglass" "${ROOT}/main/apps/nes" "${ROOT}/main/apps/snake" "${ROOT}/managed_components/espressif__cjson/cJSON")
target_link_libraries(desktop PRIVATE lvgl)
