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

# TinyXML-2 11.0.0, https://github.com/leethomason/tinyxml2
# Only tinyxml2.cpp, tinyxml2.h and LICENSE.txt are bundled.
add_library(tinyxml2 STATIC
	tinyxml2.cpp
	tinyxml2.h
)
target_include_directories(tinyxml2 SYSTEM PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
add_library(tinyxml2::tinyxml2 ALIAS tinyxml2)
