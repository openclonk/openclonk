/*
 * OpenClonk, http://www.openclonk.org
 *
 * Copyright (c) 2010-2016, The OpenClonk Team and contributors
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

#ifndef INC_C4SoundLoaders
#define INC_C4SoundLoaders

#include "platform/C4SoundIncludes.h"
#include "platform/C4SoundSystem.h"

namespace C4SoundLoaders
{
	struct SoundInfo
	{
	public:
		double sample_length;
		uint32_t sample_rate;
		std::vector<uint8_t> sound_data;
#if AUDIO_TK == AUDIO_TK_OPENAL
		ALenum format;
#endif
		C4SoundHandle final_handle{0};

		SoundInfo(): sound_data() {}
	};
	
	class SoundLoader
	{
	public:
		static const int OPTION_Raw = 1;
	public:
		static SoundLoader* first_loader;
		SoundLoader* next;
		SoundLoader()
		{
			next = first_loader;
			first_loader = this;
		}
		virtual ~SoundLoader() = default;
		virtual bool ReadInfo(SoundInfo* info, uint8_t* data, size_t data_length, uint32_t options = 0) = 0;
	};

#if AUDIO_TK == AUDIO_TK_OPENAL
	class VorbisLoader: public SoundLoader
	{
	public: // needed by C4MusicFileOgg
		struct CompressedData
		{
		public:
			uint8_t* data{nullptr};
			size_t data_length{0};
			size_t data_pos{0};
			StdBuf owned_data; // holds data if it is owned
			CompressedData(uint8_t* data, size_t data_length): data(data), data_length(data_length) {}
			CompressedData() = default;
			void SetOwnedData(StdBuf &&owned_data)
			{ this->owned_data=std::move(owned_data); data=static_cast<uint8_t*>(this->owned_data.getMData()); data_length=this->owned_data.getSize(); data_pos=0; }
		};
		// load from compressed data held in memory buffer
		static size_t mem_read_func(void* ptr, size_t byte_size, size_t size_to_read, void* datasource);
		static int mem_seek_func(void* datasource, ogg_int64_t offset, int whence);
		static int mem_close_func(void* datasource);
		static long mem_tell_func(void* datasource);
		// load directly from file
		static size_t file_read_func(void* ptr, size_t byte_size, size_t size_to_read, void* datasource);
		static int file_seek_func(void* datasource, ogg_int64_t offset, int whence);
		static int file_close_func(void* datasource);
		static long file_tell_func(void* datasource);
	public:
		bool ReadInfo(SoundInfo* result, uint8_t* data, size_t data_length, uint32_t) override;
	protected:
		static VorbisLoader singleton;
	};
	// uncompressed PCM wav loader
	class WavLoader: public SoundLoader
	{
	public:
		bool ReadInfo(SoundInfo* result, uint8_t* data, size_t data_length, uint32_t) override;
	protected:
		static WavLoader singleton;
	};

#endif
}

#endif
