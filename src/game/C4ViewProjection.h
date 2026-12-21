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

#ifndef INC_C4ViewProjection
#define INC_C4ViewProjection

#include <memory>

class C4Object;
class C4Viewport;
class C4TargetFacet;
class C4Shader;
class C4ShaderCall;

// Coordinates are in landscape pixels and viewport-local display pixels.
// Configure once per frame. Picking uses the exact same snapshot as drawing.
class C4ViewProjection
{
public:
	static std::unique_ptr<C4ViewProjection> Create();
	C4ViewProjection();
	virtual ~C4ViewProjection();
	bool Draw(C4Viewport &viewport, C4TargetFacet &output);
	static bool IsFlatBackground(const C4Object &object);
	bool QueueFlatObject(C4Object &object, int player);
	bool Active() const { return active; }
	// A projection may allow zooming out further to fit the whole world.
	// Explicit scenario/player limits always take precedence.
	virtual float DefaultMinZoom(float limit, int width, int height) const { return limit; }
	virtual void WindowToGame(float x, float y, float &gameX, float &gameY) const = 0;
	virtual void GameToWindow(float x, float y, float &windowX, float &windowY) const = 0;

protected:
	// Choose a rectangular world region and its desired sampling scale.
	virtual void Configure(const C4TargetFacet &output, C4TargetFacet &source) = 0;
#ifndef USE_CONSOLE
	// Clockwise degrees about the viewport centre, independent of camera height.
	virtual float BackgroundRotation() const { return 0; }
	virtual void DrawBackground(C4TargetFacet &output) const = 0;
	// The shared pass supplies a fullscreen triangle, the world texture
	// (uniform 0) and viewport-local coordinates in the range [0,1].
	virtual bool InitShader(C4Shader &shader) = 0;
	virtual void Bind(C4ShaderCall &call, const C4TargetFacet &source) const = 0;
#endif

private:
	void DrawBackgroundObject(C4TargetFacet &output, C4Object &obj, int player, bool topFace) const;
	void DrawIndicators(C4Viewport &viewport, C4TargetFacet &output);
	struct Renderer;
	std::unique_ptr<Renderer> renderer;
	bool active{false};
};

#endif
