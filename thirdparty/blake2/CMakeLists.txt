# OpenClonk, http://www.openclonk.org
#
# Copyright (c) 2018, The OpenClonk Team and contributors
#
# Distributed under the terms of the ISC license; see accompanying file
# "COPYING" for details.
#
# "Clonk" is a registered trademark of Matthes Bender, used with permission.
# See accompanying file "TRADEMARK" for details.
#
# To redistribute this file separately, substitute the full license texts
# for the above references.

# Only BLAKE2b is used (by the script engine), and its speed does not
# matter, so build the portable reference implementation alone.
add_library(blake2 STATIC
	blake2.h
	blake2-impl.h
	blake2b-ref.c
)
target_include_directories(blake2 PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
