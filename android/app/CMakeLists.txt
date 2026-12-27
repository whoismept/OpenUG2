# The game as libmain.so, with SDL2 and libpng from android/build-deps.sh.
cmake_minimum_required(VERSION 3.22)
project(OpenUG2 C)

set(ROOT ${CMAKE_CURRENT_SOURCE_DIR}/../..)
set(DEPS ${ROOT}/android/build/deps)
if(NOT EXISTS ${DEPS}/SDL2/CMakeLists.txt OR NOT EXISTS ${DEPS}/libpng/CMakeLists.txt)
  message(FATAL_ERROR "Run android/build-deps.sh first")
endif()
if(NOT EXISTS ${ROOT}/src/generated_shaders.h)
  message(FATAL_ERROR "Run: make src/generated_shaders.h src/generated_world_debug_shaders.h")
endif()

set(SDL_SHARED ON CACHE BOOL "" FORCE)
set(SDL_STATIC OFF CACHE BOOL "" FORCE)
set(SDL_TEST OFF CACHE BOOL "" FORCE)
add_subdirectory(${DEPS}/SDL2 SDL2)
set(PNG_SHARED OFF CACHE BOOL "" FORCE)
set(PNG_STATIC ON CACHE BOOL "" FORCE)
set(PNG_TESTS OFF CACHE BOOL "" FORCE)
set(PNG_TOOLS OFF CACHE BOOL "" FORCE)
add_subdirectory(${DEPS}/libpng libpng)

# The same files as SRC in the Makefile; android/tools/check_android.sh compares them.
file(GLOB GAME_SRC CONFIGURE_DEPENDS ${ROOT}/src/*.c ${ROOT}/src/frontend/*.c ${ROOT}/src/ugui/*.c)
list(FILTER GAME_SRC EXCLUDE REGEX "/(rhi_vk|vk_ui_stubs)\\.c$")

add_library(main SHARED ${GAME_SRC} ${ROOT}/android/platform_android.c)
set_target_properties(main PROPERTIES C_STANDARD 99 C_EXTENSIONS OFF)
target_compile_definitions(main PRIVATE N2_GLES=1 N2_ANDROID=1 _DEFAULT_SOURCE=1)
target_compile_options(main PRIVATE -O2 -Wno-unused-function)
# ios/include holds the SHA-256 shim (there is no OpenSSL in the NDK).
target_include_directories(main PRIVATE ${ROOT}/ios/include ${DEPS}/libpng ${CMAKE_CURRENT_BINARY_DIR}/libpng)
target_link_libraries(main PRIVATE SDL2::SDL2 png_static GLESv2 z m log)
