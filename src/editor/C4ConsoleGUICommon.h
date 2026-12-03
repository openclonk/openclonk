/*
 * OpenClonk, http://www.openclonk.org
 *
 * Copyright (c) 2005, Günther Brammer
 * Copyright (c) 2010-2016, The OpenClonk Team and contributors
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

// To be directly included by platform-specific implementations

C4ConsoleGUI::C4ConsoleGUI()
{
	state = std::make_unique<C4ConsoleGUI::State>(this);
}

C4ConsoleGUI::~C4ConsoleGUI() = default;

#define DEFINE_STANDARD_DLG_METHODS(cls)\
cls::cls()\
{\
	state = std::make_unique<cls::State>(this);\
	Default();\
}\
\
cls::~cls()\
{\
	Clear();\
}\

DEFINE_STANDARD_DLG_METHODS(C4ToolsDlg)

void C4ToolsDlg::Clear()
{
	state->Clear();
	Console.ToolsDlgClose();
	Active = false;
}

void C4ToolsDlg::Default()
{
	Active = false;
	Tool = SelectedTool = C4TLS_Brush;
	Grade = C4TLS_GradeDefault;
	ModeIFT = true;
	SCopy("Earth",Material,C4M_MaxName);
	SCopy("earth",Texture,C4M_MaxName);
	ModeBack = false;
	SCopy("Tunnel", BackMaterial, C4M_MaxName);
	SCopy("tunnel", BackTexture, C4M_MaxName);
	state->Default();
}
