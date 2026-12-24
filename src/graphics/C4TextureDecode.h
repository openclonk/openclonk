// Decoding is CPU-only. Only the main thread may upload to a C4Surface.
#pragma once

#include "graphics/StdPNG.h"
#include <vector>

class C4TextureDecode
{
public:
	explicit C4TextureDecode(bool isPNG) : isPNG(isPNG) {}
	bool Decode(std::vector<BYTE> &data, bool background);
	bool Upload(C4Surface &surface, int flags);

private:
	bool isPNG;
	CPNGFile png;
	unsigned int width{}, height{};
	std::vector<DWORD> pixels;
};
