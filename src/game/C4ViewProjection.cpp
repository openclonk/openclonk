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

#include "C4Include.h"
#include "game/C4ViewProjection.h"

#include "game/C4Application.h"
#include "game/C4Game.h"
#include "game/C4Planet.h"
#include "game/C4Viewport.h"
#include "object/C4Object.h"
#include "object/C4Def.h"
#include "script/C4ValueArray.h"
#include "graphics/C4Surface.h"
#include "graphics/C4GraphicsResource.h"
#include "graphics/C4DrawGL.h"

#include <vector>

std::unique_ptr<C4ViewProjection> C4ViewProjection::Create()
{
#ifndef USE_CONSOLE
	if (C4Game::Active().C4S.Landscape.Planet) return std::make_unique<C4Planet>();
#endif
	return nullptr;
}

struct C4ViewProjection::Renderer
{
#ifndef USE_CONSOLE
	// C4Draw needs a render target with the dimensions of the current FBO.
	struct Target : C4Surface
	{
		bool Reserve(int width, int height)
		{
			if (texture && Wdt >= width && Hgt >= height) return true;
			// Grow in blocks, not on every frame of a zoom or camera movement.
			const int limit = C4Application::Instance().pDraw->MaxTexSize;
			// Do not retain the maximum of each dimension independently:
			// a thin strip and a tall crop can otherwise exceed the area budget.
			width = std::min(limit, (width + 127) & ~127);
			height = std::min(limit, (height + 127) & ~127);
			if (!Create(width, height, C4SF_Unlocked)) return false;
			fPrimary = true;
			return true;
		}
	} target;
	std::vector<C4Object *> backgrounds, indicators;
	C4Shader shader;
	unsigned int vao{};
	GLuint depth{};
	int depthWidth{}, depthHeight{};

	~Renderer()
	{
		if (auto *gl = C4Application::Instance().pGL)
		{
			if (vao) gl->FreeVAOID(vao);
			if (depth && gl->DeviceReady()) glDeleteRenderbuffers(1, &depth);
		}
	}

	bool BindTarget(int w, int h)
	{
		const GLuint fbo = C4Application::Instance().pGL->GetProjectionFramebuffer();
		if (!fbo || !target.Reserve(w, h)) return false;
		glBindFramebuffer(GL_FRAMEBUFFER, fbo);
		if (!depth) glGenRenderbuffers(1, &depth);
		if (depthWidth != target.Wdt || depthHeight != target.Hgt)
		{
			glBindRenderbuffer(GL_RENDERBUFFER, depth);
			glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, target.Wdt, target.Hgt);
			glBindRenderbuffer(GL_RENDERBUFFER, 0);
			depthWidth = target.Wdt;
			depthHeight = target.Hgt;
		}
		glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, target.texture->texName, 0);
		glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, depth);
		return glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
	}
#endif
};

C4ViewProjection::C4ViewProjection() = default;
C4ViewProjection::~C4ViewProjection() = default;

bool C4ViewProjection::IsFlatBackground(const C4Object &obj)
{
	// Grass and clouds use Background for draw order but still follow the terrain.
	constexpr auto flags = C4D_Background | C4D_Parallax;
	return (obj.Category & flags) == flags;
}

// Collect flat layers in plane order before enumerating wrapped copies.
bool C4ViewProjection::QueueFlatObject(C4Object &obj, int player)
{
#ifndef USE_CONSOLE
	if (!obj.Status || !obj.Def) return false;
	if (IsFlatBackground(obj))
	{
		if (!obj.Contained) renderer->backgrounds.push_back(&obj);
		return true;
	}
	// Direction indicators must stay straight on top of the projection.
	if (!obj.Def->Rotateable) return false;
	const auto *target = obj.GetPropertyArray(P_VisualTarget);
	if (!target || target->GetSize() < 2 || !obj.GetAction()) return false;
	if (!obj.Contained && obj.IsVisible(player, false)) renderer->indicators.push_back(&obj);
	return true;
#else
	return false;
#endif
}

void C4ViewProjection::DrawBackgroundObject(C4TargetFacet &output, C4Object &obj, int player, bool topFace) const
{
#ifndef USE_CONSOLE
	if (topFace && !obj.TopFace.Surface && !(obj.OCF & OCF_Construct)) return;
	const float width = std::round(output.Wdt * output.Zoom), height = std::round(output.Hgt * output.Zoom);
	const float x = obj.GetRenderX(), y = obj.GetRenderY();
	int px, py;
	obj.GetParallaxity(&px, &py);

	// Draw exactly one rigid object. The two endpoints are an authored
	// screen pixel on the star layer and the projected landscape anchor.
	const float angle = BackgroundRotation();
	C4BltTransform rotation;
	rotation.SetRotate(angle, width * .5f, height * .5f);
	float sx = x < 0 ? x + width : x, sy = y < 0 ? y + height : y;
	rotation.TransformPoint(sx, sy);
	float zoom = 1;
	if (px || py)
	{
		float wx, wy;
		GameToWindow(x, y, wx, wy);
		// Same reciprocal zoom as GetDrawPosition. In a flat view this
		// blend reduces to zoom * (position - parallax * camera).
		const float p = px * .01f, q = py * .01f;
		const auto scale = [&](float factor) { return 1 / (1 - factor + factor / output.Zoom); };
		zoom = scale(p); // As in flat views, the horizontal factor controls object size.
		const float vertical = scale(q);
		if (!(zoom > 0 && zoom <= 100 && vertical > 0 && vertical <= 100)) return;
		sx += (wx - sx) * (p * zoom / output.Zoom);
		sy += (wy - sy) * (q * vertical / output.Zoom);
	}

	// Centre a unit-zoom facet on the object so ordinary world clipping and
	// wrapping do not discard it before the final screen-space transform.
	C4TargetFacet local;
	local.Set(output.Surface, 0, 0, width, height, x - width * .5f, y - height * .5f, 1, 0, 0);
	float ox, oy, localZoom;
	if (!obj.GetDrawPosition(local, ox, oy, localZoom)) return;
	using Matrix = StdProjectionMatrix;
	const auto transform = Matrix::Translate(output.X + sx, output.Y + sy, 0)
	                     * Matrix::Rotate(angle * (float(M_PI) / 180.f), 0, 0, 1)
	                     * Matrix::Scale(zoom, zoom, 1) * Matrix::Translate(-ox, -oy, 0);
	CStdGL::ScopedProjection scope(*C4Application::Instance().pGL, transform);
	if (topFace) obj.DrawTopFace(local, player);
	else obj.Draw(local, player);
#endif
}

void C4ViewProjection::DrawIndicators(C4Viewport &viewport, C4TargetFacet &output)
{
#ifndef USE_CONSOLE
	for (auto *obj : renderer->indicators)
	{
		const auto *target = obj->GetPropertyArray(P_VisualTarget);
		const float tx = target->GetItem(0).getInt(), ty = target->GetItem(1).getInt();
		const C4Object *anchor = obj->Action.Target;
		float x, y, angle, distance;
		if (target->GetSize() >= 3)
		{
			// Tutorial markers are placed a specified distance behind the target.
			if (anchor) GameToWindow(anchor->GetRenderX(), anchor->GetRenderY(), x, y);
			else GameToWindow(tx, ty, x, y);
			angle = obj->GetRenderR();
			distance = -float(target->GetItem(2).getInt());
		}
		else
		{
			// Attached pointers pivot around the actor, including in vehicles.
			if (!anchor) continue;
			const float ax = anchor->GetRenderX(), ay = anchor->GetRenderY();
			GameToWindow(ax, ay, x, y);
			angle = viewport.VisualAngle(ax, ay, tx, ty);
			distance = obj->Def->Shape.VtxNum ? obj->Def->Shape.VtxY(0) : 0;
		}
		const float radians = angle * (float(M_PI) / 180.f);
		x = output.X + x / output.Zoom + distance * std::sin(radians);
		y = output.Y + y / output.Zoom - distance * std::cos(radians);
		auto uniforms = C4Application::Instance().pDraw->scriptUniform.Push(obj);
		obj->PrepareDrawing();
		if (obj->GetGraphics()->Type == C4DefGraphics::TYPE_Mesh)
			obj->DrawFace(output, x, y, 0, obj->Action.DrawDir);
		else if (obj->Action.Facet.Surface)
			obj->DrawActionFace(output, x, y, angle);
		obj->FinishedDrawing();
	}
	renderer->indicators.clear();
#endif
}

bool C4ViewProjection::Draw(C4Viewport &viewport, C4TargetFacet &output)
{
#ifndef USE_CONSOLE
	auto &app = C4Application::Instance();
	auto &draw = *app.pDraw;
	if (!renderer)
	{
		renderer = std::make_unique<Renderer>();
		renderer->shader.AddVertexSlice(-1, "out vec2 viewUV;");
		renderer->shader.AddVertexSlice(C4Shader_Vertex_PositionPos, R"(
			vec2 p = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2);
			gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
			viewUV = vec2(p.x, 1.0 - p.y);
		)");
		// Viewports may be created after the loading screen closed Graphics.ocg.
		auto &resources = app.GraphicsResource;
		const bool reopen = !resources.Files.HasGroupWithID(1);
		if (reopen)
		{
			resources.RegisterGlobalGraphics();
			resources.RegisterMainGroups();
		}
		const bool ready = InitShader(renderer->shader);
		if (reopen) resources.CloseFiles();
		if (!ready)
		{
			Log("WARNING: Could not load viewport projection shader");
			return false;
		}
		renderer->vao = app.pGL->GenVAOID();
	}
	if (!renderer->vao || output.Zoom <= 0 || output.Wdt <= 0 || output.Hgt <= 0)
		return active = false;

	C4TargetFacet source;
	Configure(output, source);
	// Bound both GPU storage and fill rate, even near a projection singularity.
	const float area = output.Wdt * output.Hgt * output.Zoom * output.Zoom;
	source.Zoom = std::min({source.Zoom, (draw.MaxTexSize - 2) / std::max(source.Wdt, source.Hgt),
	                        std::sqrt(3 * area / (source.Wdt * source.Hgt))});
	const int w = static_cast<int>(std::ceil(source.Wdt * source.Zoom));
	const int h = static_cast<int>(std::ceil(source.Hgt * source.Zoom));
	source.Wdt = w / source.Zoom;
	source.Hgt = h / source.Zoom;
	source.Surface = &renderer->target;

	GLint previous;
	glGetIntegerv(GL_FRAMEBUFFER_BINDING, &previous);
	if (!renderer->BindTarget(w, h) || !draw.PrepareRendering(source.Surface))
	{
		glBindFramebuffer(GL_FRAMEBUFFER, previous);
		app.pGL->FreeVAOID(renderer->vao);
		renderer->vao = 0;
		Log("WARNING: Could not bind viewport projection target");
		return active = false;
	}
	draw.SetZoom(0, 0, source.Zoom);
	draw.SetPrimaryClipper(0, 0, w - 1, h - 1);
	draw.FillBG(0);
	viewport.DrawWorld(source, true, this);

	// The FBO belongs to the context, the attachments to this viewport.
	glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, 0, 0);
	glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, 0);
	glBindFramebuffer(GL_FRAMEBUFFER, previous);
	draw.PrepareRendering(output.Surface);
	draw.SetZoom(output.X, output.Y, output.Zoom);
	draw.SetPrimaryClipper(viewport.DrawX, viewport.DrawY, viewport.DrawX + viewport.ViewWdt - 1,
	                       viewport.DrawY + viewport.ViewHgt - 1);

	// Background objects belong to the flat output, behind the transparent world.
	DrawBackground(output);
	for (bool topFace : {false, true})
		for (auto *obj : renderer->backgrounds)
			DrawBackgroundObject(output, *obj, viewport.GetPlayer(), topFace);
	renderer->backgrounds.clear();

	C4ShaderCall call(&renderer->shader);
	call.Start();
	call.AllocTexUnit(0);
	glBindTexture(GL_TEXTURE_2D, renderer->target.texture->texName);
	Bind(call, source);
	GLuint vao;
	app.pGL->GetVAO(renderer->vao, vao);
	glBindVertexArray(vao);
	// The offscreen scene already contains premultiplied RGB.
	glEnable(GL_BLEND);
	glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
	glDrawArrays(GL_TRIANGLES, 0, 3);
	C4GLBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	glBindVertexArray(0);
	call.Finish();
	active = true;
	DrawIndicators(viewport, output);
	return true;
#else
	return false;
#endif
}
