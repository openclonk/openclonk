/*
 * mape - C4 C4Landscape::Active().txt editor
 *
 * Copyright (c) 2005-2009, Armin Burgmeier
 *
 * Distributed under the terms of the ISC license; see accompanying file
 * "COPYING" for details.
 *
 * "Clonk" is a registered trademark of Matthes Bender, used with permission.
 * See accompanying file "TRADEMARK" for details.
 *
 * To redistribute this file separately, substitute the full license texts
 * for the above references.
 */

#include "C4Version.h"
#include "mape/cpp-handles/version-handle.h"

extern "C" {

const char* c4_version_get()
{
  return C4VERSION;
}

} /* extern "C" */
