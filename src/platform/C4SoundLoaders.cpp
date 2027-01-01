/*
 * OpenClonk, http://www.openclonk.org
 *
 * Copyright (c) 2001-2009, RedWolf Design GmbH, http://www.clonk.de/
 * Copyright (c) 2009-2016, The OpenClonk Team and contributors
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

#include "C4Include.h"
#include "platform/C4SoundLoaders.h"

#include "game/C4Application.h"
#include "platform/C4MusicFile.h"


using namespace C4SoundLoaders;

SoundLoader* SoundLoader::first_loader(nullptr);

bool SoundLoader::Decode(SoundInfo* info, uint8_t* data, size_t data_length)
{
	for (SoundLoader* loader = first_loader; loader; loader = loader->next)
		if (loader->ReadInfo(info, data, data_length))
			return true;
	return false;
}

SoundDecoder::SoundDecoder(StdBuf &&data, std::string &&filename):
		data(std::move(data)), filename(std::move(filename))
{
	info.cancel = &cancel;
	try
	{
		result = std::async(std::launch::async, [this]() { return Run(); });
	}
	catch (const std::system_error &)
	{
		// No thread available: decode here when the result is requested
		result = std::async(std::launch::deferred, [this]() { return Run(); });
	}
}

SoundDecoder::~SoundDecoder()
{
	cancel = true;
	if (result.valid()) result.wait();
}

bool SoundDecoder::Run()
{
	if (data.isNull() && !data.LoadFromFile(filename.c_str())) return false;
	bool ok = SoundLoader::Decode(&info, static_cast<uint8_t *>(data.getMData()), data.getSize());
	data.Clear();
	return ok;
}

bool SoundDecoder::IsFinished() const
{
	// Also true for a deferred decode, which is done by GetResult
	return result.wait_for(std::chrono::seconds(0)) != std::future_status::timeout;
}

SoundInfo *SoundDecoder::GetResult()
{
	try
	{
		return result.get() ? &info : nullptr;
	}
	catch (const std::exception &)
	{
		// Not enough memory, or a damaged header claims an absurd length
		return nullptr;
	}
}

#if AUDIO_TK == AUDIO_TK_OPENAL
size_t VorbisLoader::mem_read_func(void* ptr, size_t byte_size, size_t size_to_read, void* datasource)
{
	size_t spaceToEOF;
	size_t actualSizeToRead;
	CompressedData* data = (CompressedData*)datasource;
	
	spaceToEOF = data->data_length - data->data_pos;
	if (size_to_read*byte_size < spaceToEOF)
		actualSizeToRead = size_to_read*byte_size;
	else
		actualSizeToRead = spaceToEOF;
	
	if (actualSizeToRead)
	{
		memcpy(ptr, (char*)data->data + data->data_pos, actualSizeToRead);
		data->data_pos += actualSizeToRead;
	}
	
	return actualSizeToRead;
}

int VorbisLoader::mem_seek_func(void* datasource, ogg_int64_t offset, int whence)
{
	CompressedData* data = (CompressedData*)datasource;
	
	switch (whence)
	{
	case SEEK_SET:
		data->data_pos = static_cast<size_t>(offset) < data->data_length ? static_cast<size_t>(offset) : data->data_length;
		break;
	case SEEK_CUR:
		data->data_pos += static_cast<size_t>(offset) < data->data_length - data->data_pos ? static_cast<size_t>(offset) : data->data_length - data->data_pos;
		break;
	case SEEK_END:
		data->data_pos = data->data_length+1;
		break;
	}
	return 0;
}

int VorbisLoader::mem_close_func(void* datasource)
{
	return 1;
}

long VorbisLoader::mem_tell_func(void* datasource)
{
	return ((CompressedData*)datasource)->data_pos;
}

size_t VorbisLoader::file_read_func(void* ptr, size_t byte_size, size_t size_to_read, void* datasource)
{
	C4MusicFileOgg *ogg = static_cast<C4MusicFileOgg *>(datasource);
	size_t bytes_to_read = size_to_read*byte_size;
	size_t bytes_read = 0u;
	ogg->source_file.Read(ptr, bytes_to_read, &bytes_read);
	return bytes_read / byte_size;
}

int VorbisLoader::file_seek_func(void* datasource, ogg_int64_t offset, int whence)
{
	C4MusicFileOgg *ogg = static_cast<C4MusicFileOgg *>(datasource);
	return ogg->source_file.Seek(static_cast<long int>(offset), whence);
}

int VorbisLoader::file_close_func(void* datasource)
{
	C4MusicFileOgg *ogg = static_cast<C4MusicFileOgg *>(datasource);
	ogg->source_file.Close();
	return 1;
}

long VorbisLoader::file_tell_func(void* datasource)
{
	C4MusicFileOgg *ogg = static_cast<C4MusicFileOgg *>(datasource);
	return ogg->source_file.Tell();
}

bool VorbisLoader::ReadInfo(SoundInfo* result, uint8_t* data, size_t data_length, uint32_t)
{
	CompressedData compressed(data, data_length);

	int endian = 0;

	vorbis_info* info;
	OggVorbis_File ogg_file;
	memset(&ogg_file, 0, sizeof(ogg_file));
	ov_callbacks callbacks;
	callbacks.read_func  = &mem_read_func;
	callbacks.seek_func = &mem_seek_func;
	callbacks.close_func = &mem_close_func;
	callbacks.tell_func = &mem_tell_func;
	
	// open using callbacks
	if (ov_open_callbacks(&compressed, &ogg_file, nullptr, 0, callbacks) != 0)
	{
		ov_clear(&ogg_file);
		return false;
	}

	// get information about sound
	info = ov_info(&ogg_file, -1);
	if (info->channels == 1)
		result->format = AL_FORMAT_MONO16;
	else
		result->format = AL_FORMAT_STEREO16;
	result->sample_rate = info->rate;
	result->sample_length = ov_time_total(&ogg_file, -1)/1000.0;

	// Compute the total buffer size
	const unsigned long total_size = static_cast<unsigned int>(result->sample_rate * result->sample_length * 1000.0 * info->channels * 2 + 0.5);
	const unsigned long extra_size = 1024 * 8;

	// read: try to read the whole track in one go, and if there is more data
	// than we predicted in total_size, read the additional data in 8K blocks.
	unsigned long buffer_size = 0;
	long bytes_read;
	do {
		if (result->cancel && *result->cancel)
		{
			ov_clear(&ogg_file);
			return false;
		}
		const int chunk_size = total_size + extra_size - std::min(total_size, buffer_size);
		int bitStream;
		if (buffer_size+chunk_size > result->sound_data.size())
			result->sound_data.resize(buffer_size+chunk_size);
		bytes_read = ov_read(&ogg_file, (char*)&result->sound_data[buffer_size], chunk_size*sizeof(uint8_t), endian, 2, 1, &bitStream);
		if (bytes_read > 0) buffer_size += bytes_read; // negative: damaged data, keep what we have
	} while (bytes_read > 0);
	result->sound_data.resize(buffer_size);
	
	// clear ogg file
	ov_clear(&ogg_file);
	return true;
}

VorbisLoader VorbisLoader::singleton;

namespace
{
	uint32_t ReadLE32(const uint8_t *p) { return p[0] | (p[1] << 8) | (p[2] << 16) | (uint32_t(p[3]) << 24); }
	uint16_t ReadLE16(const uint8_t *p) { return p[0] | (p[1] << 8); }
}

// Minimal RIFF/WAVE reader for uncompressed 8/16 bit PCM, mono or stereo
bool WavLoader::ReadInfo(SoundInfo* result, uint8_t* data, size_t data_length, uint32_t)
{
	if (data_length < 12 || memcmp(data, "RIFF", 4) != 0 || memcmp(data + 8, "WAVE", 4) != 0)
		return false;
	uint16_t format_tag = 0, channels = 0, bits = 0;
	uint32_t sample_rate = 0;
	const uint8_t *samples = nullptr;
	size_t samples_size = 0;
	// Walk the chunks; anything besides "fmt " and "data" (LIST, bext, JUNK, ...) is skipped
	for (size_t pos = 12; pos + 8 <= data_length; )
	{
		const uint8_t *chunk = data + pos;
		size_t chunk_size = ReadLE32(chunk + 4);
		size_t available = data_length - pos - 8;
		if (memcmp(chunk, "fmt ", 4) == 0)
		{
			if (chunk_size < 16 || chunk_size > available) return false;
			format_tag = ReadLE16(chunk + 8);
			channels = ReadLE16(chunk + 10);
			sample_rate = ReadLE32(chunk + 12);
			bits = ReadLE16(chunk + 22);
			// WAVE_FORMAT_EXTENSIBLE: the actual format is the first two bytes of the sub format GUID
			if (format_tag == 0xFFFE && chunk_size >= 26)
				format_tag = ReadLE16(chunk + 32);
		}
		else if (memcmp(chunk, "data", 4) == 0)
		{
			samples = chunk + 8;
			samples_size = std::min(chunk_size, available); // tolerate a truncated last chunk
		}
		pos += 8 + chunk_size + (chunk_size & 1); // chunks are padded to even size
	}
	if (format_tag != 1 /* PCM */ || !samples || !sample_rate) return false;
	if (channels == 1 && bits == 8) result->format = AL_FORMAT_MONO8;
	else if (channels == 1 && bits == 16) result->format = AL_FORMAT_MONO16;
	else if (channels == 2 && bits == 8) result->format = AL_FORMAT_STEREO8;
	else if (channels == 2 && bits == 16) result->format = AL_FORMAT_STEREO16;
	else return false;
	size_t frame_size = channels * bits / 8;
	samples_size -= samples_size % frame_size;
	result->sample_rate = sample_rate;
	result->sample_length = double(samples_size) / double(frame_size * sample_rate);
	result->sound_data.assign(samples, samples + samples_size);
	return true;
}

WavLoader WavLoader::singleton;

#endif
