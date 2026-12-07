/* OpenClonk, distributed under the ISC license. See COPYING. */
#ifndef INC_C4NetIOTCPFrame
#define INC_C4NetIOTCPFrame

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace C4NetIOTCPFrame
{
constexpr uint8_t Marker = 0xff;
constexpr std::size_t HeaderSize = 5;
enum class ByteOrder { Native, LittleEndian };

inline uint32_t ReadLength(const uint8_t *header, ByteOrder order)
{
	if (order == ByteOrder::Native)
	{
		uint32_t length;
		std::memcpy(&length, header + 1, sizeof(length));
		return length;
	}
	return uint32_t{header[1]} | (uint32_t{header[2]} << 8) |
	       (uint32_t{header[3]} << 16) | (uint32_t{header[4]} << 24);
}

inline void WriteHeader(uint8_t *header, uint32_t length, ByteOrder order)
{
	header[0] = Marker;
	if (order == ByteOrder::Native)
		std::memcpy(header + 1, &length, sizeof(length));
	else
		for (unsigned i = 0; i < 4; ++i)
			header[i + 1] = static_cast<uint8_t>(length >> (8 * i));
}
}

#endif
