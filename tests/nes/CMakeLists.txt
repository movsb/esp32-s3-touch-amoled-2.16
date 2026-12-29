cmake_minimum_required(VERSION 3.16)
project(fc_tests CXX)
set(CMAKE_CXX_STANDARD 20)
get_filename_component(ROOT "../.." ABSOLUTE)
enable_testing()
find_package(Python3 COMPONENTS Interpreter REQUIRED)
add_test(NAME fc_embed COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_LIST_DIR}/embed.py")

add_executable(fc_input_test input.cpp)
target_include_directories(fc_input_test PRIVATE "${ROOT}/main/apps/nes"
	"${ROOT}/components/waveshare__esp_lcd_touch_cst9217/include")
add_test(NAME fc_input COMMAND fc_input_test)

set(ANEMOIA "${ROOT}/main/apps/nes/anemoia")
add_library(anemoia STATIC
	"${ANEMOIA}/src/core/cpu6502.cpp" "${ANEMOIA}/src/core/ppu2C02.cpp"
	"${ANEMOIA}/src/core/apu2A03.cpp" "${ANEMOIA}/src/core/bus.cpp"
	"${ANEMOIA}/src/core/cartridge.cpp" "${ANEMOIA}/src/core/mappers/mapper000.cpp")
target_include_directories(anemoia PUBLIC "${ANEMOIA}" "${ROOT}/main/apps/nes")
target_compile_options(anemoia PRIVATE -O3)
add_executable(anemoia_test anemoia.cpp "${ROOT}/main/apps/nes/anemoia_engine.cpp")
target_link_libraries(anemoia_test PRIVATE anemoia)
add_test(NAME anemoia_core COMMAND anemoia_test)
