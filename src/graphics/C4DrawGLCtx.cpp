/*
 * OpenClonk, http://www.openclonk.org
 *
 * Copyright (c) 2001-2009, RedWolf Design GmbH, http://www.clonk.de/
 * Copyright (c) 2009-2016, The OpenClonk Team and contributors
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

/* OpenGL implementation of NewGfx, the context */

#include "C4Include.h"
#include "config/C4Config.h"
#include "C4ForbidLibraryCompilation.h"
#include "graphics/C4DrawGL.h"

#include "game/C4Application.h"
#include "platform/C4App.h"
#include "platform/C4Window.h"

#ifndef USE_CONSOLE
#include <SDL3/SDL.h>

#ifndef OC_PLATFORM_WEB
static const int REQUESTED_GL_CTX_MAJOR = 3;
static const int REQUESTED_GL_CTX_MINOR = 2;
#endif

std::list<CStdGLCtx*> CStdGLCtx::contexts;

void CStdGLCtx::SelectCommon()
{
	C4Application::Instance().pGL->pCurrCtx = this;
	// set some default states
	glDisable(GL_DEPTH_TEST);
	glDepthFunc(GL_LESS);
	glDisable(GL_CULL_FACE);
	glEnable(GL_BLEND);
	CurrentProgram = 0;
	glUseProgram(0);
	// Delete pending VAOs
	std::vector<GLuint> toBeDeleted;
	if (!VAOsToBeDeleted.empty())
	{
		for (unsigned int i : VAOsToBeDeleted)
		{
			if (i < hVAOs.size() && hVAOs[i] != 0)
			{
				toBeDeleted.push_back(hVAOs[i]);
				hVAOs[i] = 0;
			}
		}

		glDeleteVertexArrays(toBeDeleted.size(), &toBeDeleted[0]);
		VAOsToBeDeleted.clear();
	}
}

void CStdGLCtx::DeleteFramebuffers()
{
	auto *const gl = C4Application::Instance().pGL;
	if (gl && gl->pCurrCtx == this)
	{
		if (FoWFrameBufDraw) glDeleteFramebuffers(1, &FoWFrameBufDraw);
		if (FoWFrameBufRead) glDeleteFramebuffers(1, &FoWFrameBufRead);
		if (ProjectionFrameBuf) glDeleteFramebuffers(1, &ProjectionFrameBuf);
	}
	FoWFrameBufDraw = 0;
	FoWFrameBufRead = 0;
	ProjectionFrameBuf = 0;
}

void CStdGLCtx::UseProgram(GLuint prog)
{
	if (CurrentProgram != prog)
	{
		glUseProgram(prog);
		CurrentProgram = prog;
	}
}

void CStdGLCtx::InvalidateProgram(GLuint prog)
{
	if (CurrentProgram == prog && prog != 0)
	{
		glUseProgram(0);
		CurrentProgram = 0;
	}
}

CStdGLCtx::CStdGLCtx(): pWindow(0), this_context(contexts.end()) { ctx = nullptr; }

void CStdGLCtx::Clear(bool multisample_change)
{
	DeleteFramebuffers();
	Deselect();
	DepthSliceCount = 0;
	DepthSliceIndex = 0;
	DepthBufferNeedsClear = true;
	if (ctx) SDL_GL_DestroyContext(static_cast<SDL_GLContext>(ctx));
	ctx = 0;
	pWindow = 0;

	if (this_context != contexts.end())
	{
		contexts.erase(this_context);
		this_context = contexts.end();
	}
}

bool CStdGLCtx::Init(C4Window * pWindow, C4AbstractApp *)
{
	// safety
	if (!C4Application::Instance().pGL) return false;
	// store window
	this->pWindow = pWindow;
#ifdef OC_PLATFORM_WEB
	if (!SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES) ||
	    !SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3) ||
	    !SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0) ||
	    !SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, 0))
		return C4Application::Instance().pGL->Error(FormatString("SDL_GL_SetAttribute: %s", SDL_GetError()).c_str());
	C4Application::Instance().pGL->Workarounds.ForceSoftwareTransform = true;
#endif
	// Share textures, buffers, and shaders with the main GL context for secondary windows (e.g. editor viewports)
	auto *const gl = C4Application::Instance().pGL;
	const bool share_with_main = gl->pMainCtx && gl->pMainCtx != this && gl->pMainCtx->ctx && gl->pMainCtx->pWindow && gl->pMainCtx->pWindow->window;
	if (share_with_main)
	{
		if (!SDL_GL_MakeCurrent(gl->pMainCtx->pWindow->window, static_cast<SDL_GLContext>(gl->pMainCtx->ctx)))
			return gl->Error(FormatString("SDL_GL_MakeCurrent (share): %s", SDL_GetError()).c_str());
		gl->pCurrCtx = nullptr;
		SDL_GL_SetAttribute(SDL_GL_SHARE_WITH_CURRENT_CONTEXT, 1);
	}
	else
	{
		SDL_GL_SetAttribute(SDL_GL_SHARE_WITH_CURRENT_CONTEXT, 0);
	}
	ctx = SDL_GL_CreateContext(pWindow->window);
#ifndef OC_PLATFORM_WEB
	if (!ctx)
	{
		int profile_mask = 0;
		SDL_GL_GetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, &profile_mask);
		if (profile_mask != SDL_GL_CONTEXT_PROFILE_ES)
		{
			LogSilentF("  gl: OpenGL %d.%d not available; trying OpenGL ES 3.0 context.", REQUESTED_GL_CTX_MAJOR, REQUESTED_GL_CTX_MINOR);
			SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
			SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
			SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
			SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, 0);
			ctx = SDL_GL_CreateContext(pWindow->window);
		}
	}
	if (!ctx)
	{
		LogSilentF("  gl: OpenGL ES 3.0 not available; falling back to OpenGL 3.1 emergency context.");
		SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
		SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
		SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
		C4Application::Instance().pGL->Workarounds.ForceSoftwareTransform = true;
		ctx = SDL_GL_CreateContext(pWindow->window);
	}
#endif
	if (share_with_main)
		SDL_GL_SetAttribute(SDL_GL_SHARE_WITH_CURRENT_CONTEXT, 0);
	if (!ctx)
	{
		return C4Application::Instance().pGL->Error(FormatString("SDL_GL_CreateContext: %s", SDL_GetError()).c_str());
	}
	// No luck at all?
	if (!Select(true)) return false;

	// Configure vertical sync (disabled in --unthrottled mode so benchmarks are not throttled)
	const int swap_interval = (!C4Application::Instance().Unthrottled && C4Config::Active().Graphics.VSync) ? 1 : 0;
	if (swap_interval != 0)
	{
		C4Application::Instance().pGL->VSyncActive = SDL_GL_SetSwapInterval(swap_interval);
		if (!C4Application::Instance().pGL->VSyncActive)
			SDL_GL_SetSwapInterval(0);
	}
	else
	{
		SDL_GL_SetSwapInterval(0);
		C4Application::Instance().pGL->VSyncActive = false;
	}

	this_context = contexts.insert(contexts.end(), this);
	return true;
}

bool CStdGLCtx::Select(bool verbose)
{
	if (!SDL_GL_MakeCurrent(pWindow->window, static_cast<SDL_GLContext>(ctx)))
		return C4Application::Instance().pGL->Error(FormatString("SDL_GL_MakeCurrent: %s", SDL_GetError()).c_str());
	SelectCommon();
	// update clipper - might have been done by UpdateSize
	// however, the wrong size might have been assumed
	if (!C4Application::Instance().pGL->UpdateClipper())
	{
		if (verbose) C4Application::Instance().pGL->Error("  gl: UpdateClipper failed");
		return false;
	}
	// success
	return true;
}

void CStdGLCtx::Deselect()
{
	if (C4Application::Instance().pGL && C4Application::Instance().pGL->pCurrCtx == this)
	{
		if (CurrentProgram != 0)
		{
			glUseProgram(0);
			CurrentProgram = 0;
		}
		C4Application::Instance().pGL->pCurrCtx = 0;
		C4Application::Instance().pGL->RenderTarget = 0;
	}
}

bool CStdGLCtx::PageFlip()
{
	if (CurrentProgram != 0)
	{
		glUseProgram(0);
		CurrentProgram = 0;
	}
	// flush GL buffer
	glFlush();
	if (!pWindow) return false;
	SDL_GL_SwapWindow(pWindow->window);
	DepthBufferNeedsClear = true;
	DepthSliceIndex = 0;
	C4Shader::UpdateFrameTime();
	return true;
}

#ifdef WITH_QT_EDITOR
#include <QOpenGLWidget>
#include <QOpenGLContext>
#include <QOffscreenSurface>

CStdGLCtxQt::CStdGLCtxQt() = default;

CStdGLCtxQt::~CStdGLCtxQt() { Clear(); }

void CStdGLCtxQt::Clear(bool multisample_change)
{
	DeleteFramebuffers();
	Deselect();
	// Only delete a context we created ourselves; a Qt GL widget's context belongs
	// to the widget.
	context = nullptr;
	owned_context.reset();
	surface.reset();
	// Forget the window and unregister from the context list
	CStdGLCtx::Clear(multisample_change);
}

bool CStdGLCtxQt::Init(C4Window *window, C4AbstractApp *app)
{
	if (!C4Application::Instance().pGL) return false;
	pWindow = window;

	if (!pWindow->glwidget)
	{
		surface = std::make_unique<QOffscreenSurface>();
		surface->create();
		owned_context = std::make_unique<QOpenGLContext>();
		context = owned_context.get();
		QOpenGLContext* share_context = QOpenGLContext::globalShareContext();
		if (share_context) context->setShareContext(share_context);
		if (!context->create())
			return false;

		if (!Select(true)) return false;
	}
	else
	{
		// The Qt GL widget has its own context
		context = pWindow->glwidget->context();
	}

	this_context = contexts.insert(contexts.end(), this);
	return true;
}

bool CStdGLCtxQt::Select(bool verbose)
{
	if (!pWindow) return false;
	if (owned_context)
	{
		if (!owned_context->makeCurrent(surface.get()))
			return false;
	}
	else
	{
		// done automatically
		/* pWindow->glwidget->makeCurrent(); */
	}
	SelectCommon();
	// update clipper - might have been done by UpdateSize
	// however, the wrong size might have been assumed
	if (!C4Application::Instance().pGL->UpdateClipper())
	{
		if (verbose) C4Application::Instance().pGL->Error("  gl: UpdateClipper failed");
		return false;
	}
	// success
	return true;
}

void CStdGLCtxQt::Deselect()
{
	if (C4Application::Instance().pGL && C4Application::Instance().pGL->pCurrCtx == this && CurrentProgram != 0)
	{
		glUseProgram(0);
		CurrentProgram = 0;
	}
	if (owned_context)
		owned_context->doneCurrent();
	else
	{
		// done automatically
		/* pWindow->glwidget->doneCurrent(); */
	}
	if (C4Application::Instance().pGL && C4Application::Instance().pGL->pCurrCtx == this)
	{
		C4Application::Instance().pGL->pCurrCtx = nullptr;
		C4Application::Instance().pGL->RenderTarget = nullptr;
	}
}

bool CStdGLCtxQt::PageFlip()
{
	if (CurrentProgram != 0)
	{
		glUseProgram(0);
		CurrentProgram = 0;
	}
	// flush GL buffer
	glFlush();
	if (!pWindow) return false;
	if (!pWindow->glwidget)
		return false;
	DepthBufferNeedsClear = true;
	DepthSliceIndex = 0;
	C4Shader::UpdateFrameTime();
	return true;
}

#endif

#endif // USE_CONSOLE
