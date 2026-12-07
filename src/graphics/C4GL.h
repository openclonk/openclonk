/*
 * OpenClonk, http://www.openclonk.org
 *
 * Distributed under the terms of the ISC license; see accompanying file
 * "COPYING" for details.
 */

#ifndef INC_C4GL
#define INC_C4GL

#include <cstdint>

#ifdef OC_PLATFORM_WEB
#include <GLES3/gl3.h>

// Object labels are optional. The identifiers are absent from the GLES3 core header.
constexpr GLenum GL_BUFFER = 0x82E0;
constexpr GLenum GL_SHADER = 0x82E1;
constexpr GLenum GL_PROGRAM = 0x82E2;
constexpr GLenum GL_VERTEX_ARRAY = 0x8074;
#else
#include <epoxy/gl.h>
#endif

inline void C4GLWriteRGBA8(unsigned char *dest, uint32_t argb)
{
	dest[0] = static_cast<unsigned char>(argb >> 16);
	dest[1] = static_cast<unsigned char>(argb >> 8);
	dest[2] = static_cast<unsigned char>(argb);
	dest[3] = static_cast<unsigned char>(argb >> 24);
}

#endif
