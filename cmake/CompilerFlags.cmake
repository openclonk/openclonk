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
# Compiler standard, LTO, and common interface target
############################################################################
include(CheckCXXCompilerFlag)

if(NOT CMAKE_CXX_STANDARD)
	set(CMAKE_CXX_STANDARD 20)
endif()
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)

# Try to enable link-time optimization / link-time code generation /
# interprocedural optimization for release builds. (It makes linking slow;
# CI turns it off on some platforms to get results faster.)
option(ENABLE_LTO "Use link-time optimization for release builds" ON)
if(ENABLE_LTO AND NOT OC_PLATFORM_WEB)
	include(CheckIPOSupported)
	check_ipo_supported(RESULT result OUTPUT output)
	if(result)
		foreach(_config MINSIZEREL RELWITHDEBINFO RELEASE)
			set(CMAKE_INTERPROCEDURAL_OPTIMIZATION_${_config} TRUE)
		endforeach()
	else()
		message(WARNING "IPO is not supported: ${output}")
	endif()
endif()

add_library(openclonk-common INTERFACE)
target_include_directories(openclonk-common INTERFACE
	${CMAKE_CURRENT_BINARY_DIR}
	${CMAKE_CURRENT_SOURCE_DIR}/src
)
# Mark thirdparty as system headers so we don't get warnings from them
target_include_directories(openclonk-common SYSTEM INTERFACE
	${CMAKE_CURRENT_SOURCE_DIR}/thirdparty
)
target_compile_definitions(openclonk-common INTERFACE
	HAVE_CONFIG_H
	$<$<CONFIG:Debug>:_DEBUG>
	$<$<NOT:$<CONFIG:Debug>>:NDEBUG>
)

if(MSVC)
	if(CMAKE_CXX_COMPILER_ID MATCHES "MSVC")
		# Set up some additional flags only if we're using the MS compiler,
		# and not the clang-based toolchain
		target_compile_options(openclonk-common INTERFACE
			# Disable non-standard conversion from string literal to (nonconst) char*
			$<$<COMPILE_LANGUAGE:CXX>:/Zc:strictStrings>
			# Activate edit-and-continue in Debug builds
			"$<$<AND:$<COMPILE_LANGUAGE:CXX>,$<CONFIG:Debug>>:/ZI;/Gy>"
		)
	endif()

	# Fix inlining option that CMake overrides per default (/Ob1 -> /Ob2).
	foreach(_cfg RELWITHDEBINFO MINSIZEREL)
		if(CMAKE_CXX_FLAGS_${_cfg} MATCHES "/Ob1")
			string(REPLACE "/Ob1" "/Ob2" CMAKE_CXX_FLAGS_${_cfg} "${CMAKE_CXX_FLAGS_${_cfg}}")
		else()
			set(CMAKE_CXX_FLAGS_${_cfg} "${CMAKE_CXX_FLAGS_${_cfg}} /Ob2")
		endif()
	endforeach()

	# do not link the release CRT in debug builds
	target_link_options(openclonk-common INTERFACE $<$<CONFIG:Debug>:/NODEFAULTLIB:MSVCRT>)
	set(HAVE_PRECOMPILED_HEADERS ON CACHE INTERNAL "Compiler supports precompiled headers")

	# Suppress warnings about "non-secure" functions
	target_compile_definitions(openclonk-common INTERFACE
		_CRT_SECURE_NO_WARNINGS
		_SCL_SECURE_NO_WARNINGS
		_CRT_NONSTDC_NO_WARNINGS
	)
	target_compile_options(openclonk-common INTERFACE
		# Enable warning level 3 explicitly (CMP0092 no longer adds /W3 by default)
		/W3
		# Enable multi-core builds
		$<$<COMPILE_LANGUAGE:CXX>:/MP>
		# Disable warning C4244: 'conversion' conversion from 'type1' to 'type2', possible loss of data
		$<$<COMPILE_LANGUAGE:CXX>:/wd4244>
		# Disable warning C4267: 'var' : conversion from 'size_t' to 'type', possible loss of data (64 bit build only)
		$<$<COMPILE_LANGUAGE:CXX>:/wd4267>
		# Deleting a pointer to an incomplete type is undefined behavior in almost all cases
		$<$<COMPILE_LANGUAGE:CXX>:/we4150>
	)
endif()

if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
	target_compile_options(openclonk-common INTERFACE
		"$<$<COMPILE_LANGUAGE:CXX>:-Wall;-Wextra;-Wextra-tokens;-Wpointer-arith;-Wno-cast-align;-Wno-reorder;-Wno-unused-parameter;-Wnon-virtual-dtor;-Woverloaded-virtual>"
	)
elseif(CMAKE_COMPILER_IS_GNUCXX)
	target_compile_options(openclonk-common INTERFACE
		"$<$<COMPILE_LANGUAGE:CXX>:-Wall;-Wextra;-Wredundant-decls;-Wendif-labels;-Wpointer-arith;-Wcast-qual;-Wcast-align;-Wwrite-strings;-Winit-self;-Wsign-promo;-Wno-reorder;-Wno-unused-parameter;-Wnon-virtual-dtor;-Woverloaded-virtual;-Wformat-security>"
	)
endif()

# The simulation must compute identically on every platform. Clang (e.g. on
# arm64) and GCC may fuse a*b+c into one FMA instruction that rounds
# differently, so turn that off. MSVC does not contract by default.
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang" OR CMAKE_COMPILER_IS_GNUCXX)
	target_compile_options(openclonk-common INTERFACE
		-ffp-contract=off
		$<$<COMPILE_LANGUAGE:CXX>:-Werror=delete-incomplete>
	)
endif()

if(WIN32 AND MINGW)
	# Activate DEP and ASLR
	target_link_options(openclonk-common INTERFACE -Wl,--nxcompat -Wl,--dynamicbase)
endif()

if(APPLE)
	target_compile_options(openclonk-common INTERFACE $<$<COMPILE_LANGUAGE:CXX>:-fobjc-arc>)
	set(CMAKE_SHARED_LINKER_FLAGS "${CMAKE_SHARED_LINKER_FLAGS} -headerpad_max_install_names")
endif()

############################################################################
# Check for compiler quirks and required system headers
############################################################################
if(CMAKE_COMPILER_IS_GNUCXX AND CMAKE_CROSSCOMPILING)
	include(HandleGccCrossIncludePaths)
	HANDLE_GCC_CROSS_INCLUDE_PATHS(CXX c++)
	HANDLE_GCC_CROSS_INCLUDE_PATHS(C c)
endif()

include(CheckCXXSourceCompiles)
include(CheckCXXSymbolExists)
include(CheckIncludeFileCXX)

check_cxx_symbol_exists(vasprintf stdio.h HAVE_VASPRINTF)

CHECK_INCLUDE_FILE_CXX(io.h HAVE_IO_H)
CHECK_INCLUDE_FILE_CXX(share.h HAVE_SHARE_H)
CHECK_INCLUDE_FILE_CXX(signal.h HAVE_SIGNAL_H)
CHECK_INCLUDE_FILE_CXX(sys/stat.h HAVE_SYS_STAT_H)
CHECK_INCLUDE_FILE_CXX(sys/types.h HAVE_SYS_TYPES_H)
CHECK_INCLUDE_FILE_CXX(unistd.h HAVE_UNISTD_H)
CHECK_INCLUDE_FILE_CXX(execinfo.h HAVE_EXECINFO_H)
CHECK_INCLUDE_FILE_CXX(poll.h HAVE_POLL_H)
CHECK_INCLUDE_FILE_CXX(sys/inotify.h HAVE_SYS_INOTIFY_H)
CHECK_INCLUDE_FILE_CXX(sys/timerfd.h HAVE_SYS_TIMERFD_H)
CHECK_INCLUDE_FILE_CXX(sys/socket.h HAVE_SYS_SOCKET_H)
CHECK_INCLUDE_FILE_CXX(sys/eventfd.h HAVE_SYS_EVENTFD_H)
CHECK_INCLUDE_FILE_CXX(sys/file.h HAVE_SYS_FILE_H)
CHECK_CXX_SOURCE_COMPILES("#include <getopt.h>\nint main(int argc, char * argv[]) { getopt_long(argc, argv, \"\", 0, 0); }" HAVE_GETOPT_H)
