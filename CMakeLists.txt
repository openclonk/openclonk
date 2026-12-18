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

# 3.16 is the minimum; policies introduced up to 3.31 use their new behavior.
cmake_minimum_required(VERSION 3.16...3.31)

# Don't allow people to build "Release" builds because there's no reason to do that.
# Use one of RelWithDebInfo or MinSizeRel instead.
set(CMAKE_CONFIGURATION_TYPES Debug RelWithDebInfo MinSizeRel CACHE STRING "List of supported configuration types." FORCE)

# Set a default build type as the empty build type is without either debug
# symbols or optimizations and thus completely useless.
if(NOT CMAKE_BUILD_TYPE)
	set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()

project(openclonk CXX C)

option(USE_CCACHE "Use ccache or sccache if available to speed up rebuilds (Ninja/Makefiles, non-MSVC, non-Emscripten)" ON)
if(USE_CCACHE AND NOT CMAKE_C_COMPILER_LAUNCHER AND NOT CMAKE_CXX_COMPILER_LAUNCHER
		AND CMAKE_GENERATOR MATCHES "Ninja|Makefiles"
		AND NOT MSVC
		AND NOT CMAKE_SYSTEM_NAME STREQUAL "Emscripten")
	find_program(OC_CCACHE_PROGRAM NAMES ccache sccache)
	if(OC_CCACHE_PROGRAM)
		message(STATUS "Using compiler cache: ${OC_CCACHE_PROGRAM}")
		set(CMAKE_C_COMPILER_LAUNCHER "${OC_CCACHE_PROGRAM}")
		set(CMAKE_CXX_COMPILER_LAUNCHER "${OC_CCACHE_PROGRAM}")
	endif()
endif()
if((CMAKE_C_COMPILER_LAUNCHER OR CMAKE_CXX_COMPILER_LAUNCHER)
		AND (CMAKE_CXX_COMPILER_ID STREQUAL "GNU" OR CMAKE_CXX_COMPILER_ID MATCHES "Clang"))
	# Keep debug paths worktree-independent when sharing a compiler cache across checkouts.
	add_compile_options("-ffile-prefix-map=${CMAKE_SOURCE_DIR}=.")
endif()
if(CMAKE_SYSTEM_NAME STREQUAL "Emscripten")
	set(OC_PLATFORM_WEB ON)
	if(CMAKE_VERSION VERSION_LESS 3.16 OR HEADLESS_ONLY OR C4GROUP_TOOL_ONLY)
		message(FATAL_ERROR "The Web client needs CMake 3.16+ and a separate native tools build.")
	endif()
endif()

set(CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

include(Version)

if(DEFINED CMAKE_ADDITIONAL_DEPS_PATH)
	message(WARNING "CMAKE_ADDITIONAL_DEPS_PATH is deprecated and will be removed in a future version. Set CMAKE_PREFIX_PATH instead.")
	set(CMAKE_PREFIX_PATH ${CMAKE_ADDITIONAL_DEPS_PATH})
endif()

############################################################################
# User selectable options
############################################################################
include(CMakeDependentOption)
option(PROJECT_FOLDERS "Put source files into subfolders in project file" ON)
option(DEPLOY_QT_LIBRARIES "Deploy Qt libraries to executable path" OFF)
option(WITH_AUTOMATIC_UPDATE "Automatic updates are downloaded from the project website." OFF)
CMAKE_DEPENDENT_OPTION(WITH_APPDIR_INSTALLATION "Install into an AppDir (game data relative to the executable, e.g. for an AppImage)" OFF "UNIX AND NOT APPLE" OFF)
option(HEADLESS_ONLY "Only build headless parts. Somewhat reduces dependencies. (still needs libpng because that one's small and hard to remove.) Only tested with make/gcc/linux." OFF)
option(C4GROUP_TOOL_ONLY "Only build c4group binary." OFF)
unset(USE_SDL_MAINLOOP CACHE)
if(OC_PLATFORM_WEB)
	set(WITH_AUTOMATIC_UPDATE OFF)
	set(WITH_APPDIR_INSTALLATION OFF)
endif()

set_property(GLOBAL PROPERTY USE_FOLDERS ${PROJECT_FOLDERS})

############################################################################
# Compiler flags, dependencies, and source lists
############################################################################
include(CompilerFlags)
include(Dependencies)
include(SourceLists)

############################################################################
# Core static libraries
############################################################################
add_library(libmisc STATIC
	src/C4Include.cpp
	src/c4group/C4Group.cpp
	src/c4group/C4Group.h
	src/c4group/C4PackCache.cpp
	src/c4group/C4PackCache.h
	src/c4group/C4Update.cpp
	src/c4group/C4Update.h
	src/c4group/C4ZipArchive.cpp
	src/c4group/C4ZipArchive.h
	src/c4group/C4GzFile.cpp
	src/c4group/C4GzFile.h
	src/c4group/CStdFile.cpp
	src/c4group/CStdFile.h
	src/graphics/C4BltTransform.cpp
	src/graphics/C4BltTransform.h
	src/lib/C4InputValidation.cpp
	src/lib/C4InputValidation.h
	src/lib/C4Markup.cpp
	src/lib/C4Markup.h
	src/lib/C4Random.cpp
	src/lib/C4Random.h
	src/lib/SHA1.h
	src/lib/Standard.cpp
	src/lib/Standard.h
	src/lib/StdBuf.cpp
	src/lib/StdBuf.h
	src/lib/StdCompiler.cpp
	src/lib/StdString.cpp
	src/lib/StdString.h
	src/lib/StdCompiler.h
	src/network/C4NetIO.cpp
	src/network/C4NetIO.h
	src/network/C4Network2Address.cpp
	src/network/C4Network2Address.h
	src/network/C4PuncherPacket.cpp
	src/network/C4PuncherPacket.h
	src/platform/StdFile.cpp
	src/platform/StdFile.h
	src/platform/StdRegistry.cpp
	src/platform/StdRegistry.h
	src/platform/StdScheduler.cpp
	src/platform/StdSchedulerWin32.cpp
	src/platform/StdSchedulerPoll.cpp
	src/platform/StdScheduler.h
	src/platform/C4TimeMilliseconds.cpp
	src/platform/C4TimeMilliseconds.h
	${OC_LICENSES}

	# pcg is a header-only library listed solely so IDE generators show it.
	thirdparty/pcg/pcg_extras.hpp
	thirdparty/pcg/pcg_random.hpp
	thirdparty/pcg/pcg_uint128.hpp
)

target_link_libraries(libmisc PUBLIC openclonk-common)
if(WIN32)
	target_link_libraries(libmisc PUBLIC winmm)
endif()
if(TARGET Threads::Threads)
	target_link_libraries(libmisc PUBLIC Threads::Threads)
endif()
if(UNIX AND NOT APPLE AND NOT OC_PLATFORM_WEB)
	target_link_libraries(libmisc PUBLIC rt)
endif()

add_library(libc4script STATIC
	src/C4Include.cpp
	src/c4group/C4ComponentHost.cpp
	src/c4group/C4ComponentHost.h
	src/c4group/C4GroupSet.cpp
	src/c4group/C4GroupSet.h
	src/c4group/C4LangStringTable.cpp
	src/c4group/C4LangStringTable.h
	src/lib/C4Real.cpp
	src/lib/C4Real.h
	src/script/C4Aul.cpp
	src/script/C4Aul.h
	src/script/C4AulAST.h
	src/script/C4AulCompiler.cpp
	src/script/C4AulCompiler.h
	src/script/C4AulDefFunc.h
	src/script/C4AulExec.cpp
	src/script/C4AulExec.h
	src/script/C4AulFunc.cpp
	src/script/C4AulFunc.h
	src/script/C4AulLink.cpp
	src/script/C4AulParse.cpp
	src/script/C4AulParse.h
	src/script/C4AulScriptFunc.cpp
	src/script/C4AulScriptFunc.h
	src/script/C4AulWarnings.h
	src/script/C4Effect.cpp
	src/script/C4Effect.h
	src/script/C4PropList.cpp
	src/script/C4PropList.h
	src/script/C4ScriptDefinitions.h
	src/script/C4Script.cpp
	src/script/C4ScriptHost.cpp
	src/script/C4ScriptHost.h
	src/script/C4ScriptLibraries.cpp
	src/script/C4ScriptLibraries.h
	src/script/C4StringTable.cpp
	src/script/C4StringTable.h
	src/script/C4Value.cpp
	src/script/C4Value.h
	src/script/C4ValueArray.cpp
	src/script/C4ValueArray.h
	src/script/C4ValueMap.cpp
	src/script/C4ValueMap.h
)
add_subdirectory(thirdparty/blake2)
set_property(TARGET blake2 PROPERTY FOLDER "Third-party libraries")
target_link_libraries(libc4script PUBLIC blake2 libmisc)
# Make sure the bundled blake2.h wins over a system-wide one (e.g. Homebrew libb2 in /opt/homebrew/include)
target_include_directories(libc4script BEFORE PRIVATE $<TARGET_PROPERTY:blake2,INTERFACE_INCLUDE_DIRECTORIES>)

if(NOT C4GROUP_TOOL_ONLY)
	add_library(libopenclonk STATIC
		${OC_LIBOPENCLONK_SOURCES}
	)

	target_link_libraries(libopenclonk PUBLIC
		openclonk-common
		libc4script
		tinyxml2::tinyxml2
		$<$<TARGET_EXISTS:CURL::libcurl>:CURL::libcurl>
		$<$<TARGET_EXISTS:SDL3::Headers>:SDL3::Headers>
	)
	if(TARGET PNG::PNG)
		target_link_libraries(libopenclonk PUBLIC PNG::PNG)
	elseif(PNG_LIBRARIES)
		target_link_libraries(libopenclonk PUBLIC ${PNG_LIBRARIES})
	endif()
	target_compile_definitions(libopenclonk PRIVATE "COMPILED_AS_C4LIBRARY")
endif()

if(OC_PLATFORM_WEB)
	foreach(engine_lib libmisc libc4script libopenclonk)
		if(TARGET ${engine_lib})
			target_link_libraries(${engine_lib} PUBLIC openclonk-web-dependencies)
		endif()
	endforeach()
endif()

target_compile_definitions(libmisc PRIVATE "COMPILED_AS_C4LIBRARY")
target_compile_definitions(libc4script PRIVATE "COMPILED_AS_C4LIBRARY")

############################################################################
# Executables
############################################################################
if(NOT OC_PLATFORM_WEB)
	add_executable(c4script
		include/c4script/c4script.h
		src/lib/C4SimpleLog.cpp
		src/script/C4ScriptMain.cpp
		src/script/C4ScriptStandalone.cpp
		src/script/C4ScriptStandaloneStubs.cpp
	)
	set_property(TARGET c4script PROPERTY FOLDER "Utilities")
	target_compile_definitions(c4script PRIVATE "USE_CONSOLE")
	target_link_libraries(c4script PRIVATE
		libc4script
		${GETOPT_LIBRARIES}
	)
endif()

if(NOT HEADLESS_ONLY AND NOT C4GROUP_TOOL_ONLY)
	add_executable(openclonk WIN32 MACOSX_BUNDLE
		${OC_SYSTEM_SOURCES}
		${OC_GUI_SOURCES}
		${OC_CLONK_SOURCES}
	)

	target_link_libraries(openclonk PRIVATE
		$<$<TARGET_EXISTS:Freetype::Freetype>:Freetype::Freetype>
		${HARFBUZZ_LIBRARIES}
		$<$<TARGET_EXISTS:PNG::PNG>:PNG::PNG>
		$<$<TARGET_EXISTS:JPEG::JPEG>:JPEG::JPEG>
		$<$<TARGET_EXISTS:CURL::libcurl>:CURL::libcurl>
		$<$<TARGET_EXISTS:OpenClonk::Audio>:OpenClonk::Audio>
		$<$<TARGET_EXISTS:DbgHelp::DbgHelp>:DbgHelp::DbgHelp>
		${EXECINFO_LIBRARY}
		${GETOPT_LIBRARIES}
		${OPENGL_LIBRARIES}
		libopenclonk
	)
	target_include_directories(openclonk SYSTEM PRIVATE ${HARFBUZZ_INCLUDE_DIRS})
	if(NOT OC_PLATFORM_WEB)
		target_link_libraries(openclonk PRIVATE
			SDL3::SDL3
			Epoxy::Epoxy
		)
	endif()
	if(WIN32)
		target_link_libraries(openclonk PRIVATE cfgmgr32)
	endif()
	if(APPLE)
		# For the macOS-specific system code (C4AppMac.mm, C4FileMonitorMac.mm)
		target_link_libraries(openclonk PRIVATE "-framework Cocoa -framework CoreServices")
	endif()

	if(WITH_QT_EDITOR)
		target_compile_definitions(openclonk PRIVATE WITH_QT_EDITOR)
		target_link_libraries(openclonk PRIVATE Qt6::Widgets Qt6::OpenGLWidgets)

		# Deploy dependency libraries and platforms/ folder
		if(DEPLOY_QT_LIBRARIES)
			if(WIN32)
				include(DeployQt)
				windeployqt(openclonk)
			elseif(APPLE)
				include(DeployQt)
				macdeployqt(openclonk)
			endif()
		endif()
	endif()

	if(HAVE_BACKWARD)
		target_link_libraries(openclonk PRIVATE Backward::Backward)
	endif()
endif()

if(OC_PLATFORM_WEB)
	oc_configure_web_client(openclonk)
endif()

if(NOT C4GROUP_TOOL_ONLY AND NOT OC_PLATFORM_WEB)
	# Share the console engine with the simulation test, excluding the entry point.
	set(OC_SERVER_SYSTEM_SOURCES ${OC_SYSTEM_SOURCES})
	list(REMOVE_ITEM OC_SERVER_SYSTEM_SOURCES src/game/ClonkMain.cpp)
	add_library(openclonk-server-objects OBJECT
		${OC_SERVER_SYSTEM_SOURCES}
		${OC_CLONK_SOURCES}
		src/platform/C4AppT.cpp
		src/platform/C4StdInProc.cpp
		src/platform/C4StdInProc.h
	)
	add_library(openclonk-server-dependencies INTERFACE)
	target_compile_definitions(openclonk-server-dependencies INTERFACE "USE_CONSOLE")

	target_link_libraries(openclonk-server-dependencies INTERFACE
		$<$<TARGET_EXISTS:PNG::PNG>:PNG::PNG>
		$<$<TARGET_EXISTS:JPEG::JPEG>:JPEG::JPEG>
		$<$<TARGET_EXISTS:CURL::libcurl>:CURL::libcurl>
		$<$<TARGET_EXISTS:SDL3::Headers>:SDL3::Headers>
		$<$<TARGET_EXISTS:Readline::Readline>:Readline::Readline>
		$<$<TARGET_EXISTS:DbgHelp::DbgHelp>:DbgHelp::DbgHelp>
		${EXECINFO_LIBRARY}
		${GETOPT_LIBRARIES}
		libopenclonk
	)
	if(APPLE)
		target_link_libraries(openclonk-server-dependencies INTERFACE "-framework Cocoa -framework CoreServices")
	endif()
	if(HAVE_BACKWARD)
		target_link_libraries(openclonk-server-dependencies INTERFACE Backward::Backward)
	endif()
	add_library(openclonk-simulation STATIC src/simulation/Simulation.cpp)
	target_include_directories(openclonk-simulation PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
	target_link_libraries(openclonk-server-objects PUBLIC openclonk-server-dependencies)
	target_link_libraries(openclonk-simulation PRIVATE openclonk-server-dependencies)
	# Pass console objects directly to the final link, as for openclonk-server.
	# In an SDK archive a one-pass linker skips objects (e.g. StdMeshUpdate)
	# first referenced by the following libopenclonk archive.
	target_sources(openclonk-simulation INTERFACE $<TARGET_OBJECTS:openclonk-server-objects>)
	add_library(OpenClonk::Simulation ALIAS openclonk-simulation)
	if(CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
		add_executable(simulation-worker tools/simulation/worker.cpp)
		target_link_libraries(simulation-worker PRIVATE OpenClonk::Simulation)
		add_executable(simulation-example examples/simulation.cpp)
		target_link_libraries(simulation-example PRIVATE OpenClonk::Simulation)
	endif()

	add_executable(openclonk-server src/game/ClonkMain.cpp)
	target_link_libraries(openclonk-server PRIVATE openclonk-server-objects)
	install(TARGETS openclonk-server DESTINATION bin)
endif()

if(TARGET Qt6::Widgets AND NOT HEADLESS_ONLY AND NOT C4GROUP_TOOL_ONLY AND NOT OC_PLATFORM_WEB)
	qt6_add_resources(mape_resources "src/mape/mape.qrc")
	add_executable(mape ${MAPE_BASE_SOURCES} ${MAPE_SOURCES} ${mape_resources})
	set_target_properties(mape PROPERTIES AUTOMOC ON FOLDER "Utilities")
	target_link_libraries(mape PRIVATE
		Qt6::Widgets
		$<$<TARGET_EXISTS:OpenClonk::AudioHeaders>:OpenClonk::AudioHeaders>
		libc4script
	)
	if(MSVC)
		set_target_properties(mape PROPERTIES WIN32_EXECUTABLE ON)
		target_link_options(mape PRIVATE /ENTRY:mainCRTStartup)
	elseif(MINGW)
		set_target_properties(mape PROPERTIES LINK_FLAGS -mwindows)
	endif()
endif()

if(NOT OC_PLATFORM_WEB)
	add_executable(c4group
		src/c4group/C4GroupMain.cpp
		src/lib/C4SimpleLog.cpp
	)
	set_property(TARGET c4group PROPERTY FOLDER "Utilities")
	target_link_libraries(c4group PRIVATE libmisc)

	if(NOT C4GROUP_TOOL_ONLY)
		if(WIN32)
			target_link_libraries(libmisc PUBLIC iphlpapi ws2_32)
		endif()
	endif()
endif()

############################################################################
# Platform target properties (macOS bundle, MSVC, PCH, Xcode)
############################################################################
# This expands some variables in Info.plist as a side-effect. Xcode might then
# expand a second time, using the same syntax.
if(APPLE AND NOT CMAKE_GENERATOR STREQUAL "Xcode")
	set(EXECUTABLE_NAME openclonk)
endif()

if(NOT HEADLESS_ONLY AND NOT C4GROUP_TOOL_ONLY)
	set_target_properties(openclonk PROPERTIES MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/src/res/Info.plist")
endif()

if(MSVC)
	# set target output filenames to a per-configuration value
	function(oc_set_target_names target_name)
		if(NOT TARGET ${target_name})
			return()
		endif()
		foreach(CONFIG ${CMAKE_CONFIGURATION_TYPES})
			string(TOUPPER "${CONFIG}" CONFIG_UPPER)
			string(TOLOWER "${CONFIG}" CONFIG_LOWER)
			set_target_properties(${target_name} PROPERTIES RUNTIME_OUTPUT_DIRECTORY_${CONFIG_UPPER} "${CMAKE_CURRENT_BINARY_DIR}")
			if(NOT "${CONFIG}" STREQUAL "RelWithDebInfo")
				set_target_properties(${target_name} PROPERTIES RUNTIME_OUTPUT_NAME_${CONFIG_UPPER} "${target_name}-${CONFIG_LOWER}")
			endif()
		endforeach()
	endfunction()
	oc_set_target_names(openclonk)
	oc_set_target_names(openclonk-server)
	oc_set_target_names(c4group)
	oc_set_target_names(c4script)

	# cmake does not support embedding arbitrary manifests,
	# so we add it to the resource file ourselves and tell
	# MSVC not to create its own.
	if(TARGET openclonk)
		set_property(TARGET openclonk APPEND PROPERTY LINK_FLAGS "/MANIFEST:NO")
	endif()
endif()

if(HAVE_PRECOMPILED_HEADERS)
	# Each target gets its own precompiled C4Include.h, which CMake builds
	# before the target's other sources (the hand-made /Yc /Yu setup let all
	# targets write the same .pch file, which broke parallel Ninja builds).
	foreach(_pch_target libmisc libc4script libopenclonk openclonk openclonk-server-objects c4script c4group mape)
		if(TARGET ${_pch_target})
			target_precompile_headers(${_pch_target} PRIVATE
				"$<$<COMPILE_LANGUAGE:CXX>:${CMAKE_CURRENT_SOURCE_DIR}/src/C4Include.h>")
		endif()
	endforeach()
	# Sources that do not start with C4Include.h
	set_source_files_properties(
		src/script/C4ScriptMain.cpp
		${qt_editor_resources}
		${mape_resources}
		PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
endif()

if(APPLE AND TARGET openclonk)
	# A static freetype library needs bzip2; a shared one brings its own dependency
	if(FREETYPE_LIBRARIES MATCHES "\\.a(;|$)")
		find_package(BZip2 REQUIRED)
		target_link_libraries(openclonk PRIVATE ${BZIP2_LIBRARIES})
	endif()

	if(CMAKE_GENERATOR STREQUAL Xcode)
		set(CMAKE_XCODE_ATTRIBUTE_GCC_PRECOMPILE_PREFIX_HEADER YES)
		foreach(_xcode_target openclonk c4group libmisc)
			set_target_properties(${_xcode_target} PROPERTIES
				XCODE_ATTRIBUTE_GCC_PRECOMPILE_PREFIX_HEADER YES
				XCODE_ATTRIBUTE_GCC_PFE_FILE_C_DIALECTS "c++${CMAKE_CXX_STANDARD} objective-c++${CMAKE_CXX_STANDARD}"
				XCODE_ATTRIBUTE_GCC_PREFIX_HEADER "${CMAKE_CURRENT_SOURCE_DIR}/src/C4Include.h"
			)
		endforeach()
		set_target_properties(openclonk PROPERTIES XCODE_ATTRIBUTE_CLANG_ENABLE_OBJC_ARC YES)

		set(CMAKE_XCODE_ATTRIBUTE_GCC_VERSION "com.apple.compilers.llvm.clang.1_0")
		set(CMAKE_XCODE_ATTRIBUTE_CLANG_CXX_LANGUAGE_STANDARD "c++${CMAKE_CXX_STANDARD}")
		set(CMAKE_XCODE_ATTRIBUTE_CLANG_CXX_LIBRARY "libc++")
	endif()

	# Qt plugins that the editor needs at runtime
	set(_bundle_qt_plugins)
	if(WITH_QT_EDITOR)
		foreach(_plugin Qt6::QCocoaIntegrationPlugin Qt6::QMacStylePlugin)
			if(TARGET ${_plugin})
				list(APPEND _bundle_qt_plugins "--qt-plugin=$<TARGET_FILE:${_plugin}>")
			endif()
		endforeach()
	endif()

	add_custom_command(TARGET openclonk
		POST_BUILD COMMAND
		"${CMAKE_CURRENT_SOURCE_DIR}/tools/osx_bundle_libs"
		"$<$<BOOL:${CMAKE_SYSROOT}>:--sysroot=${CMAKE_SYSROOT}>"
		${_bundle_qt_plugins}
		"$<TARGET_FILE:openclonk>"
		VERBATIM
		COMMAND_EXPAND_LISTS
	)
endif()

############################################################################
# Tests, config.h, and packaging
############################################################################
if(CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR AND NOT C4GROUP_TOOL_ONLY AND NOT OC_PLATFORM_WEB)
	enable_testing()
	add_subdirectory(tests)
endif()

configure_file(${CMAKE_CURRENT_SOURCE_DIR}/config.h.cmake ${CMAKE_CURRENT_BINARY_DIR}/config.h)

if(CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
	include(Packaging)
endif()
