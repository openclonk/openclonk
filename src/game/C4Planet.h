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

#ifndef INC_C4Planet
#define INC_C4Planet

#include "game/C4ViewProjection.h"
#include "game/C4PlanetGeometry.h"

class C4Planet final : public C4ViewProjection
{
public:
	float DefaultMinZoom(float limit, int width, int height) const override;
	void WindowToGame(float x, float y, float &gameX, float &gameY) const override;
	void GameToWindow(float x, float y, float &windowX, float &windowY) const override;

private:
	void Configure(const C4TargetFacet &output, C4TargetFacet &source) override;
#ifndef USE_CONSOLE
	float BackgroundRotation() const override;
	void DrawBackground(C4TargetFacet &output) const override;
	bool InitShader(C4Shader &shader) override;
	void Bind(C4ShaderCall &call, const C4TargetFacet &source) const override;
	std::unique_ptr<class C4Surface> stars;
#endif
	C4PlanetGeometry geometry;
	float longitude{};
	float surfaceY{-1};
};

#endif
