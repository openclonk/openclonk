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

#ifndef INC_MAPE_ENGINE_H
#define INC_MAPE_ENGINE_H

#include <QColor>
#include <QHash>
#include <QImage>
#include <QString>
#include <QVector>

#include <memory>
#include <mutex>

class C4Group;

enum class MapeMapType
{
	None,
	LandscapeTxt,
	MapC
};

struct MapeMaterialEntry
{
	QString name;
	QString textureOverlay;
};

struct MapeTextureEntry
{
	QString name;
	QImage thumbnail;
	QRgb averageColor = qRgb(0, 0, 0);
};

struct MapeRenderRequest
{
	QString filename;
	QString source;
	MapeMapType type = MapeMapType::MapC;
	QString scriptPath;
	unsigned int width = 200;
	unsigned int height = 100;
	double zoom = 1.0;
	bool fixedSeed = false;
	unsigned int seed = 0;
};

struct MapeRenderResult
{
	QImage image;
	QString error;
	double elapsedSeconds = 0.0;
};

class MapeEngine
{
public:
	MapeEngine();
	~MapeEngine();

	MapeEngine(const MapeEngine &) = delete;
	MapeEngine &operator=(const MapeEngine &) = delete;

	bool loadMaterials(C4Group &materialGroup, C4Group *overloadGroup, C4Group *rootGroup, QString *errorOut);
	bool hasMaterials() const;

	const QVector<MapeMaterialEntry> &materials() const { return materials_; }
	const QVector<MapeTextureEntry> &textures() const { return textures_; }

	MapeRenderResult renderMap(const MapeRenderRequest &request);

	static QString engineVersion();

private:
	void initScriptEngineLocked();
	void deinitScriptEngineLocked();
	void loadMapLibraryLocked(C4Group &rootGroup);
	bool loadTexturesFromGroupLocked(C4Group &group, QString *errorOut);
	QRgb resolvePaletteColorLocked(unsigned int matnum) const;

	struct Impl;
	std::unique_ptr<Impl> impl_;
	mutable std::mutex mutex_;
	bool materialsLoaded_ = false;
	QVector<MapeMaterialEntry> materials_;
	QVector<MapeTextureEntry> textures_;
	QHash<QString, int> textureLookup_;
};

#endif // INC_MAPE_ENGINE_H
