# OpenClonk, http://www.openclonk.org
#
# Copyright (c) 2026, The OpenClonk Team and contributors
#
# Distributed under the terms of the ISC license; see accompanying file
# "COPYING" for details.
#
# "Clonk" is a registered trademark of Matthes Bender, used with permission.
# See accompanying file "TRADEMARK" for details.
#
# To redistribute this file separately, substitute the full license texts
# for the above references.

# This module defines
#  HARFBUZZ_LIBRARIES, the library to link against
#  HARFBUZZ_FOUND, if false, do not try to link to HarfBuzz
#  HARFBUZZ_INCLUDE_DIRS, where to find headers.

find_package(harfbuzz CONFIG QUIET)
if(harfbuzz_FOUND OR TARGET harfbuzz::harfbuzz)
	if(NOT HARFBUZZ_LIBRARIES AND TARGET harfbuzz::harfbuzz)
		set(HARFBUZZ_LIBRARIES harfbuzz::harfbuzz)
	endif()
	if(NOT HARFBUZZ_INCLUDE_DIRS AND TARGET harfbuzz::harfbuzz)
		get_target_property(HARFBUZZ_INCLUDE_DIRS harfbuzz::harfbuzz INTERFACE_INCLUDE_DIRECTORIES)
	endif()
endif()

if(NOT HARFBUZZ_LIBRARIES)
	find_package(PkgConfig QUIET)
	if(PKG_CONFIG_FOUND)
		pkg_check_modules(HARFBUZZ QUIET IMPORTED_TARGET harfbuzz)
		if(HARFBUZZ_FOUND AND TARGET PkgConfig::HARFBUZZ)
			set(HARFBUZZ_LIBRARIES PkgConfig::HARFBUZZ)
		endif()
	endif()
endif()

if(NOT HARFBUZZ_LIBRARIES)
	find_path(HARFBUZZ_INCLUDE_DIR NAMES hb.h PATH_SUFFIXES harfbuzz)
	find_library(HARFBUZZ_LIBRARY NAMES harfbuzz)
	if(HARFBUZZ_INCLUDE_DIR)
		set(HARFBUZZ_INCLUDE_DIRS ${HARFBUZZ_INCLUDE_DIR})
	endif()
	if(HARFBUZZ_LIBRARY)
		set(HARFBUZZ_LIBRARIES ${HARFBUZZ_LIBRARY})
	endif()
	mark_as_advanced(HARFBUZZ_INCLUDE_DIR HARFBUZZ_LIBRARY)
endif()

include(FindPackageHandleStandardArgs)
find_package_handle_standard_args(HarfBuzz
	REQUIRED_VARS HARFBUZZ_LIBRARIES HARFBUZZ_INCLUDE_DIRS
)
