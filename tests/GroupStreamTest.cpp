#include "C4Include.h"
#include "c4group/C4GzFile.h"
#include <gtest/gtest.h>

#ifdef _WIN32
#include <io.h>
#else
#include <unistd.h>
#endif

namespace
{
FILE *TemporaryStream()
{
#ifdef _WIN32
	return tmpfile();
#else
	// CTest runs in the writable build directory. Avoid a system tmpfs
	// with a separate per-user quota.
	char name[] = "group-stream-XXXXXX";
	int fd = mkstemp(name);
	if (fd == -1) return nullptr;
	unlink(name);
	FILE *file = fdopen(fd, "w+b");
	if (!file) close(fd);
	return file;
#endif
}

int Duplicate(FILE *file)
{
#ifdef _WIN32
	return _dup(_fileno(file));
#else
	return dup(fileno(file));
#endif
}
}

TEST(GroupStream, ConcatenatedMembersAndRewind)
{
	std::unique_ptr<FILE, int (*)(FILE *)> file(TemporaryStream(), fclose);
	ASSERT_TRUE(file);
	const std::string input(65537, 'a');
	for (int i = 0; i < 2; ++i)
	{
		auto writer = C4GzFile::OpenWrite(Duplicate(file.get()), 1);
		ASSERT_TRUE(writer);
		ASSERT_EQ(static_cast<int>(input.size()), writer->Write(input.data(), input.size()));
		ASSERT_TRUE(writer->Close());
	}
	ASSERT_EQ(0, fflush(file.get()));
	rewind(file.get());
	auto reader = C4GzFile::OpenRead(Duplicate(file.get()));
	ASSERT_TRUE(reader);
	ASSERT_FALSE(reader->IsDirect());
	std::string output(2 * input.size(), ' ');
	for (int i = 0; i < 2; ++i)
	{
		ASSERT_EQ(static_cast<int>(output.size()), reader->Read(output.data(), output.size()));
		EXPECT_EQ(input + input, output);
		EXPECT_EQ(0, reader->Read(output.data(), 1));
		ASSERT_TRUE(reader->Rewind());
	}
	EXPECT_TRUE(reader->Close());
}

TEST(GroupStream, TruncatedTrailer)
{
	// Raw deflate empty block with a CRC but no size trailer.
	const unsigned char data[] = {0x1e, 0x8c, 8, 0, 0, 0, 0, 0, 0, 11, 3, 0, 0, 0, 0, 0};
	std::unique_ptr<FILE, int (*)(FILE *)> file(TemporaryStream(), fclose);
	ASSERT_TRUE(file);
	ASSERT_EQ(sizeof(data), fwrite(data, 1, sizeof(data), file.get()));
	ASSERT_EQ(0, fflush(file.get()));
	rewind(file.get());
	auto reader = C4GzFile::OpenRead(Duplicate(file.get()));
	ASSERT_TRUE(reader);
	char byte;
	EXPECT_EQ(-1, reader->Read(&byte, 1));
	EXPECT_FALSE(reader->Close());
}
