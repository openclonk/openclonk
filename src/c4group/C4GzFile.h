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

/* gzip file streams for group files, on top of zlib's deflate/inflate.
 *
 * Group files are gzip files whose magic bytes are 1E 8C instead of 1F 8B.
 * Files are written with the new magic and a fixed header, and read with
 * either magic. Files without a gzip header are read as-is ("direct"). */

#ifndef INC_C4GzFile
#define INC_C4GzFile

#include <zlib.h>
#include <cstdio>
#include <memory>

class C4GzFile
{
public:
	~C4GzFile();
	C4GzFile(const C4GzFile &) = delete;
	C4GzFile &operator=(const C4GzFile &) = delete;

	// Take ownership of fd. Return nullptr on failure, in which case fd is closed.
	static std::unique_ptr<C4GzFile> OpenRead(int fd);
	static std::unique_ptr<C4GzFile> OpenWrite(int fd, int level);

	// Read up to len uncompressed bytes. Returns the number of bytes read,
	// 0 at end of file and -1 on error.
	int Read(void *buf, unsigned len);
	// Compress and write len bytes. Returns the number of bytes consumed.
	int Write(const void *buf, unsigned len);
	// Restart reading at the beginning of the file.
	bool Rewind();
	// True if the file has no gzip header and is read uncompressed.
	bool IsDirect() const { return direct; }
	// Finish the stream (in write mode) and close the file.
	bool Close();

private:
	explicit C4GzFile(FILE *file, bool write_mode);

	enum HeaderResult { HeaderOk, HeaderNoMagic, HeaderError };
	HeaderResult ReadHeader();
	int GetByte();
	uLong GetLong();
	bool FlushDeflate();
	bool PutLong(uLong value);

	static const unsigned BufferSize = 16384;

	FILE *file;
	bool write_mode;
	z_stream stream{};
	bool stream_initialized = false;
	std::unique_ptr<Bytef[]> buffer;
	int error = Z_OK;
	bool eof = false;        // end of the underlying file reached (read mode)
	bool direct = false;     // no gzip header (read mode)
	long data_start = 0;     // file offset after the header (read mode)
	uLong crc = 0;
};

#endif // INC_C4GzFile
