# SPDX-License-Identifier: GPL-3.0-only
# Configures XRoar and assembles the libretro core build.
cmake_minimum_required(VERSION 3.20)
project(xroar_libretro_core LANGUAGES C)

find_program(AUTORECONF_EXECUTABLE autoreconf REQUIRED)
find_program(MAKE_EXECUTABLE NAMES gmake make REQUIRED)
find_program(GIT_EXECUTABLE git REQUIRED)
set(LIBRETRO_INCLUDE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/libretro" CACHE PATH
	"Directory containing libretro.h (defaults to the vendored header)")
if(NOT EXISTS "${LIBRETRO_INCLUDE_DIR}/libretro.h")
	message(FATAL_ERROR "libretro.h not found in ${LIBRETRO_INCLUDE_DIR}")
endif()

set(XROAR_UPSTREAM_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/xroar")
set(XROAR_SOURCE_DIR "${CMAKE_CURRENT_BINARY_DIR}/xroar-src")
option(LIBREXROAR_PERFORMANCE_PATCHES "Apply XRoar performance patches" ON)
set(XROAR_PATCHES)
if(LIBREXROAR_PERFORMANCE_PATCHES)
	list(APPEND XROAR_PATCHES
		"${CMAKE_CURRENT_SOURCE_DIR}/patches/xroar/scanline-pixel-counter.patch"
		"${CMAKE_CURRENT_SOURCE_DIR}/patches/xroar/gime-resolution-loop-hoist.patch"
		"${CMAKE_CURRENT_SOURCE_DIR}/patches/xroar/gime-border-fill-batch.patch"
		"${CMAKE_CURRENT_SOURCE_DIR}/patches/xroar/gime-render-mode-hoist.patch"
		"${CMAKE_CURRENT_SOURCE_DIR}/patches/xroar/gime-common-address-fastpath.patch"
		"${CMAKE_CURRENT_SOURCE_DIR}/patches/xroar/mc6847-border-batch.patch"
		"${CMAKE_CURRENT_SOURCE_DIR}/patches/xroar/sam-upper32k-decode.patch"
		"${CMAKE_CURRENT_SOURCE_DIR}/patches/xroar/vo-render-overlap-bw-cache.patch")
endif()
list(APPEND XROAR_PATCHES
	"${CMAKE_CURRENT_SOURCE_DIR}/patches/xroar/native-framerate-callback.patch"
	"${CMAKE_CURRENT_SOURCE_DIR}/patches/xroar/messenger-reset.patch"
	"${CMAKE_CURRENT_SOURCE_DIR}/patches/xroar/default-machine-reset.patch")
set(XROAR_BUILD_DIR "${CMAKE_CURRENT_BINARY_DIR}/xroar-build")
set(XROAR_CONFIGURE_HOST "" CACHE STRING
	"Autoconf host triplet when cross-compiling XRoar")
string(TOUPPER "${CMAKE_BUILD_TYPE}" LIBRETRO_BUILD_TYPE_UPPER)
set(LIBRETRO_CONFIG_C_FLAGS_VAR "CMAKE_C_FLAGS_${LIBRETRO_BUILD_TYPE_UPPER}")
set(LIBRETRO_C_FLAGS "${CMAKE_C_FLAGS} ${${LIBRETRO_CONFIG_C_FLAGS_VAR}}")
file(MAKE_DIRECTORY "${XROAR_BUILD_DIR}")

# Stage XRoar so local patches never modify the submodule.
file(REMOVE_RECURSE "${XROAR_SOURCE_DIR}")
file(COPY "${XROAR_UPSTREAM_SOURCE_DIR}/" DESTINATION "${XROAR_SOURCE_DIR}")
file(REMOVE_RECURSE "${XROAR_SOURCE_DIR}/.git")
execute_process(
	COMMAND "${GIT_EXECUTABLE}" init -q
	WORKING_DIRECTORY "${XROAR_SOURCE_DIR}"
	RESULT_VARIABLE XROAR_GIT_INIT_RESULT)
if(NOT XROAR_GIT_INIT_RESULT EQUAL 0)
	message(FATAL_ERROR "Could not initialize the staged XRoar source repository")
endif()
foreach(XROAR_PATCH IN LISTS XROAR_PATCHES)
	set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${XROAR_PATCH}")
	execute_process(
		COMMAND "${GIT_EXECUTABLE}" apply --no-index "${XROAR_PATCH}"
		WORKING_DIRECTORY "${XROAR_SOURCE_DIR}"
		RESULT_VARIABLE XROAR_PATCH_RESULT)
	if(NOT XROAR_PATCH_RESULT EQUAL 0)
		message(FATAL_ERROR "Could not apply XRoar patch: ${XROAR_PATCH}")
	endif()
endforeach()

# XRoar currently ships an Autotools build. Generate and configure it in the
# CMake build tree, then reuse its selected source list and generated objects.
execute_process(
	COMMAND "${AUTORECONF_EXECUTABLE}" -fi
	WORKING_DIRECTORY "${XROAR_SOURCE_DIR}"
	RESULT_VARIABLE AUTORECONF_RESULT)
if(NOT AUTORECONF_RESULT EQUAL 0)
	message(FATAL_ERROR "autoreconf failed while preparing the XRoar submodule")
endif()

set(XROAR_CONFIGURE_ARGS)
if(XROAR_CONFIGURE_HOST)
	list(APPEND XROAR_CONFIGURE_ARGS "--host=${XROAR_CONFIGURE_HOST}")
endif()

execute_process(
	COMMAND "${CMAKE_COMMAND}" -E env
		"CC=${CMAKE_C_COMPILER}"
		"CFLAGS=${LIBRETRO_C_FLAGS} -fPIC"
		"no_x=yes"
		"${XROAR_SOURCE_DIR}/configure"
		${XROAR_CONFIGURE_ARGS}
		--enable-dragon --enable-coco3 --enable-mc10
		--without-gtk3 --without-gtk2 --without-gtkgl
		--without-sdl3 --without-sdl2 --without-opengl --without-cocoa
		--without-alsa --without-oss --without-pulse --without-coreaudio --without-jack
		--without-evdev --without-joydev --without-pthreads --without-zlib --without-libpng
		--disable-gdb-target
	WORKING_DIRECTORY "${XROAR_BUILD_DIR}"
	RESULT_VARIABLE XROAR_CONFIGURE_RESULT)
if(NOT XROAR_CONFIGURE_RESULT EQUAL 0)
	message(FATAL_ERROR "XRoar configure failed")
endif()

file(GLOB_RECURSE XROAR_INPUTS CONFIGURE_DEPENDS
	"${XROAR_UPSTREAM_SOURCE_DIR}/src/*.c"
	"${XROAR_UPSTREAM_SOURCE_DIR}/src/*.h"
	"${XROAR_UPSTREAM_SOURCE_DIR}/portalib/*.c"
	"${XROAR_UPSTREAM_SOURCE_DIR}/portalib/*.h")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${XROAR_INPUTS})

set(LIBRETRO_CORE "${CMAKE_CURRENT_BINARY_DIR}/librexroar_libretro${CMAKE_SHARED_MODULE_SUFFIX}")
set(LIBRETRO_SOURCES
	"${CMAKE_CURRENT_SOURCE_DIR}/libretro/libretro.c"
	"${CMAKE_CURRENT_SOURCE_DIR}/libretro/options.c"
	"${CMAKE_CURRENT_SOURCE_DIR}/libretro/input.c"
	"${CMAKE_CURRENT_SOURCE_DIR}/libretro/video.c"
	"${CMAKE_CURRENT_SOURCE_DIR}/libretro/audio.c"
	"${CMAKE_CURRENT_SOURCE_DIR}/libretro/disk.c"
	"${CMAKE_CURRENT_SOURCE_DIR}/libretro/disk_patch.c"
	"${CMAKE_CURRENT_SOURCE_DIR}/libretro/state.c")
set(LIBRETRO_INTERNAL_HEADERS
	"${CMAKE_CURRENT_SOURCE_DIR}/libretro/audio_queue.h"
	"${CMAKE_CURRENT_SOURCE_DIR}/libretro/osk_blend.h"
	"${CMAKE_CURRENT_SOURCE_DIR}/libretro/disk_patch.h"
	"${CMAKE_CURRENT_SOURCE_DIR}/libretro/libretro_internal.h"
	"${CMAKE_CURRENT_SOURCE_DIR}/libretro/video_copy.h"
	"${LIBRETRO_INCLUDE_DIR}/libretro.h")
add_custom_command(
	OUTPUT "${LIBRETRO_CORE}"
	COMMAND "${CMAKE_COMMAND}"
		"-DMAKE_EXECUTABLE=${MAKE_EXECUTABLE}"
		"-DXROAR_SOURCE_DIR=${XROAR_SOURCE_DIR}"
		"-DXROAR_BUILD_DIR=${XROAR_BUILD_DIR}"
		"-DLIBRETRO_SOURCES=${LIBRETRO_SOURCES}"
		"-DLIBRETRO_INCLUDE_DIR=${LIBRETRO_INCLUDE_DIR}"
		"-DOUTPUT_FILE=${LIBRETRO_CORE}"
		"-DC_COMPILER=${CMAKE_C_COMPILER}"
		"-DC_COMPILER_FLAGS=${LIBRETRO_C_FLAGS}"
		-P "${CMAKE_CURRENT_SOURCE_DIR}/libretro/BuildCore.cmake"
	DEPENDS ${LIBRETRO_SOURCES} ${LIBRETRO_INTERNAL_HEADERS} ${XROAR_INPUTS}
		${XROAR_PATCHES}
		"${CMAKE_CURRENT_SOURCE_DIR}/libretro/BuildCore.cmake"
	VERBATIM)
add_custom_target(xroar_libretro ALL DEPENDS "${LIBRETRO_CORE}")

enable_testing()
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
	add_executable(mc6847_border_test tests/mc6847_border_test.c)
	target_include_directories(mc6847_border_test PRIVATE
		"${XROAR_SOURCE_DIR}" "${XROAR_SOURCE_DIR}/src"
		"${XROAR_SOURCE_DIR}/portalib" "${XROAR_BUILD_DIR}")
	target_compile_definitions(mc6847_border_test PRIVATE HAVE_CONFIG_H)
	target_compile_options(mc6847_border_test PRIVATE -ffunction-sections -fdata-sections)
	target_link_options(mc6847_border_test PRIVATE -Wl,--gc-sections)
	add_test(NAME mc6847_border_test COMMAND mc6847_border_test)
endif()
add_executable(video_copy_test tests/video_copy_test.c)
target_include_directories(video_copy_test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/libretro")
target_compile_features(video_copy_test PRIVATE c_std_11)
target_compile_options(video_copy_test PRIVATE -Wall -Wextra -Werror)
add_test(NAME video_copy_test COMMAND video_copy_test)
foreach(blend_target IN ITEMS osk_blend_test osk_blend_scalar_test)
	add_executable(${blend_target} tests/osk_blend_test.c)
	target_include_directories(${blend_target} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/libretro")
	target_compile_features(${blend_target} PRIVATE c_std_11)
	target_compile_options(${blend_target} PRIVATE -Wall -Wextra -Werror)
	add_test(NAME ${blend_target} COMMAND ${blend_target})
endforeach()
target_compile_definitions(osk_blend_scalar_test PRIVATE LIBRETRO_OSK_BLEND_SCALAR)
add_executable(libretro_core_smoke_test tests/core_smoke_test.c)
target_include_directories(libretro_core_smoke_test PRIVATE
	"${CMAKE_CURRENT_SOURCE_DIR}/libretro"
	"${XROAR_SOURCE_DIR}" "${XROAR_SOURCE_DIR}/src"
	"${XROAR_SOURCE_DIR}/portalib" "${XROAR_BUILD_DIR}")
target_compile_features(libretro_core_smoke_test PRIVATE c_std_11)
target_compile_definitions(libretro_core_smoke_test PRIVATE HAVE_CONFIG_H)
target_compile_options(libretro_core_smoke_test PRIVATE -Wall -Wextra -Werror)
target_link_libraries(libretro_core_smoke_test PRIVATE ${CMAKE_DL_LIBS})
add_dependencies(libretro_core_smoke_test xroar_libretro)
add_test(
	NAME core_smoke_test
	COMMAND libretro_core_smoke_test "${LIBRETRO_CORE}")

add_executable(disk_patch_test tests/disk_patch_test.c libretro/disk_patch.c)
target_include_directories(disk_patch_test PRIVATE
	"${CMAKE_CURRENT_SOURCE_DIR}/libretro")
target_compile_features(disk_patch_test PRIVATE c_std_11)
target_compile_options(disk_patch_test PRIVATE -Wall -Wextra -Werror)
add_test(
	NAME disk_patch_test
	COMMAND disk_patch_test)
