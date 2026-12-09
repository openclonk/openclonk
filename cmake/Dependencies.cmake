# OpenClonk, http://www.openclonk.org
#
# Copyright (c) 2009-2018, The OpenClonk Team and contributors
#
# Distributed under the terms of the ISC license; see accompanying file
# "COPYING" for details.
#
# "Clonk" is a registered trademark of Matthes Bender, used with permission.
# See accompanying file "TRADEMARK" for details.
#
# To redistribute this file separately, substitute the full license texts
# for the above references.

############################################################################
# Locate libraries and native build tools
############################################################################
if(NOT OC_PLATFORM_WEB)
	set(JPEG_NAMES ${JPEG_NAMES} libjpeg jpeg-static)
	if(NOT HEADLESS_ONLY AND NOT C4GROUP_TOOL_ONLY)
		find_package(Freetype REQUIRED)
		find_package(HarfBuzz REQUIRED)
	endif()

	# Needed for c4group (and StdBuf.h included via C4Include.h)
	find_package(ZLIB REQUIRED)
	target_link_libraries(openclonk-common INTERFACE ZLIB::ZLIB)

	if(NOT C4GROUP_TOOL_ONLY)
		find_package(JPEG REQUIRED)
		find_package(PNG REQUIRED)
		if(CMAKE_SYSTEM MATCHES "Windows")
			message(STATUS "Using Win32 threading.")
		else()
			find_package(Threads REQUIRED)
			set(HAVE_PTHREAD ${CMAKE_USE_PTHREADS_INIT} CACHE INTERNAL "libpthread available")
		endif()
	endif()
endif()

# FINDLIB works the same as find_library, but also marks the resulting var as
# advanced so it doesn't show in GUIs by default
macro(FINDLIB lib)
	find_library(${ARGV})
	mark_as_advanced(${lib})
endmacro(FINDLIB)

if(HAVE_EXECINFO_H)
	check_cxx_symbol_exists(backtrace execinfo.h HAVE_EXECINFO_WO_LINK)
	mark_as_advanced(HAVE_EXECINFO_WO_LINK)
	if(NOT HAVE_EXECINFO_WO_LINK)
		FINDLIB(EXECINFO_LIBRARY execinfo)
	endif()
endif()

if(NOT HAVE_GETOPT_H)
	add_subdirectory(thirdparty/getopt)
	set_property(TARGET getopt PROPERTY FOLDER "Third-party libraries")
	set(GETOPT_LIBRARIES getopt)
endif()

if(NOT C4GROUP_TOOL_ONLY)
	# TinyXML-2: use the system's, or the bundled copy
	if(NOT OC_PLATFORM_WEB)
		find_package(tinyxml2 CONFIG QUIET)
	endif()
	if(NOT tinyxml2_FOUND)
		add_subdirectory(thirdparty/tinyxml2)
		set_property(TARGET tinyxml2 PROPERTY FOLDER "Third-party libraries")
	endif()
endif()

if(NOT OC_PLATFORM_WEB AND NOT HEADLESS_ONLY AND NOT C4GROUP_TOOL_ONLY)
	find_package(OpenGL)
	find_package(Epoxy REQUIRED)
endif()

if(NOT C4GROUP_TOOL_ONLY)
	if(UNIX AND NOT APPLE AND NOT OC_PLATFORM_WEB)
		set(Backward_DIR thirdparty/backward-cpp)
		find_package(Backward)
		if(Backward_FOUND)
			set(HAVE_BACKWARD 1)
			if(NOT TARGET Backward::Backward)
				add_library(openclonk_backward INTERFACE)
				target_include_directories(openclonk_backward SYSTEM INTERFACE ${BACKWARD_INCLUDE_DIRS})
				target_compile_definitions(openclonk_backward INTERFACE ${BACKWARD_DEFINITIONS})
				if(BACKWARD_LIBRARIES)
					target_link_libraries(openclonk_backward INTERFACE ${BACKWARD_LIBRARIES})
				endif()
				add_library(Backward::Backward ALIAS openclonk_backward)
			endif()
		endif()

		if(NOT DEFINED PROC_SELF_EXE)
			macro(FIND_PROC_SELF_EXE path)
				if(EXISTS ${path})
					set(PROC_SELF_EXE ${path} CACHE FILEPATH "Path to /proc/self/exe (Linux) or equivalent")
				endif()
			endmacro()
			FIND_PROC_SELF_EXE(/proc/self/exe)     # Linux
			FIND_PROC_SELF_EXE(/proc/curproc/file) # FreeBSD
			FIND_PROC_SELF_EXE(/proc/curproc/exe)  # NetBSD
		endif()
	endif()
endif()

if(WIN32)
	find_package(DbgHelp)
	set(HAVE_DBGHELP ${DBGHELP_FOUND})
endif()

if(NOT C4GROUP_TOOL_ONLY AND NOT OC_PLATFORM_WEB)
	find_package(Upnp)

	find_package(Readline)
	set(HAVE_LIBREADLINE ${READLINE_FOUND} CACHE INTERNAL "libreadline available")

	find_package(CURL REQUIRED)

	# Select an audio library
	find_package(Audio)

	# SDL 3 (its own CMake package config)
	if(NOT HEADLESS_ONLY)
		find_package(SDL3 3.2 REQUIRED CONFIG COMPONENTS SDL3)
	else()
		find_package(SDL3 3.2 CONFIG COMPONENTS SDL3)
	endif()
	set(HAVE_SDL ${SDL3_FOUND})

	# Qt6 for editor and mape
	find_package(Qt6 6.2 CONFIG COMPONENTS Core Gui Widgets OpenGL OpenGLWidgets)
	if(TARGET Qt6::Widgets AND TARGET Qt6::OpenGLWidgets)
		set(WITH_QT_EDITOR ON "Qt editor dialogues available")
		set(CMAKE_AUTOMOC ON)
		set(CMAKE_AUTOUIC ON)
		# As moc files are generated in the binary dir, tell CMake
		# to always look for includes there:
		set(CMAKE_INCLUDE_CURRENT_DIR ON)
	else()
		message("Qt6 Widgets not found. Building openclonk without editor.")
		unset(WITH_QT_EDITOR)
	endif()
endif()

############################################################################
# Web ports and native tools
############################################################################
if(OC_PLATFORM_WEB)
	set(HAVE_SDL ON)
	set(Audio_TK "OpenAL" CACHE STRING "Browser audio backend (OpenAL or none)")
	if(Audio_TK STREQUAL "OpenAL")
		set(Audio_TK_UPPER OPENAL)
	elseif(Audio_TK STREQUAL "none")
		set(Audio_TK_UPPER NONE)
	else()
		message(FATAL_ERROR "The Web client supports Audio_TK=OpenAL or none.")
	endif()
	include(OpenClonkWeb)
endif()

if(CMAKE_CROSSCOMPILING)
	set(IMPORT_NATIVE_TOOLS "IMPORT_NATIVE_TOOLS-NOTFOUND" CACHE FILEPATH "Export file from a native build")
	if(NOT EXISTS "${IMPORT_NATIVE_TOOLS}")
		message(FATAL_ERROR "Set IMPORT_NATIVE_TOOLS to NativeToolsExport.cmake from a native tools build.")
	endif()
	include(${IMPORT_NATIVE_TOOLS})
	set(native_c4group native-c4group)
	set(native_oc-licenses-into-code native-oc-licenses-into-code)
else()
	set(native_c4group c4group)
	set(native_oc-licenses-into-code oc-licenses-into-code)
endif()
