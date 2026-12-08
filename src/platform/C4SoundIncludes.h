/*
 * OpenClonk, http://www.openclonk.org
 *
 * Copyright (c) 2014-2016, The OpenClonk Team and contributors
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

// Put all the terrible walls of includes for sound toolkits here

#ifndef INC_C4SoundIncludes
#define INC_C4SoundIncludes

typedef unsigned int C4SoundHandle;

#if AUDIO_TK == AUDIO_TK_OPENAL && !defined(COMPILED_AS_C4LIBRARY)
#	ifdef OC_PLATFORM_WEB
#		include <AL/al.h>
#		include <AL/alc.h>
#	else
#		include <al.h>
#		include <alc.h>
#	endif
#   ifdef HAVE_ALEXT
#	  include <alext.h>
#   endif
#	include <type_traits>
	static_assert(std::is_same_v<ALuint, C4SoundHandle>);
#	include <vorbis/codec.h>
#	include <vorbis/vorbisfile.h>
#	include <ogg/os_types.h>
#endif

#endif
