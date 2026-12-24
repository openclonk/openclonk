/*
 * OpenClonk, http://www.openclonk.org
 *
 * Copyright (c) 2026, The OpenClonk Team and contributors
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

/* gzip file streams for group files; replaces the modified gzio.c that
 * OpenClonk used to bundle, and writes byte-identical files. */

#include "C4Include.h"
#include "c4group/C4GzFile.h"

#ifdef _WIN32
#include <io.h>
#define fdopen _fdopen
#else
#include <unistd.h>
#endif

namespace
{
	const unsigned char MagicOld[2] = { 0x1f, 0x8b }; // standard gzip
	const unsigned char MagicNew[2] = { 0x1e, 0x8c }; // OpenClonk groups

	// gzip header flags
	const int HeadCrc = 0x02, ExtraField = 0x04, OrigName = 0x08, Comment = 0x10, Reserved = 0xE0;

	// Header written for new files: magic, deflate, no flags, no time, no extra
	// flags, OS code 0x0b (as the old gzio.c always wrote, on every platform)
	const unsigned char WriteHeader[10] = { MagicNew[0], MagicNew[1], Z_DEFLATED, 0, 0, 0, 0, 0, 0, 0x0b };
}

C4GzFile::C4GzFile(FILE *file, bool write_mode)
	: file(file), write_mode(write_mode), buffer(new Bytef[BufferSize])
{
	crc = crc32(0L, Z_NULL, 0);
}

C4GzFile::~C4GzFile()
{
	if (stream_initialized)
	{
		if (write_mode) deflateEnd(&stream);
		else inflateEnd(&stream);
	}
	if (file) fclose(file);
}

std::unique_ptr<C4GzFile> C4GzFile::OpenRead(int fd)
{
	FILE *f = fdopen(fd, "rb");
	if (!f) { close(fd); return nullptr; }
	std::unique_ptr<C4GzFile> gz(new C4GzFile(f, false));
	// Raw inflate: the gzip header and trailer are handled here
	if (inflateInit2(&gz->stream, -MAX_WBITS) != Z_OK) return nullptr;
	gz->stream_initialized = true;
	gz->stream.next_in = gz->buffer.get();
	gz->stream.avail_in = 0;
	switch (gz->ReadHeader())
	{
	case HeaderOk: break;
	case HeaderNoMagic: gz->direct = true; break;
	case HeaderError: return nullptr;
	}
	gz->data_start = ftell(f) - gz->stream.avail_in;
	return gz;
}

std::unique_ptr<C4GzFile> C4GzFile::OpenWrite(int fd, int level)
{
	FILE *f = fdopen(fd, "wb");
	if (!f) { close(fd); return nullptr; }
	std::unique_ptr<C4GzFile> gz(new C4GzFile(f, true));
	// Raw deflate with the parameters the old gzio.c used, so output is identical
	if (deflateInit2(&gz->stream, level, Z_DEFLATED, -MAX_WBITS, 8, Z_DEFAULT_STRATEGY) != Z_OK) return nullptr;
	gz->stream_initialized = true;
	gz->stream.next_out = gz->buffer.get();
	gz->stream.avail_out = BufferSize;
	if (fwrite(WriteHeader, 1, sizeof(WriteHeader), f) != sizeof(WriteHeader)) return nullptr;
	return gz;
}

int C4GzFile::GetByte()
{
	if (eof) return EOF;
	if (stream.avail_in == 0)
	{
		stream.avail_in = fread(buffer.get(), 1, BufferSize, file);
		stream.next_in = buffer.get();
		if (stream.avail_in == 0)
		{
			eof = true;
			if (ferror(file)) error = Z_ERRNO;
			return EOF;
		}
	}
	stream.avail_in--;
	return *stream.next_in++;
}

uLong C4GzFile::GetLong()
{
	uLong value = 0;
	for (int shift = 0; shift < 32; shift += 8)
	{
		int c = GetByte();
		if (c == EOF) error = Z_DATA_ERROR;
		value |= uLong(c & 0xff) << shift;
	}
	return value;
}

C4GzFile::HeaderResult C4GzFile::ReadHeader()
{
	// Make sure there are two bytes to look at for the magic
	if (stream.avail_in < 2)
	{
		if (stream.avail_in) buffer[0] = stream.next_in[0];
		size_t len = fread(buffer.get() + stream.avail_in, 1, BufferSize - stream.avail_in, file);
		if (len == 0 && ferror(file)) error = Z_ERRNO;
		stream.avail_in += len;
		stream.next_in = buffer.get();
		if (stream.avail_in < 2) return HeaderNoMagic;
	}
	const Bytef *p = stream.next_in;
	if (!(p[0] == MagicOld[0] && p[1] == MagicOld[1]) && !(p[0] == MagicNew[0] && p[1] == MagicNew[1]))
		return HeaderNoMagic;
	stream.next_in += 2;
	stream.avail_in -= 2;

	int method = GetByte();
	int flags = GetByte();
	if (method != Z_DEFLATED || (flags & Reserved) != 0) return HeaderError;
	for (int i = 0; i < 6; ++i) GetByte(); // time, extra flags, OS code
	if (flags & ExtraField)
	{
		unsigned len = GetByte();
		len |= unsigned(GetByte()) << 8;
		while (len-- && GetByte() != EOF) {}
	}
	if (flags & OrigName) { int c; while ((c = GetByte()) != 0 && c != EOF) {} }
	if (flags & Comment) { int c; while ((c = GetByte()) != 0 && c != EOF) {} }
	if (flags & HeadCrc) { GetByte(); GetByte(); }
	return eof ? HeaderError : HeaderOk;
}

int C4GzFile::Read(void *buf, unsigned len)
{
	if (write_mode) return -1;
	if (error == Z_DATA_ERROR || error == Z_ERRNO) return -1;
	if (error == Z_STREAM_END) return 0;

	if (direct)
	{
		// Uncompressed file: hand out buffered bytes, then read directly
		unsigned n = std::min<unsigned>(stream.avail_in, len);
		memcpy(buf, stream.next_in, n);
		stream.next_in += n;
		stream.avail_in -= n;
		if (n < len) n += fread(static_cast<Bytef *>(buf) + n, 1, len - n, file);
		return n;
	}

	Bytef *start = static_cast<Bytef *>(buf); // start of data not yet in the CRC
	stream.next_out = start;
	stream.avail_out = len;
	while (stream.avail_out != 0)
	{
		if (stream.avail_in == 0 && !eof)
		{
			stream.avail_in = fread(buffer.get(), 1, BufferSize, file);
			stream.next_in = buffer.get();
			if (stream.avail_in == 0)
			{
				eof = true;
				if (ferror(file)) { error = Z_ERRNO; break; }
			}
		}
		error = inflate(&stream, Z_NO_FLUSH);
		if (error == Z_STREAM_END)
		{
			// End of a gzip member: check CRC, skip the length
			crc = crc32(crc, start, stream.next_out - start);
			start = stream.next_out;
			if (GetLong() != crc || error == Z_DATA_ERROR)
			{
				error = Z_DATA_ERROR;
			}
			else
			{
				GetLong();
				if (error == Z_DATA_ERROR) break;
				// Another member may follow (concatenated gzip files)
				switch (ReadHeader())
				{
				case HeaderOk:
					inflateReset(&stream);
					crc = crc32(0L, Z_NULL, 0);
					error = Z_OK;
					break;
				case HeaderNoMagic: error = Z_STREAM_END; break; // done
				case HeaderError: error = Z_DATA_ERROR; break;
				}
			}
		}
		if (eof && error == Z_BUF_ERROR) error = Z_DATA_ERROR;
		if (error != Z_OK || eof) break;
	}
	crc = crc32(crc, start, stream.next_out - start);

	unsigned produced = len - stream.avail_out;
	if (produced == 0 && (error == Z_DATA_ERROR || error == Z_ERRNO)) return -1;
	return produced;
}

int C4GzFile::Write(const void *buf, unsigned len)
{
	if (!write_mode) return 0;
	stream.next_in = static_cast<Bytef *>(const_cast<void *>(buf));
	stream.avail_in = len;
	while (stream.avail_in != 0)
	{
		if (stream.avail_out == 0)
		{
			if (fwrite(buffer.get(), 1, BufferSize, file) != BufferSize) { error = Z_ERRNO; break; }
			stream.next_out = buffer.get();
			stream.avail_out = BufferSize;
		}
		error = deflate(&stream, Z_NO_FLUSH);
		if (error != Z_OK) break;
	}
	crc = crc32(crc, static_cast<const Bytef *>(buf), len);
	return len - stream.avail_in;
}

bool C4GzFile::FlushDeflate()
{
	bool done = false;
	for (;;)
	{
		unsigned len = BufferSize - stream.avail_out;
		if (len != 0)
		{
			if (fwrite(buffer.get(), 1, len, file) != len) { error = Z_ERRNO; return false; }
			stream.next_out = buffer.get();
			stream.avail_out = BufferSize;
		}
		if (done) break;
		error = deflate(&stream, Z_FINISH);
		if (len == 0 && error == Z_BUF_ERROR) error = Z_OK;
		done = (stream.avail_out != 0 || error == Z_STREAM_END);
		if (error != Z_OK && error != Z_STREAM_END) break;
	}
	return error == Z_STREAM_END || error == Z_OK;
}

bool C4GzFile::PutLong(uLong value)
{
	unsigned char bytes[4];
	for (int i = 0; i < 4; ++i) { bytes[i] = value & 0xff; value >>= 8; }
	return fwrite(bytes, 1, 4, file) == 4;
}

bool C4GzFile::Rewind()
{
	if (write_mode) return false;
	error = Z_OK;
	eof = false;
	stream.avail_in = 0;
	stream.next_in = buffer.get();
	crc = crc32(0L, Z_NULL, 0);
	if (!direct) inflateReset(&stream);
	return fseek(file, data_start, SEEK_SET) == 0;
}

bool C4GzFile::Close()
{
	bool ok = true;
	if (write_mode)
	{
		ok = FlushDeflate();
		// Trailer: CRC32 and uncompressed size (mod 2^32)
		if (ok) ok = PutLong(crc) && PutLong(stream.total_in & 0xffffffff);
	}
	if (stream_initialized)
	{
		if (write_mode) deflateEnd(&stream);
		else inflateEnd(&stream);
		stream_initialized = false;
	}
	if (file && fclose(file) != 0) ok = false;
	file = nullptr;
	if (!write_mode && error < 0 && error != Z_BUF_ERROR) ok = false;
	return ok;
}
