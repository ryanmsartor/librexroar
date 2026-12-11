# SPDX-License-Identifier: GPL-3.0-only
# Builds XRoar's configured objects and links the libretro adapter modules.
foreach(required_var IN ITEMS MAKE_EXECUTABLE XROAR_SOURCE_DIR XROAR_BUILD_DIR
		LIBRETRO_SOURCES LIBRETRO_INCLUDE_DIR OUTPUT_FILE C_COMPILER C_COMPILER_FLAGS)
	if(NOT DEFINED ${required_var})
		message(FATAL_ERROR "${required_var} was not provided to BuildCore.cmake")
	endif()
endforeach()

separate_arguments(C_COMPILER_FLAGS_LIST NATIVE_COMMAND "${C_COMPILER_FLAGS}")

execute_process(
	COMMAND "${MAKE_EXECUTABLE}" -C "${XROAR_BUILD_DIR}/portalib" -j2
	RESULT_VARIABLE BUILD_RESULT)
if(NOT BUILD_RESULT EQUAL 0)
	message(FATAL_ERROR "Building XRoar's portable support library failed")
endif()
# XRoar ships the generated BSDOS ROM and C source, but its VPATH make rule
# otherwise tries to rebuild the ROM with the optional asm6809 tool.  Seed the
# build tree with those checked-in generated files so the core build needs no
# assembler.
file(COPY
	"${XROAR_SOURCE_DIR}/src/bsdos/bsdos.rom"
	"${XROAR_SOURCE_DIR}/src/bsdos/bsdos.c"
	DESTINATION "${XROAR_BUILD_DIR}/src/bsdos")
file(TOUCH
	"${XROAR_BUILD_DIR}/src/bsdos/bsdos.rom"
	"${XROAR_BUILD_DIR}/src/bsdos/bsdos.c")

execute_process(
	COMMAND "${MAKE_EXECUTABLE}" -C "${XROAR_BUILD_DIR}/src" xroar -j2
	RESULT_VARIABLE BUILD_RESULT)
if(NOT BUILD_RESULT EQUAL 0)
	message(FATAL_ERROR "Building XRoar's configured sources failed")
endif()

# Ask Automake for the exact object list selected by configure, then omit the
# desktop entry point so the resulting shared object only exports libretro.
set(OBJECTS_MAKEFILE "${XROAR_BUILD_DIR}/libretro-objects.mk")
file(WRITE "${OBJECTS_MAKEFILE}"
"print-xroar-objects:\n\t@echo $(xroar_OBJECTS)\n")
execute_process(
	COMMAND "${MAKE_EXECUTABLE}" -s -C "${XROAR_BUILD_DIR}/src"
		-f Makefile -f "${OBJECTS_MAKEFILE}" print-xroar-objects
	OUTPUT_VARIABLE OBJECTS_OUTPUT
	RESULT_VARIABLE OBJECTS_RESULT
	OUTPUT_STRIP_TRAILING_WHITESPACE)
if(NOT OBJECTS_RESULT EQUAL 0)
	message(FATAL_ERROR "Could not read XRoar's configured object list")
endif()

separate_arguments(XROAR_OBJECT_NAMES UNIX_COMMAND "${OBJECTS_OUTPUT}")
set(XROAR_OBJECTS)
foreach(object_name IN LISTS XROAR_OBJECT_NAMES)
	if(NOT object_name MATCHES "(^|/)main_unix\\.(o|obj)$")
		list(APPEND XROAR_OBJECTS "${XROAR_BUILD_DIR}/src/${object_name}")
	endif()
endforeach()

set(ADAPTER_OBJECTS)
foreach(source IN LISTS LIBRETRO_SOURCES)
	get_filename_component(source_name "${source}" NAME_WE)
	set(adapter_object "${XROAR_BUILD_DIR}/libretro-${source_name}.o")
	execute_process(
		COMMAND "${C_COMPILER}" -fPIC -std=gnu11 -DHAVE_CONFIG_H
			${C_COMPILER_FLAGS_LIST}
			-I "${LIBRETRO_INCLUDE_DIR}"
			-I "${XROAR_SOURCE_DIR}" -I "${XROAR_SOURCE_DIR}/src"
			-I "${XROAR_SOURCE_DIR}/portalib"
			-I "${XROAR_BUILD_DIR}"
			-c "${source}" -o "${adapter_object}"
		RESULT_VARIABLE ADAPTER_RESULT)
	if(NOT ADAPTER_RESULT EQUAL 0)
		message(FATAL_ERROR "Compiling ${source} failed")
	endif()
	list(APPEND ADAPTER_OBJECTS "${adapter_object}")
endforeach()

execute_process(
	COMMAND "${C_COMPILER}" ${C_COMPILER_FLAGS_LIST}
		-shared -o "${OUTPUT_FILE}"
		${ADAPTER_OBJECTS} ${XROAR_OBJECTS}
		"${XROAR_BUILD_DIR}/portalib/libporta.a" -lm
	RESULT_VARIABLE LINK_RESULT)
if(NOT LINK_RESULT EQUAL 0)
	message(FATAL_ERROR "Linking the libretro core failed")
endif()
