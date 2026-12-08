/*
 * OpenClonk, http://www.openclonk.org
 *
 * Copyright (c) 2005-2009, Armin Burgmeier
 * Copyright (c) 2013-2026, The OpenClonk Team and contributors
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
#include "C4Version.h"
#include "c4group/C4Group.h"
#include "graphics/CSurface8.h"
#include "landscape/C4Landscape.h"
#include "landscape/C4MapCreatorS2.h"
#include "landscape/C4MapScript.h"
#include "landscape/C4Material.h"
#include "landscape/C4Scenario.h"
#include "landscape/C4Texture.h"
#include "lib/C4Random.h"
#include "lib/StdMeshLoader.h"
#include "object/C4Def.h"
#include "object/C4DefList.h"
#include "script/C4Aul.h"
#include "script/C4ScriptHost.h"

#include "mape/MapeEngine.h"

#include <QElapsedTimer>
#include <QFileInfo>

#include <cmath>
#include <ctime>
#include <stdexcept>

namespace MapeLog
{
	void Clear();
	const char *GetFirstMessage();
	unsigned int GetMessageCount();
} // namespace MapeLog

namespace
{
	bool HasAlgoScript(C4MCNode *node)
	{
		if (!node)
			return false;
		if (node->Type() == MCN_Overlay &&
		    static_cast<C4MCOverlay *>(node)->Algorithm == static_cast<C4MCOverlay *>(node)->GetAlgo("script"))
		{
			return true;
		}
		if (node->Child0 && HasAlgoScript(node->Child0))
			return true;
		if (node->Next && HasAlgoScript(node->Next))
			return true;
		return false;
	}

	class FakeSkeletonLoader : public StdMeshSkeletonLoader
	{
	public:
		StdMeshSkeleton *GetSkeletonByDefinition(const char * /*definition*/) const override { return nullptr; }
	};

	QRgb ComputeAverageColor(const QImage &img)
	{
		QImage rgba = img.convertToFormat(QImage::Format_RGBA8888);
		const int w = rgba.width();
		const int h = rgba.height();
		if (w <= 0 || h <= 0)
			return qRgb(0, 0, 0);

		uint64_t r = 0, g = 0, b = 0, a = 0;
		for (int y = 0; y < h; ++y)
		{
			const uchar *line = rgba.constScanLine(y);
			for (int x = 0; x < w; ++x)
			{
				r += line[x * 4 + 0];
				g += line[x * 4 + 1];
				b += line[x * 4 + 2];
				a += line[x * 4 + 3];
			}
		}

		const double count = static_cast<double>(w) * static_cast<double>(h);
		return qRgba(
			static_cast<int>(r / count + 0.5),
			static_cast<int>(g / count + 0.5),
			static_cast<int>(b / count + 0.5),
			static_cast<int>(a / count + 0.5));
	}

	uint32_t QRgbToC4AvgColor(QRgb c)
	{
		return static_cast<uint32_t>(qRed(c))
			| (static_cast<uint32_t>(qGreen(c)) << 8)
			| (static_cast<uint32_t>(qBlue(c)) << 16)
			| (static_cast<uint32_t>(qAlpha(c)) << 24);
	}
} // namespace

struct MapeEngine::Impl
{
	// Destruction happens in reverse order: landscape/maps -> definitions -> mapScript -> scriptEngine -> strings.
	C4StringTable strings;
	C4AulScriptEngine scriptEngine;
	C4MapScriptHost mapScript;
	C4DefList definitions;
	C4MaterialMap materialMap;
	C4TextureMap textureMap;
	C4Landscape landscape;
};

MapeEngine::MapeEngine()
	: impl_(std::make_unique<Impl>())
{
	FixedRandom(static_cast<uint64_t>(std::time(nullptr)));
	std::lock_guard<std::mutex> lock(mutex_);
	initScriptEngineLocked();
}

MapeEngine::~MapeEngine()
{
	std::lock_guard<std::mutex> lock(mutex_);
	impl_->definitions.Clear();
	deinitScriptEngineLocked();
	impl_->textureMap.Clear();
	impl_->materialMap.Clear();
	impl_.reset();
}

void MapeEngine::initScriptEngineLocked()
{
	InitCoreFunctionMap(&impl_->scriptEngine);
	impl_->mapScript.InitFunctionMap(&impl_->scriptEngine);
}

void MapeEngine::deinitScriptEngineLocked()
{
	impl_->mapScript.Clear();
	impl_->scriptEngine.GameScript.Clear();
	impl_->scriptEngine.Clear();
}

void MapeEngine::loadMapLibraryLocked(C4Group &rootGroup)
{
	impl_->definitions.Clear();

	C4Group objects;
	if (!objects.OpenAsChild(&rootGroup, "Objects.ocd"))
		return;
	C4Group libraries;
	if (!libraries.OpenAsChild(&objects, "Libraries.ocd"))
		return;
	C4Group mapLib;
	if (!mapLib.OpenAsChild(&libraries, "Map.ocd"))
		return;

	auto *libmap = new C4Def;
	libmap->id = C4ID(std::string("Library_Map"));
	libmap->SetName(libmap->id.ToString());
	libmap->Category = C4D_StaticBack;
	FakeSkeletonLoader loader;
	if (!libmap->Load(mapLib, loader, C4D_Load_Script, nullptr, nullptr))
	{
		delete libmap;
	}
	else
	{
		impl_->definitions.Add(libmap, false);
	}
}

bool MapeEngine::loadTexturesFromGroupLocked(C4Group &group, QString *errorOut)
{
	static const QStringList suffixes = {
		QStringLiteral(".png"), QStringLiteral(".jpg"),
		QStringLiteral(".jpeg"), QStringLiteral(".bmp")
	};

	group.ResetSearch();
	std::string filenameStr;
	while (group.FindNextEntry("*", &filenameStr))
	{
		const QString entryName = QString::fromUtf8(filenameStr.c_str());
		QString matchedSuffix;
		for (const QString &suffix : suffixes)
		{
			if (entryName.endsWith(suffix, Qt::CaseInsensitive))
			{
				matchedSuffix = suffix;
				break;
			}
		}
		if (matchedSuffix.isEmpty())
			continue;

		const QString texName = entryName.left(entryName.size() - matchedSuffix.size());
		const QString key = texName.toLower();
		if (textureLookup_.contains(key))
			continue;

		StdBuf data;
		if (!group.LoadEntry(filenameStr, &data))
		{
			if (errorOut)
				*errorOut = QStringLiteral("Failed to load texture '%1': %2")
					.arg(entryName, QString::fromUtf8(group.GetError()));
			return false;
		}

		QImage img = QImage::fromData(
			reinterpret_cast<const uchar *>(data.getData()),
			static_cast<int>(data.getSize()));
		if (img.isNull())
		{
			if (errorOut)
				*errorOut = QStringLiteral("Failed to decode texture image '%1'").arg(entryName);
			return false;
		}

		QImage thumb = img.scaled(24, 24, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
		const QRgb avgColor = ComputeAverageColor(thumb);

		const QByteArray texNameBytes = texName.toUtf8();
		if (impl_->textureMap.AddTexture(texNameBytes.constData(), nullptr))
		{
			if (C4Texture *tex = impl_->textureMap.GetTexture(texNameBytes.constData()))
				tex->SetAverageColor(QRgbToC4AvgColor(avgColor));
		}

		MapeTextureEntry entry;
		entry.name = texName;
		entry.thumbnail = std::move(thumb);
		entry.averageColor = avgColor;
		textureLookup_.insert(key, textures_.size());
		textures_.push_back(std::move(entry));
	}

	return true;
}

bool MapeEngine::loadMaterials(C4Group &materialGroup, C4Group *overloadGroup, C4Group *rootGroup, QString *errorOut)
{
	std::lock_guard<std::mutex> lock(mutex_);

	impl_->materialMap.Clear();
	impl_->textureMap.Clear();
	impl_->textureMap.Init();

	materials_.clear();
	textures_.clear();
	textureLookup_.clear();
	materialsLoaded_ = false;

	bool overloadMaterials = false;
	bool overloadTextures = false;
	impl_->textureMap.LoadMap(materialGroup, "TexMap.txt", &overloadMaterials, &overloadTextures);

	impl_->materialMap.Load(materialGroup);
	if (overloadMaterials && overloadGroup)
	{
		impl_->materialMap.Load(*overloadGroup);
	}
	if (impl_->materialMap.Num == 0)
	{
		if (errorOut)
			*errorOut = QStringLiteral("No materials found in Material.ocg");
		return false;
	}

	if (!loadTexturesFromGroupLocked(materialGroup, errorOut))
		return false;

	if (overloadTextures && overloadGroup)
	{
		if (!loadTexturesFromGroupLocked(*overloadGroup, errorOut))
			return false;
	}

	// Reload TexMap.txt now that materials and textures are present so indices are assigned.
	impl_->textureMap.LoadMap(materialGroup, "TexMap.txt", &overloadMaterials, &overloadTextures);

	// Crossmap default textures without loading GPU surfaces.
	for (int i = 0; i < impl_->materialMap.Num; ++i)
	{
		C4Material *mat = &impl_->materialMap.Map[i];
		const char *overlay = mat->sTextureOverlay.c_str();
		if (!overlay || *overlay == '\0')
		{
			const int firstEntryIdx = impl_->textureMap.GetIndex(mat->Name.c_str(), nullptr, false);
			if (const C4TexMapEntry *entry = impl_->textureMap.GetEntry(firstEntryIdx))
				overlay = entry->GetTextureName();
		}
		if (overlay)
			mat->DefaultMatTex = impl_->textureMap.GetIndex(mat->Name.c_str(), overlay, true);

		MapeMaterialEntry matEntry;
		matEntry.name = QString::fromUtf8(mat->Name.c_str());
		matEntry.textureOverlay = QString::fromUtf8(mat->sTextureOverlay.c_str());
		materials_.push_back(std::move(matEntry));
	}

	if (rootGroup)
	{
		loadMapLibraryLocked(*rootGroup);
	}

	materialsLoaded_ = true;
	return true;
}

bool MapeEngine::hasMaterials() const
{
	std::lock_guard<std::mutex> lock(mutex_);
	return materialsLoaded_;
}

QRgb MapeEngine::resolvePaletteColorLocked(unsigned int matnum) const
{
	if (matnum == 0)
		return qRgb(100, 100, 255); // Sky

	const C4TexMapEntry *entry = impl_->textureMap.GetEntry(matnum);
	if (!entry)
		return qRgb(100, 100, 255);

	QString texName = QString::fromUtf8(entry->GetTextureName() ? entry->GetTextureName() : "");
	if (!texName.isEmpty())
	{
		// For animated textures (separated by '-'), use the first texture.
		const int dash = texName.indexOf(QLatin1Char('-'));
		if (dash >= 0)
			texName = texName.left(dash);

		if (!textureLookup_.contains(texName.toLower()))
		{
			const char *matName = entry->GetMaterialName();
			const int matIdx = matName ? impl_->materialMap.Get(matName) : MNone;
			if (matIdx == MNone)
				return qRgb(100, 100, 255);
			texName = QString::fromUtf8(impl_->materialMap.Map[matIdx].sTextureOverlay.c_str());
		}
	}

	const auto it = textureLookup_.constFind(texName.toLower());
	if (it != textureLookup_.constEnd())
		return textures_[it.value()].averageColor;

	if (!texName.isEmpty())
	{
		const QByteArray bytes = texName.toUtf8();
		if (C4Texture *tex = impl_->textureMap.GetTexture(bytes.constData()))
		{
			const uint32_t c = tex->GetAverageColor();
			return qRgb(c & 0xff, (c >> 8) & 0xff, (c >> 16) & 0xff);
		}
	}

	return qRgb(100, 100, 255);
}

MapeRenderResult MapeEngine::renderMap(const MapeRenderRequest &request)
{
	MapeRenderResult result;
	QElapsedTimer timer;
	timer.start();

	std::lock_guard<std::mutex> lock(mutex_);
	if (!materialsLoaded_)
	{
		result.error = QStringLiteral("Material.ocg is not loaded");
		return result;
	}

	if (request.fixedSeed)
		FixedRandom(request.seed);

	const QByteArray filenameBytes = request.filename.toUtf8();
	const QByteArray sourceBytes = request.source.toUtf8();

	unsigned int outWidth = 0;
	unsigned int outHeight = 0;
	unsigned int inRowstride = 0;
	std::unique_ptr<uint8_t[]> mapData;

	try
	{
		C4SLandscape landscape;
		landscape.Default();
		landscape.MapWdt.Set(request.width, 0, request.width, request.width);
		landscape.MapHgt.Set(request.height, 0, request.height, request.height);
		landscape.MapPlayerExtend = 0;

		if (request.type == MapeMapType::MapC)
		{
			deinitScriptEngineLocked();
			initScriptEngineLocked();

			MapeLog::Clear();
			impl_->mapScript.LoadData(filenameBytes.constData(), sourceBytes.constData(), nullptr);
			impl_->scriptEngine.GameScript.LoadData("Script.c", "", nullptr);

			if (const char *parseErr = MapeLog::GetFirstMessage())
				throw std::runtime_error(parseErr);

			MapeLog::Clear();
			impl_->scriptEngine.Link(&impl_->definitions);
			if (MapeLog::GetMessageCount() > 1)
				throw std::runtime_error(MapeLog::GetFirstMessage());

			MapeLog::Clear();
			std::unique_ptr<CSurface8> outFg, outBg;
			const bool ok = impl_->mapScript.InitializeMap(
				&landscape,
				&impl_->textureMap,
				&impl_->materialMap,
				1,
				&outFg,
				&outBg);

			if (const char *runtimeErr = MapeLog::GetFirstMessage())
				throw std::runtime_error(runtimeErr);

			if (!ok || !outFg)
				throw std::runtime_error("No InitializeMap() function present in the script, or it returns false");

			outWidth = static_cast<unsigned int>(outFg->Wdt);
			outHeight = static_cast<unsigned int>(outFg->Hgt);
			inRowstride = static_cast<unsigned int>(outFg->Pitch);
			mapData = std::move(outFg->Bits);
			outFg->ReleaseBuffer();
		}
		else if (request.type == MapeMapType::LandscapeTxt)
		{
			C4MapCreatorS2 mapgen(&landscape, &impl_->textureMap, &impl_->materialMap, 1);
			C4MCParser parser(&mapgen);
			parser.ParseMemFile(sourceBytes.constData(), filenameBytes.constData());

			C4MCMap *map = mapgen.GetMap(nullptr);
			if (!map)
				throw std::runtime_error("No map definition in source file");

			if (HasAlgoScript(map))
			{
				deinitScriptEngineLocked();
				initScriptEngineLocked();

				if (request.scriptPath.isEmpty())
					throw std::runtime_error("For algo=script overlays to work, save the file first at the location of the Script.c file");

				QFileInfo scriptInfo(request.scriptPath);
				const QByteArray dirBytes = scriptInfo.absolutePath().toUtf8();
				const QByteArray baseBytes = scriptInfo.fileName().toUtf8();

				C4Group fileGroup;
				if (!fileGroup.Open(dirBytes.constData()))
					throw std::runtime_error(FormatString("Failed to open directory '%s': %s", dirBytes.constData(), fileGroup.GetError()));

				fileGroup.ResetSearch();
				if (!fileGroup.FindNextEntry(baseBytes.constData()))
					throw std::runtime_error(FormatString("Failed to load '%s': No such file", request.scriptPath.toUtf8().constData()));

				MapeLog::Clear();
				impl_->scriptEngine.GameScript.Load(fileGroup, baseBytes.constData(), nullptr, nullptr);
				if (const char *parseErr = MapeLog::GetFirstMessage())
					throw std::runtime_error(parseErr);

				MapeLog::Clear();
				impl_->scriptEngine.Link(&impl_->definitions);
				if (MapeLog::GetMessageCount() > 1)
					throw std::runtime_error(MapeLog::GetFirstMessage());
			}

			MapeLog::Clear();
			int32_t rawWidth = 0, rawHeight = 0;
			uint8_t *rawBuf = mapgen.RenderBuf(nullptr, rawWidth, rawHeight);
			mapData.reset(rawBuf);

			if (const char *runtimeErr = MapeLog::GetFirstMessage())
				throw std::runtime_error(runtimeErr);

			if (!mapData || rawWidth <= 0 || rawHeight <= 0 || map->Wdt <= 0)
				throw std::runtime_error("Failed to render map");

			outWidth = static_cast<unsigned int>(std::min<int32_t>(map->Wdt, rawWidth));
			outHeight = static_cast<unsigned int>(rawHeight);
			inRowstride = static_cast<unsigned int>(rawWidth);
		}
		else
		{
			throw std::runtime_error("Unknown map type");
		}
	}
	catch (const C4MCParserErr &err)
	{
		result.error = QString::fromUtf8(err.Msg.c_str());
		return result;
	}
	catch (const std::exception &ex)
	{
		result.error = QString::fromUtf8(ex.what());
		return result;
	}

	QImage img(static_cast<int>(outWidth), static_cast<int>(outHeight), QImage::Format_RGB888);
	bool colorLoaded[256] = {};
	QRgb palette[256] = {};

	const uint8_t *src = mapData.get();
	for (unsigned int y = 0; y < outHeight; ++y)
	{
		uchar *dst = img.scanLine(static_cast<int>(y));
		const uint8_t *srcRow = src + static_cast<size_t>(y) * inRowstride;
		for (unsigned int x = 0; x < outWidth; ++x)
		{
			const unsigned int matnum = srcRow[x];
			if (!colorLoaded[matnum])
			{
				palette[matnum] = resolvePaletteColorLocked(matnum);
				colorLoaded[matnum] = true;
			}
			const QRgb c = palette[matnum];
			dst[x * 3 + 0] = static_cast<uchar>(qRed(c));
			dst[x * 3 + 1] = static_cast<uchar>(qGreen(c));
			dst[x * 3 + 2] = static_cast<uchar>(qBlue(c));
		}
	}

	const int zoomWidth = static_cast<int>(std::lround(outWidth * request.zoom));
	const int zoomHeight = static_cast<int>(std::lround(outHeight * request.zoom));
	if (zoomWidth > 0 && zoomHeight > 0 &&
	    (zoomWidth != static_cast<int>(outWidth) || zoomHeight != static_cast<int>(outHeight)))
	{
		img = img.scaled(zoomWidth, zoomHeight, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
	}

	result.image = std::move(img);
	result.elapsedSeconds = static_cast<double>(timer.nsecsElapsed()) / 1e9;
	return result;
}

QString MapeEngine::engineVersion()
{
	return QStringLiteral(C4VERSION);
}
