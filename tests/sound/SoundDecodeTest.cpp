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

/* Tests the engine's sound system on OpenAL Soft's null device: long sounds are decoded on a thread
 * during the game, and must behave like sounds that are ready at once. */

#include "C4Include.h"

#include "config/C4Config.h"
#include "config/C4Reloc.h"
#include "game/C4Application.h"
#include "game/C4Game.h"
#include "object/C4Object.h"
#include "platform/C4SoundIncludes.h"
#include "platform/C4SoundInstance.h"
#include "platform/C4SoundSystem.h"

#include <gtest/gtest.h>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <random>
#include <thread>

namespace fs = std::filesystem;

// Takes hundreds of milliseconds to decode, so it is always still being decoded right after it was requested
static const char *LongFile = OC_TEST_SOUND_PATH "/Liquids.ocg/StereoRain.ogg";
static const char *MediumFile = OC_TEST_SOUND_PATH "/Fire.ocg/Fuse.ogg";
static const char *ShortFile = OC_TEST_SOUND_PATH "/UI.ocg/Click2.ogg";

class SoundDecodeTest : public ::testing::Test
{
protected:
	fs::path dir;
	std::unique_ptr<C4Application> app;

	void SetUp() override
	{
		dir = fs::temp_directory_path() / ("oc-sound-test-" + std::to_string(std::random_device()()));
		fs::create_directories(dir / "Sound.ocg");
		fs::copy_file(LongFile, dir / "Sound.ocg" / "Long.ogg");
		fs::copy_file(ShortFile, dir / "Sound.ocg" / "Short.ogg");
		const std::string rain = ReadFile(LongFile);
		// A valid header is all that is checked when sounds are registered
		WriteFile("Broken.ogg", "OggS" + std::string(100000, 'x'));
		// Headers are fine, the rest is damaged
		WriteFile("Garbled.ogg", rain.substr(0, 6000) + std::string(100000, 'x'));
		WriteFile("Truncated.ogg", rain.substr(0, rain.size() / 2));

		app = std::make_unique<C4Application>();
		C4Config::Active().Default();
		C4Config::Active().Sound.RXSound = true;
		C4Config::Active().Sound.SoundVolume = 100;
		app->Reloc.AddPath(dir.string().c_str());
		if (!app->SoundSystem.Init()) GTEST_SKIP() << "No sound device";
		SetGameRunning(true);
	}

	void TearDown() override
	{
		SetGameRunning(false);
		app->SoundSystem.Clear();
		app->MusicSystem.Clear();
		app.reset();
		fs::remove_all(dir);
	}

	static std::string ReadFile(const fs::path &path)
	{
		std::ifstream file(path, std::ios::binary);
		return std::string(std::istreambuf_iterator<char>(file), {});
	}
	void WriteFile(const char *name, const std::string &data)
	{
		std::ofstream(dir / "Sound.ocg" / name, std::ios::binary) << data;
	}

	void SetGameRunning(bool running) { app->Game.IsRunning = running; }

	C4SoundEffect *Effect(const std::string &name)
	{
		for (C4SoundEffect *fx = app->SoundSystem.GetFirstSound(); fx; fx = fx->Next)
			if (fx->Name == name) return fx;
		return nullptr;
	}
	void ExpectDecoding(const std::string &name)
	{
		ASSERT_TRUE(Effect(name));
		ASSERT_TRUE(Effect(name)->IsDecoding());
	}
	// The game goes on until the sound is ready
	void FinishDecoding(const std::string &name)
	{
		for (int i = 0; i < 60000 && Effect(name)->IsDecoding(); ++i)
		{
			std::this_thread::sleep_for(std::chrono::milliseconds(1));
			app->SoundSystem.Execute();
		}
		ASSERT_FALSE(Effect(name)->IsDecoding());
	}

	// Everything OpenAL is playing. OpenAL Soft numbers its sources from one.
	static std::vector<ALuint> Playing()
	{
		std::vector<ALuint> result;
		for (ALuint source = 1; source <= 1024; ++source)
			if (alIsSource(source))
			{
				ALint state;
				alGetSourcei(source, AL_SOURCE_STATE, &state);
				if (state == AL_PLAYING) result.push_back(source);
			}
		return result;
	}
	static ALint SourceInt(ALuint source, ALenum what) { ALint v = -1; alGetSourcei(source, what, &v); return v; }
	static float SourceFloat(ALuint source, ALenum what) { float v = -1; alGetSourcef(source, what, &v); return v; }
	static ALint SampleSize(C4SoundEffect *fx) { ALint v = -1; alGetBufferi(fx->pSample, AL_SIZE, &v); return v; }
};

TEST_F(SoundDecodeTest, LongSoundStartsWhenDecoded)
{
	C4SoundInstance *inst = StartSoundEffect("Long");
	ASSERT_TRUE(inst);
	ExpectDecoding("Long.ogg");
	EXPECT_TRUE(inst->Playing());
	EXPECT_EQ(inst, GetSoundInstance("Long", nullptr));
	EXPECT_TRUE(Playing().empty());
	// More game ticks must neither drop nor restart it
	app->SoundSystem.Execute();
	EXPECT_EQ(inst, GetSoundInstance("Long", nullptr));

	FinishDecoding("Long.ogg");
	ASSERT_EQ(1u, Playing().size());
	EXPECT_FALSE(SourceInt(Playing()[0], AL_LOOPING));
	EXPECT_FLOAT_EQ(1.0f, SourceFloat(Playing()[0], AL_GAIN));
	EXPECT_EQ(inst, GetSoundInstance("Long", nullptr));

	// Same sample as from the immediate decoder
	C4SoundEffect immediate;
	std::string data = ReadFile(LongFile);
	ASSERT_TRUE(immediate.Load(reinterpret_cast<uint8_t *>(data.data()), data.size()));
	EXPECT_EQ(SampleSize(&immediate), SampleSize(Effect("Long.ogg")));
	EXPECT_EQ(immediate.Length, Effect("Long.ogg")->Length);
	EXPECT_EQ(immediate.SampleRate, Effect("Long.ogg")->SampleRate);

	// Known from now on
	StopSoundEffect("Long", nullptr);
	app->SoundSystem.Execute();
	EXPECT_TRUE(StartSoundEffect("Long"));
	EXPECT_EQ(1u, Playing().size());
}

TEST_F(SoundDecodeTest, ShortSoundStartsAtOnce)
{
	ASSERT_TRUE(StartSoundEffect("Short"));
	EXPECT_FALSE(Effect("Short.ogg")->IsDecoding());
	EXPECT_EQ(1u, Playing().size());
}

TEST_F(SoundDecodeTest, LongSoundStartsAtOnceOutsideTheGame)
{
	SetGameRunning(false);
	ASSERT_TRUE(StartSoundEffect("Long"));
	EXPECT_FALSE(Effect("Long.ogg")->IsDecoding());
	EXPECT_EQ(1u, Playing().size());
}

TEST_F(SoundDecodeTest, StopWhileDecoding)
{
	ASSERT_TRUE(StartSoundEffect("Long", true));
	ExpectDecoding("Long.ogg");
	StopSoundEffect("Long", nullptr);
	app->SoundSystem.Execute();
	EXPECT_FALSE(GetSoundInstance("Long", nullptr));
	FinishDecoding("Long.ogg");
	EXPECT_TRUE(Playing().empty());
	EXPECT_EQ(0, Effect("Long.ogg")->Instances);
}

TEST_F(SoundDecodeTest, RestartWhileDecoding)
{
	ASSERT_TRUE(StartSoundEffect("Long", true));
	StopSoundEffect("Long", nullptr);
	app->SoundSystem.Execute();
	ASSERT_TRUE(StartSoundEffect("Long", true, 50));
	ExpectDecoding("Long.ogg");
	FinishDecoding("Long.ogg");
	ASSERT_EQ(1u, Playing().size());
	EXPECT_FLOAT_EQ(0.5f, SourceFloat(Playing()[0], AL_GAIN));
}

TEST_F(SoundDecodeTest, ChangesWhileDecodingAreApplied)
{
	ASSERT_TRUE(StartSoundEffect("Long", true));
	SoundLevel("Long", nullptr, 50);
	SoundPan("Long", nullptr, -40);
	SoundPitch("Long", nullptr, 20);
	ExpectDecoding("Long.ogg");
	FinishDecoding("Long.ogg");
	ASSERT_EQ(1u, Playing().size());
	const ALuint source = Playing()[0];
	EXPECT_TRUE(SourceInt(source, AL_LOOPING));
	EXPECT_FLOAT_EQ(0.5f, SourceFloat(source, AL_GAIN));
	EXPECT_FLOAT_EQ(1.2f, SourceFloat(source, AL_PITCH));
	float x, y, z;
	alGetSource3f(source, AL_POSITION, &x, &y, &z);
	EXPECT_FLOAT_EQ(-0.4f, x);
}

TEST_F(SoundDecodeTest, SilencedWhileDecoding)
{
	// A sound that has become inaudible is dropped, a loop comes back with its volume
	C4SoundInstance *once = StartSoundEffect("Long");
	ASSERT_TRUE(once);
	once->SetVolume(0);
	once->Execute();
	EXPECT_FALSE(once->Playing());
	app->SoundSystem.Execute();
	EXPECT_FALSE(GetSoundInstance("Long", nullptr));

	C4SoundInstance *loop = StartSoundEffect("Long", true);
	ASSERT_TRUE(loop);
	loop->SetVolume(0);
	loop->Execute();
	ExpectDecoding("Long.ogg");
	FinishDecoding("Long.ogg");
	EXPECT_TRUE(Playing().empty());
	loop->SetVolume(100);
	app->SoundSystem.Execute();
	EXPECT_EQ(1u, Playing().size());
}

TEST_F(SoundDecodeTest, NearbyDuplicatesAreSuppressedAsUsual)
{
	// Only one instance of a global sound plays at a time, others are dropped
	ASSERT_TRUE(StartSoundEffect("Long"));
	StartSoundEffect("Long");
	EXPECT_EQ(2, Effect("Long.ogg")->Instances);
	ExpectDecoding("Long.ogg");
	app->SoundSystem.Execute();
	EXPECT_EQ(1, Effect("Long.ogg")->Instances);
	FinishDecoding("Long.ogg");
	EXPECT_EQ(1u, Playing().size());
}

TEST_F(SoundDecodeTest, ObjectRemovedWhileDecoding)
{
	auto obj = std::make_unique<C4Object>();
	obj->Status = C4OS_NORMAL;
	obj->Audible = 100;
	obj->AudiblePan = 0;
	obj->AudiblePlayer = NO_OWNER;
	ASSERT_TRUE(StartSoundEffect("Long", true, 100, obj.get()));
	ExpectDecoding("Long.ogg");
	app->SoundSystem.ClearPointers(obj.get());
	EXPECT_FALSE(GetSoundInstance("Long", obj.get()));
	obj->Status = C4OS_DELETED;
	obj.reset();
	FinishDecoding("Long.ogg");
	EXPECT_TRUE(Playing().empty());
	EXPECT_EQ(0, Effect("Long.ogg")->Instances);
}

TEST_F(SoundDecodeTest, DamagedSounds)
{
	for (const std::string name : {"Broken", "Garbled"})
	{
		SCOPED_TRACE(name);
		StartSoundEffect(name.c_str(), true);
		ExpectDecoding(name + ".ogg");
		FinishDecoding(name + ".ogg");
		// Immediate decoding accepts the same files
		std::string data = ReadFile(dir / "Sound.ocg" / (name + ".ogg"));
		C4SoundEffect immediate;
		const bool ok = immediate.Load(reinterpret_cast<uint8_t *>(data.data()), data.size());
		EXPECT_EQ(ok, !!Effect(name + ".ogg")->pSample);
		EXPECT_EQ(ok ? 1 : 0, Effect(name + ".ogg")->Instances);
		EXPECT_EQ(ok, !!StartSoundEffect(name.c_str(), true));
	}
	EXPECT_TRUE(Effect("Broken.ogg")->IsLazyFailed());
	EXPECT_FALSE(Effect("Long.ogg")->IsLazyFailed());
	// Plays as far as it goes
	ASSERT_TRUE(StartSoundEffect("Truncated"));
	EXPECT_FALSE(Effect("Truncated.ogg")->IsLazyFailed());
	FinishDecoding("Truncated.ogg");
	EXPECT_EQ(1, Effect("Truncated.ogg")->Instances);
}

TEST_F(SoundDecodeTest, DamageAnywhereIsHandled)
{
	const std::string good = ReadFile(MediumFile);
	for (size_t pos = 0; pos < good.size(); pos += 1000)
	{
		SCOPED_TRACE(pos);
		// Damaged from here on, and damaged only here
		for (const size_t size : {good.size() - pos, std::min<size_t>(good.size() - pos, 1000)})
		{
			std::string data = good;
			data.replace(pos, size, size, 'x');
			C4SoundEffect fx;
			EXPECT_NO_THROW(fx.Load(reinterpret_cast<uint8_t *>(data.data()), data.size()));
		}
	}
}

TEST_F(SoundDecodeTest, MissingPagePlaysUpToTheHole)
{
	std::string data = ReadFile(MediumFile);
	const size_t page = data.find("OggS", data.size() / 2);
	ASSERT_NE(std::string::npos, page);
	const size_t next = data.find("OggS", page + 4);
	ASSERT_NE(std::string::npos, next);
	data.erase(page, next - page);
	C4SoundEffect fx;
	ASSERT_TRUE(fx.Load(reinterpret_cast<uint8_t *>(data.data()), data.size()));
	EXPECT_LT(0, SampleSize(&fx));
}

TEST_F(SoundDecodeTest, FileVanishesBeforeFirstUse)
{
	WriteFile("Truncated.ogg", "");
	EXPECT_FALSE(StartSoundEffect("Truncated"));
	fs::remove(dir / "Sound.ocg" / "Long.ogg");
	EXPECT_FALSE(StartSoundEffect("Long"));
	EXPECT_TRUE(Effect("Long.ogg")->IsLazyFailed());
}

TEST_F(SoundDecodeTest, ReloadAndShutdownWhileDecoding)
{
	ASSERT_TRUE(StartSoundEffect("Long", true));
	ExpectDecoding("Long.ogg");
	// A sound of the same name replaces the one that is being decoded
	C4Group group;
	ASSERT_TRUE(group.Open((dir / "Sound.ocg").string().c_str()));
	app->SoundSystem.LoadEffects(group, nullptr, false);
	EXPECT_FALSE(GetSoundInstance("Long", nullptr));
	EXPECT_FALSE(Effect("Long.ogg")->IsDecoding());
	ASSERT_TRUE(StartSoundEffect("Long", true));
	ExpectDecoding("Long.ogg");
	// Restart, as from the sound options
	app->SoundSystem.Clear();
	EXPECT_FALSE(app->SoundSystem.GetFirstSound());
	ASSERT_TRUE(app->SoundSystem.Init());
	ASSERT_TRUE(StartSoundEffect("Long", true));
	ExpectDecoding("Long.ogg");
	// TearDown shuts down with the decoder still running
}

TEST_F(SoundDecodeTest, PackedGroup)
{
	app->SoundSystem.Clear();
	const std::string packed = (dir / "Sound.tmp").string();
	ASSERT_TRUE(C4Group_PackDirectoryTo((dir / "Sound.ocg").string().c_str(), packed.c_str()));
	fs::remove_all(dir / "Sound.ocg");
	fs::rename(packed, dir / "Sound.ocg");
	ASSERT_TRUE(app->SoundSystem.Init());
	ASSERT_TRUE(StartSoundEffect("Long", true));
	ExpectDecoding("Long.ogg");
	FinishDecoding("Long.ogg");
	EXPECT_EQ(1u, Playing().size());
	StartSoundEffect("Broken", true);
	ExpectDecoding("Broken.ogg");
	FinishDecoding("Broken.ogg");
	EXPECT_EQ(0, Effect("Broken.ogg")->Instances);
}

TEST_F(SoundDecodeTest, SeveralSoundsAtOnce)
{
	fs::copy_file(MediumFile, dir / "Sound.ocg" / "Medium.ogg");
	fs::copy_file(LongFile, dir / "Sound.ocg" / "Long2.ogg");
	app->SoundSystem.Clear();
	ASSERT_TRUE(app->SoundSystem.Init());
	ASSERT_TRUE(StartSoundEffect("Long", true));
	ASSERT_TRUE(StartSoundEffect("Long2", true));
	ASSERT_TRUE(StartSoundEffect("Medium", true));
	ASSERT_TRUE(StartSoundEffect("Short", true));
	EXPECT_EQ(1u, Playing().size());
	// Decoders do not wait for each other
	FinishDecoding("Medium.ogg");
	EXPECT_TRUE(Effect("Long.ogg")->IsDecoding() || Effect("Long2.ogg")->IsDecoding());
	FinishDecoding("Long.ogg");
	FinishDecoding("Long2.ogg");
	EXPECT_EQ(4u, Playing().size());
}

int main(int argc, char **argv)
{
	::testing::InitGoogleTest(&argc, argv);
	return RUN_ALL_TESTS();
}
