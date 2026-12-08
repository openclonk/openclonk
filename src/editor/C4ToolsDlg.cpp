/*
 * OpenClonk, http://www.openclonk.org
 *
 * Copyright (c) 1998-2000, Matthes Bender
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

/* Drawing tools dialog for landscape editing in console mode */

#include "C4Include.h"
#include "game/C4Application.h"
#include "game/C4Game.h"
#include "c4group/C4Language.h"
#include "editor/C4ToolsDlg.h"

#include "control/C4GameControl.h"
#include "editor/C4Console.h"
#include "landscape/C4Texture.h"
#include "landscape/C4Landscape.h"

C4ToolsDlg::C4ToolsDlg()
{
	Default();
}

C4ToolsDlg::~C4ToolsDlg()
{
	Clear();
}

void C4ToolsDlg::Clear()
{
	C4Application::Instance().Console.ToolsDlgClose();
	Active = false;
}

void C4ToolsDlg::Default()
{
	Active = false;
	Tool = SelectedTool = C4TLS_Brush;
	Grade = C4TLS_GradeDefault;
	ModeIFT = true;
	Material = "Earth";
	Texture = "earth";
	ModeBack = false;
	BackMaterial = "Tunnel";
	BackTexture = "tunnel";
}

bool C4ToolsDlg::Open()
{
	// Create dialog window
	C4Application::Instance().Console.ToolsDlgOpen(this);
	Active = true;
	// Update contols
	InitGradeCtrl();
	UpdateLandscapeModeCtrls();
	UpdateToolCtrls();
	UpdateIFTControls();
	InitMaterialCtrls();
	EnableControls();
	return true;
}

bool C4ToolsDlg::SetTool(int32_t iTool, bool fTemp)
{
	Tool=iTool;
	if (!fTemp) SelectedTool = Tool;
	UpdateToolCtrls();
	NeedPreviewUpdate();
	return true;
}

void C4ToolsDlg::InitMaterialCtrls()
{
	// Materials
	C4Application::Instance().Console.ToolsDlgInitMaterialCtrls(this);
	// Textures
	UpdateTextures();
}

void C4ToolsDlg::SetMaterial(const char *szMaterial)
{
	Material = szMaterial;
	AssertValidTexture();
	EnableControls();
	if (C4Game::Active().Landscape.GetMode() == LandscapeMode::Static) UpdateTextures();
	NeedPreviewUpdate();
	if (ModeBack && Material == C4TLS_MatSky)
		SelectBackMaterial(C4TLS_MatSky);
}

void C4ToolsDlg::SetTexture(const char *szTexture)
{
	// assert valid (for separator selection)
	if (!C4Game::Active().TextureMap.GetTexture(szTexture))
	{
		// ensure correct texture is in dlg
		C4Application::Instance().Console.ToolsDlgSelectTexture(this, szTexture);
		return;
	}

	Texture = szTexture;
	NeedPreviewUpdate();

	// If the front texture changes, reset the background texture
	// to something sensible.
	int32_t mat = C4Game::Active().MaterialMap.Get(Material.c_str());
	if (mat != MNone)
	{
		const C4Material* material = &C4Game::Active().MaterialMap.Map[mat];
		if(DensitySemiSolid(material->Density))
		{
			if (BackMaterial != C4TLS_MatSky)
			{
				SelectBackMaterial("Tunnel");
				SelectBackTexture("tunnel");
			}
		}
		else
		{
			SelectBackMaterial(Material.c_str());
			SelectBackTexture(Texture.c_str());
		}
	}
}

void C4ToolsDlg::SetBackMaterial(const char *szMaterial)
{
	ModeBack = true;

	BackMaterial = szMaterial;
	AssertValidBackTexture();
	EnableControls();
	if (C4Game::Active().Landscape.GetMode() == LandscapeMode::Static) UpdateTextures();
}

void C4ToolsDlg::SetBackTexture(const char *szTexture)
{
	ModeBack = true;

	// assert valid (for separator selection)
	if (!C4Game::Active().TextureMap.GetTexture(szTexture))
	{
		// ensure correct texture is in dlg
		C4Application::Instance().Console.ToolsDlgSelectBackTexture(this, szTexture);
		return;
	}

	BackTexture = szTexture;
}

bool C4ToolsDlg::SetIFT(bool fIFT)
{
	ModeBack = false;
	if (fIFT) ModeIFT = true; else ModeIFT=false;

	// Keep sensible default values in BackMaterial / BackTexture
	if (ModeIFT == 0)
	{
		BackMaterial = C4TLS_MatSky;
	}
	else
	{
		BackMaterial = C4TLS_MatSky;
		int32_t index = C4Game::Active().TextureMap.GetIndexMatTex(Material.c_str());
		if (index != -1)
		{
			uint8_t bg_index = C4Game::Active().TextureMap.DefaultBkgMatTex(index);
			const C4TexMapEntry* entry = C4Game::Active().TextureMap.GetEntry(bg_index);
			if (entry != nullptr)
			{
				BackMaterial = entry->GetMaterialName();
				BackTexture = entry->GetTextureName();
			}
		}
	}

	UpdateIFTControls();
	NeedPreviewUpdate();
	return true;
}

void C4ToolsDlg::SetColorPattern(const char *szMaterial, const char *szTexture)
{
}

bool C4ToolsDlg::SetGrade(int32_t iGrade)
{
	Grade = Clamp(iGrade,C4TLS_GradeMin,C4TLS_GradeMax);
	NeedPreviewUpdate();
	return true;
}

bool C4ToolsDlg::ChangeGrade(int32_t iChange)
{
	Grade = Clamp(Grade+iChange,C4TLS_GradeMin,C4TLS_GradeMax);
	NeedPreviewUpdate();
	InitGradeCtrl();
	return true;
}

bool C4ToolsDlg::SetLandscapeMode(LandscapeMode mode, bool flat_chunk_shapes, bool fThroughControl)
{
	auto last_mode = C4Game::Active().Landscape.GetMode();
	auto last_flat_chunk_shapes = C4Game::Active().C4S.Landscape.FlatChunkShapes;
	// Exact to static: confirm data loss warning
	if (last_mode == LandscapeMode::Exact)
		if (mode == LandscapeMode::Static)
			if (!fThroughControl)
				if (!C4Application::Instance().Console.Message(LoadResStr("IDS_CNS_EXACTTOSTATIC"), true))
					return false;
	// send as control
	if (!fThroughControl)
	{
		C4Application::Instance().Control.DoInput(CID_EMDrawTool, std::make_unique<C4ControlEMDrawTool>(EMDT_SetMode, mode, flat_chunk_shapes ? 1 : 0), CDT_Decide);
		return true;
	}
	// Set landscape mode
	C4Game::Active().C4S.Landscape.FlatChunkShapes = flat_chunk_shapes;
	C4Game::Active().Landscape.SetMode(mode);
	// Exact to static: redraw landscape from map
	if (last_mode == LandscapeMode::Exact || (last_flat_chunk_shapes != flat_chunk_shapes))
		if (mode == LandscapeMode::Static)
			C4Game::Active().Landscape.MapToLandscape();
	// Assert valid tool
	if (mode != LandscapeMode::Exact)
		if (SelectedTool == C4TLS_Fill)
			SetTool(C4TLS_Brush, false);
	// Update controls
	UpdateLandscapeModeCtrls();
	EnableControls();
	UpdateTextures();
	// Success
	return true;
}

void C4ToolsDlg::AssertValidTexture()
{
#ifndef WITH_QT_EDITOR // Qt Editor textures are always valid, because MatTex entries are selected directly
	// Static map mode only
	if (C4Game::Active().Landscape.GetMode() != LandscapeMode::Static) return;
	// Ignore if sky
	if (Material == C4TLS_MatSky) return;
	// Current material-texture valid
	if (C4Game::Active().TextureMap.GetIndex(Material.c_str(),Texture.c_str(),false)) return;
	// Find valid material-texture
	const char *szTexture;
	for (int32_t iTexture=0; (szTexture=C4Game::Active().TextureMap.GetTexture(iTexture)); iTexture++)
	{
		if (C4Game::Active().TextureMap.GetIndex(Material.c_str(),szTexture,false))
			{ SelectTexture(szTexture); return; }
	}
	// No valid texture found
#endif
}

void C4ToolsDlg::AssertValidBackTexture()
{
	// Static map mode only
	if (C4Game::Active().Landscape.GetMode() != LandscapeMode::Static) return;
	// Ignore if not enabled
	if (!ModeBack) return;
	// Ignore if sky
	if (BackMaterial == C4TLS_MatSky) return;
	// Current material-texture valid
	if (C4Game::Active().TextureMap.GetIndex(BackMaterial.c_str(),BackTexture.c_str(),false)) return;
	// Find valid material-texture
	const char *szTexture;
	for (int32_t iTexture=0; (szTexture=C4Game::Active().TextureMap.GetTexture(iTexture)); iTexture++)
	{
		if (C4Game::Active().TextureMap.GetIndex(BackMaterial.c_str(),szTexture,false))
			{ SelectBackTexture(szTexture); return; }
	}
	// No valid texture found
}

bool C4ToolsDlg::SelectTexture(const char *szTexture, bool by_console_gui)
{
	if (!by_console_gui) C4Application::Instance().Console.ToolsDlgSelectTexture(this, szTexture);
	SetTexture(szTexture);
	return true;
}

bool C4ToolsDlg::SelectMaterial(const char *szMaterial, bool by_console_gui)
{
	if (!by_console_gui) C4Application::Instance().Console.ToolsDlgSelectMaterial(this, szMaterial);
	SetMaterial(szMaterial);
	return true;
}

bool C4ToolsDlg::SelectBackTexture(const char *szTexture, bool by_console_gui)
{
	if (!by_console_gui) C4Application::Instance().Console.ToolsDlgSelectBackTexture(this, szTexture);
	SetBackTexture(szTexture);
	return true;
}

bool C4ToolsDlg::SelectBackMaterial(const char *szMaterial, bool by_console_gui)
{
	if (!by_console_gui) C4Application::Instance().Console.ToolsDlgSelectBackMaterial(this, szMaterial);
	SetBackMaterial(szMaterial);
	return true;
}

void C4ToolsDlg::SetAlternateTool()
{
	// alternate tool is the picker in any mode
	SetTool(C4TLS_Picker, true);
}

void C4ToolsDlg::ResetAlternateTool()
{
	// reset tool to selected tool in case alternate tool was set
	SetTool(SelectedTool, true);
}
