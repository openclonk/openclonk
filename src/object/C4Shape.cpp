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

/* Basic classes for rectangles and vertex outlines */

#include "C4Include.h"
#include "game/C4Game.h"
#include "config/C4Config.h"
#include "object/C4Shape.h"

#include "control/C4Record.h"
#include "game/C4Physics.h"
#include "landscape/C4Landscape.h"
#include "landscape/C4Material.h"

#include <algorithm>

C4Shape::C4Shape(const C4Shape &other)
	: C4Rect(other),
	  VtxNum(other.VtxNum),
	  ContactDensity(other.ContactDensity),
	  ContactCNAT(other.ContactCNAT),
	  ContactCount(other.ContactCount),
	  AttachMat(other.AttachMat),
	  iAttachX(other.iAttachX),
	  iAttachY(other.iAttachY),
	  iAttachVtx(other.iAttachVtx)
{
	if (other.spill_vertices)
	{
		spill_vertices = std::make_unique<C4Vertex[]>(C4D_MaxVertex);
		std::copy_n(other.spill_vertices.get(), C4D_MaxVertex, spill_vertices.get());
	}
	else
	{
		std::copy_n(other.inline_vertices, InlineVertexCapacity, inline_vertices);
	}
}

C4Shape &C4Shape::operator=(const C4Shape &other)
{
	if (this == &other) return *this;
	C4Rect::operator=(other);
	VtxNum = other.VtxNum;
	ContactDensity = other.ContactDensity;
	ContactCNAT = other.ContactCNAT;
	ContactCount = other.ContactCount;
	AttachMat = other.AttachMat;
	iAttachX = other.iAttachX;
	iAttachY = other.iAttachY;
	iAttachVtx = other.iAttachVtx;
	if (other.spill_vertices)
	{
		if (!spill_vertices)
		{
			spill_vertices = std::make_unique<C4Vertex[]>(C4D_MaxVertex);
		}
		std::copy_n(other.spill_vertices.get(), C4D_MaxVertex, spill_vertices.get());
	}
	else
	{
		spill_vertices.reset();
		std::copy_n(other.inline_vertices, InlineVertexCapacity, inline_vertices);
	}
	return *this;
}

void C4Shape::EnsureCapacity(int32_t needed)
{
	assert(needed >= 0 && needed <= C4D_MaxVertex);
	if (needed > InlineVertexCapacity && !spill_vertices)
	{
		spill_vertices = std::make_unique<C4Vertex[]>(C4D_MaxVertex);
		std::copy_n(inline_vertices, InlineVertexCapacity, spill_vertices.get());
	}
}

bool C4Shape::AddVertex(int32_t iX, int32_t iY)
{
	if (VtxNum >= C4D_MaxVertex)
	{
		return false;
	}
	SetVertexPos(VtxNum, iX, iY);
	VtxNum++;
	return true;
}

void C4Shape::Default()
{
	InplaceReconstruct(this);
}

void C4Shape::Rotate(C4Real angle, bool update_vertices)
{
	if (C4Config::Active().General.DebugRec)
	{
		C4RCRotVtx rc;
		rc.x = x;
		rc.y = y;
		rc.wdt = Wdt;
		rc.hgt = Hgt;
		rc.r = fixtoi(angle);
		for (int32_t i = 0; i < 4; ++i)
		{
			rc.VtxX[i] = VtxX(i);
			rc.VtxY[i] = VtxY(i);
		}
		AddDbgRec(RCT_RotVtx1, &rc, sizeof(rc));
	}

	// Calculate rotation matrix
	C4Real rot_matrix[4];
	rot_matrix[0] = Cos(angle);  rot_matrix[1] = -Sin(angle);
	rot_matrix[2] = -rot_matrix[1];     rot_matrix[3] = rot_matrix[0];

	if (update_vertices)
	{
		EnsureCapacity(VtxNum);
		C4Vertex *verts = VertexData();
		// Rotate vertices
		for (int32_t cnt = 0; cnt < VtxNum; cnt++)
		{
			int32_t old_x = verts[cnt].x;
			int32_t old_y = verts[cnt].y;
			verts[cnt].x = fixtoi(rot_matrix[0] * old_x + rot_matrix[1] * old_y);
			verts[cnt].y = fixtoi(rot_matrix[2] * old_x + rot_matrix[3] * old_y);
		}
	}

	// Enlarge Rect
	int32_t new_x = fixtoi(rot_matrix[0] * x + rot_matrix[1] * y);
	int32_t new_y = fixtoi(rot_matrix[2] * x + rot_matrix[3] * y);
	int32_t new_wdt = 0;
	int32_t new_hgt = 0;
	if (rot_matrix[0] > 0)
	{
		if (rot_matrix[1] > 0)
		{
			new_wdt = fixtoi(rot_matrix[0] * Wdt + rot_matrix[1] * Hgt);
			new_hgt = fixtoi(rot_matrix[1] * Wdt + rot_matrix[0] * Hgt);
			x = new_x;
			y = new_y - fixtoi(rot_matrix[1] * Wdt);
		}
		else
		{
			new_wdt = fixtoi(rot_matrix[0] * Wdt - rot_matrix[1] * Hgt);
			new_hgt = fixtoi(- rot_matrix[1] * Wdt + rot_matrix[0] * Hgt);
			x = new_x + fixtoi(rot_matrix[1] * Hgt);
			y = new_y;
		}
	}
	else
	{
		if (rot_matrix[1] > 0)
		{
			new_wdt = fixtoi(- rot_matrix[0] * Wdt + rot_matrix[1] * Hgt);
			new_hgt = fixtoi(rot_matrix[1] * Wdt - rot_matrix[0] * Hgt);
			x = new_x + fixtoi(rot_matrix[0] * Wdt);
			y = new_y - new_hgt;
		}
		else
		{
			new_wdt = fixtoi(- rot_matrix[0] * Wdt - rot_matrix[1] * Hgt);
			new_hgt = fixtoi(- rot_matrix[1] * Wdt - rot_matrix[0] * Hgt);
			x = new_x - new_wdt;
			y = new_y + fixtoi(rot_matrix[0] * Hgt);
		}
	}
	Wdt = new_wdt;
	Hgt = new_hgt;
	if (C4Config::Active().General.DebugRec)
	{
		C4RCRotVtx rc;
		rc.x = x;
		rc.y = y;
		rc.wdt = Wdt;
		rc.hgt = Hgt;
		for (int32_t i = 0; i < 4; ++i)
		{
			rc.VtxX[i] = VtxX(i);
			rc.VtxY[i] = VtxY(i);
		}
		AddDbgRec(RCT_RotVtx2, &rc, sizeof(rc));
	}
}

static inline int32_t ScaledByCon(int32_t value, int32_t con)
{
	return value * con / FullCon;
}

void C4Shape::Stretch(int32_t iCon, bool update_vertices)
{
	x = ScaledByCon(x, iCon);
	y = ScaledByCon(y, iCon);
	Wdt = ScaledByCon(Wdt, iCon);
	Hgt = ScaledByCon(Hgt, iCon);
	if (update_vertices)
	{
		EnsureCapacity(VtxNum);
		C4Vertex *verts = VertexData();
		for (int32_t i = 0; i < VtxNum; i++)
		{
			verts[i].x = ScaledByCon(verts[i].x, iCon);
			verts[i].y = ScaledByCon(verts[i].y, iCon);
		}
	}
}

void C4Shape::Jolt(int32_t iCon, bool update_vertices)
{
	y = ScaledByCon(y, iCon);
	Hgt = ScaledByCon(Hgt, iCon);
	if (update_vertices)
	{
		EnsureCapacity(VtxNum);
		C4Vertex *verts = VertexData();
		for (int32_t i = 0; i < VtxNum; i++)
		{
			verts[i].y = ScaledByCon(verts[i].y, iCon);
		}
	}
}

void C4Shape::GetVertexOutline(C4Rect &rRect)
{
	rRect.x = 0;
	rRect.y = 0;
	rRect.Wdt = 0;
	rRect.Hgt = 0;
	for (int32_t i = 0; i < VtxNum; i++)
	{
		const C4Vertex &v = GetVertex(i);
		// Extend left
		if (v.x < rRect.x)
		{
			rRect.Wdt += rRect.x - v.x;
			rRect.x = v.x;
		}
		// Extend right
		else if (v.x > rRect.x + rRect.Wdt)
		{
			rRect.Wdt = v.x - rRect.x;
		}
		// Extend up
		if (v.y < rRect.y)
		{
			rRect.Hgt += rRect.y - v.y;
			rRect.y = v.y;
		}
		// Extend down
		else if (v.y > rRect.y + rRect.Hgt)
		{
			rRect.Hgt = v.y - rRect.y;
		}
	}

	rRect.Hgt += rRect.y - y;
	rRect.y = y;
}

inline bool C4Shape::CheckTouchableMaterial(int32_t x, int32_t y, int32_t vtx_i, int32_t ydir, const C4DensityProvider &rDensityProvider)
{
	return rDensityProvider.GetDensity(x, y) >= ContactDensity
		&& ((ydir > 0 && !(CNAT_PhaseHalfVehicle & VtxCNAT(vtx_i))) || !IsMCHalfVehicle(C4Game::Active().Landscape.GetPix(x, y)));
}

// Adjust given position to one pixel before contact
// at vertices matching CNAT request.
bool C4Shape::Attach(int32_t &cx, int32_t &cy, uint8_t cnat_pos)
{
	// Reset attached material
	AttachMat = MNone;
	int xcd = 0;
	int ycd = 0;
	// Determine attachment direction
	switch (cnat_pos & (~CNAT_Flags))
	{
	case CNAT_Top:
		ycd = -1;
		break;
	case CNAT_Bottom:
		ycd = +1;
		break;
	case CNAT_Left:
		xcd = -1;
		break;
	case CNAT_Right:
		xcd = +1;
		break;
	default:
		return false;
	}
	int testx = cx;
	int testy = cy;
	bool increase_distance = true;
	bool any_contact = false;

	// Find the nearest position that has at least one vertex adjacent to dense material
	// and no vertices in dense materials
	while (Abs(testx - cx) < AttachRange && Abs(testy - cy) < AttachRange)
	{
		bool found = false;
		for (int i = 0; i < VtxNum; ++i)
		{
			const C4Vertex &v = GetVertex(i);
			if (v.cnat & cnat_pos)
			{
				// Get new vertex pos
				int32_t ax = testx + v.x;
				int32_t ay = testy + v.y;
				if (CheckTouchableMaterial(ax, ay, i))
				{
					found = false;
					break;
				}
				// Can attach here?
				if (CheckTouchableMaterial(ax + xcd, ay + ycd, i, ycd))
				{
					found = true;
					any_contact = true;
					// Store attachment material
					AttachMat = GBackMat(ax + xcd, ay + ycd);
					// Store absolute attachment position
					iAttachX = ax + xcd;
					iAttachY = ay + ycd;
					iAttachVtx = i;
				}
			}
		}
		if (found)
		{
			cx = testx;
			cy = testy;
			return true;
		}
		// Try positions in order of distance from the origin,
		// and alternating the direction
		testx = cx - (testx - cx);
		testy = cy - (testy - cy);
		if (increase_distance)
		{
			testx += xcd;
			testy += ycd;
		}
		increase_distance = !increase_distance;
	}
	return any_contact;
}

bool C4Shape::LineConnect(int32_t tx, int32_t ty, int32_t cvtx, int32_t ld, int32_t oldx, int32_t oldy)
{
	// Lines require at least 2 vertices
	if (VtxNum < 2)
	{
		return false;
	}

	// No modification
	if ((VtxX(cvtx) == tx) && (VtxY(cvtx) == ty))
	{
		return true;
	}

	// Check new path
	int32_t ix;
	int32_t iy;
	if (PathFree(tx, ty, VtxX(cvtx + ld), VtxY(cvtx + ld), &ix, &iy))
	{
		// Okay, set vertex
		SetVertexPos(cvtx, tx, ty);
		return true;
	}
	else
	{
		// Intersected, find bend vertex
		bool found = false;
		int32_t cix;
		int32_t ciy;
		for (int irange = 4; irange <= 12; irange += 4)
		{
			for (cix = ix - irange / 2; cix <= ix + irange; cix += irange)
			{
				for (ciy = iy - irange / 2; ciy <= iy + irange; ciy += irange)
				{
					if (PathFree(cix, ciy, tx, ty) && PathFree(cix, ciy, VtxX(cvtx + ld), VtxY(cvtx + ld)))
					{
						found = true;
						goto out;
					}
				}
			}
		}
out:
		if (!found)
		{
			// Try bending directly at path the line took
			// Allow going through vehicle in this case to allow lines through castles and elevator shafts
			cix = oldx;
			ciy = oldy;
			if (!PathFreeIgnoreVehicle(cix, ciy, tx, ty) || !PathFreeIgnoreVehicle(cix, ciy, VtxX(cvtx + ld), VtxY(cvtx + ld)))
			{
				return false; // Found no bend vertex
			}
		}
		// Insert bend vertex
		if (ld > 0)
		{
			if (!InsertVertex(cvtx + 1, cix, ciy))
			{
				return false;
			}
		}
		else
		{
			if (!InsertVertex(cvtx, cix, ciy))
			{
				return false;
			}
			cvtx++;
		}
		// Okay, set vertex
		SetVertexPos(cvtx, tx, ty);
		return true;
	}

	return false;
}

bool C4Shape::InsertVertex(int32_t index_position, int32_t tx, int32_t ty)
{
	if (VtxNum + 1 > C4D_MaxVertex)
	{
		return false;
	}
	if (!Inside<int32_t>(index_position, 0, VtxNum))
	{
		return false;
	}
	EnsureCapacity(VtxNum + 1);
	C4Vertex *verts = VertexData();
	// Insert vertex before iPos
	for (int32_t i = VtxNum; i > index_position; i--)
	{
		verts[i].x = verts[i - 1].x;
		verts[i].y = verts[i - 1].y;
	}
	verts[index_position].x = tx;
	verts[index_position].y = ty;
	VtxNum++;
	return true;
}

bool C4Shape::RemoveVertex(int32_t index_position)
{
	if (!Inside<int32_t>(index_position, 0, VtxNum - 1))
	{
		return false;
	}
	EnsureCapacity(VtxNum);
	C4Vertex *verts = VertexData();
	for (int32_t i = index_position; i + 1 < VtxNum; i++)
	{
		verts[i].x = verts[i + 1].x;
		verts[i].y = verts[i + 1].y;
	}
	VtxNum--;
	return true;
}

bool C4Shape::CheckContact(int32_t at_x, int32_t at_y)
{
	// Check all vertices at given object position.
	// Return true on any contact.

	for (int32_t i = 0; i < VtxNum; i++)
	{
		const C4Vertex &v = GetVertex(i);
		if (!(v.cnat & CNAT_NoCollision))
		{
			if (CheckTouchableMaterial(at_x + v.x, at_y + v.y, i))
			{
				return true;
			}
		}
	}

	return false;
}

bool C4Shape::ContactCheck(int32_t at_x, int32_t at_y, uint32_t *border_hack_contacts, bool collide_halfvehic)
{
	// Check all vertices at given object position.
	// Set ContactCNAT and ContactCount.
	// Set VtxContactCNAT and VtxContactMat.
	// Return true on any contact.

	ContactCNAT = CNAT_None;
	ContactCount = 0;
	EnsureCapacity(VtxNum);
	C4Vertex *verts = VertexData();

	for (int32_t vertex = 0; vertex < VtxNum; vertex++)
	{
		C4Vertex &v = verts[vertex];
		// Ignore vertex if collision has been flagged out
		if (!(v.cnat & CNAT_NoCollision))
		{
			v.contact_cnat = CNAT_None;
			int32_t x = at_x + v.x;
			int32_t y = at_y + v.y;
			v.contact_mat = static_cast<int16_t>(GBackMat(x, y));

			if (CheckTouchableMaterial(x, y, vertex, collide_halfvehic? 1:0))
			{
				ContactCNAT |= v.cnat;
				v.contact_cnat |= CNAT_Center;
				ContactCount++;
				// Vertex center contact, now check top, bottom, left, right
				// Not using our style guideline here, is more readable in "table" format
				if (CheckTouchableMaterial(x, y - 1, vertex, collide_halfvehic ? 1 : 0)) v.contact_cnat |= CNAT_Top;
				if (CheckTouchableMaterial(x, y + 1, vertex, collide_halfvehic ? 1 : 0)) v.contact_cnat |= CNAT_Bottom;
				if (CheckTouchableMaterial(x - 1, y, vertex, collide_halfvehic ? 1 : 0)) v.contact_cnat |= CNAT_Left;
				if (CheckTouchableMaterial(x + 1, y, vertex, collide_halfvehic ? 1 : 0)) v.contact_cnat |= CNAT_Right;
			}
			if (border_hack_contacts && !C4Landscape::Active().XAxis.period)
			{
				if (x == 0 && CheckTouchableMaterial(x - 1, y, vertex))
				{
					*border_hack_contacts |= CNAT_Left;
				}
				else if (x == C4Game::Active().Landscape.GetWidth() && CheckTouchableMaterial(x + 1, y, vertex))
				{
					*border_hack_contacts |= CNAT_Right;
				}
			}
		}
	}


	return !!ContactCount;
}

bool C4Shape::CheckScaleToWalk(int x, int y)
{
	for (int32_t i = 0; i < VtxNum; i++)
	{
		const C4Vertex &v = GetVertex(i);
		if (v.cnat & CNAT_NoCollision)
		{
			continue;
		}
		if (v.cnat & CNAT_Bottom)
		{
			// No ground under the feet?
			if (CheckTouchableMaterial(x + v.x, y + v.y + 1, i))
			{
				return false;
			}
		}
		else
		{
			// Can climb with hands?
			if (CheckTouchableMaterial(x + v.x - 1, y + v.y, i))
			{
				return false;
			}
			if (CheckTouchableMaterial(x + v.x + 1, y + v.y, i))
			{
				return false;
			}
		}
	}
	return true;
}

int32_t C4Shape::GetVertexX(int32_t iVertex)
{
	if (!Inside<int32_t>(iVertex, 0, VtxNum - 1))
	{
		return 0;
	}
	return VtxX(iVertex);
}

int32_t C4Shape::GetVertexY(int32_t iVertex)
{
	if (!Inside<int32_t>(iVertex, 0, VtxNum - 1))
	{
		return 0;
	}
	return VtxY(iVertex);
}

void C4Shape::CopyFrom(const C4Shape &source, bool copy_vertices, bool copy_vertices_from_self)
{
	if (copy_vertices)
	{
		if (copy_vertices_from_self)
		{
			// Restore vertices from back of own buffer (retaining count)
			VtxNum = std::min<int32_t>(VtxNum, C4D_VertexCpyPos);
			EnsureCapacity(C4D_VertexCpyPos + VtxNum);
			C4Vertex *verts = VertexData();
			std::copy_n(verts + C4D_VertexCpyPos, VtxNum, verts);
		}
		else
		{
			VtxNum = source.VtxNum;
			EnsureCapacity(VtxNum);
			C4Vertex *dst = VertexData();
			const int32_t src_cap = source.Capacity();
			const C4Vertex *src = source.VertexData();
			const int32_t copy_count = std::min<int32_t>(VtxNum, src_cap);
			std::copy_n(src, copy_count, dst);
			for (int32_t i = copy_count; i < VtxNum; ++i)
			{
				dst[i] = C4Vertex{};
			}
		}
	}

	// Copies other members
	C4Rect::operator=(source);
	AttachMat = source.AttachMat;
	ContactCNAT = source.ContactCNAT;
	ContactCount = source.ContactCount;
}

int32_t C4Shape::GetBottomVertex()
{
	// Return bottom-most vertex
	int32_t iMax = -1;
	for (int32_t i = 0; i < VtxNum; i++)
	{
		if (VtxCNAT(i) & CNAT_Bottom)
		{
			if (iMax == -1 || VtxY(i) < VtxY(iMax))
			{
				iMax = i;
			}
		}
	}
	return iMax;
}

int C4Shape::GetBottom()
{
	int b = INT_MIN;
	for (int32_t i = 0; i < VtxNum; i++)
	{
		const C4Vertex &v = GetVertex(i);
		if (~v.cnat & CNAT_NoCollision)
		{
			if (v.y > b)
			{
				b = v.y;
			}
		}
	}
	if (b == INT_MIN)
	{
		return y + Hgt;
	}
	return b;
}

C4DensityProvider DefaultDensityProvider;

int32_t C4DensityProvider::GetDensity(int32_t x, int32_t y) const
{
	// Default density provider checks the landscape
	return GBackDensity(x, y);
}

int32_t C4Shape::GetVertexContact(int32_t iVertex, uint32_t dwCheckMask, int32_t tx, int32_t ty, const C4DensityProvider &rDensityProvider)
{
	int32_t contact_bits = 0;

	// Range check
	if (!Inside<int32_t>(iVertex, 0, VtxNum - 1))
	{
		return contact_bits;
	}

	const C4Vertex &v = GetVertex(iVertex);

	// Default check mask
	if (!dwCheckMask)
	{
		dwCheckMask = v.cnat;
	}

	// Check vertex positions
	tx += v.x;
	ty += v.y;

	// Check all directions for solid material
	if (~v.cnat & CNAT_NoCollision)
	{
		// Not using our style guideline here, is more readable in "table" format
		if (dwCheckMask & CNAT_Center) if (CheckTouchableMaterial(tx, ty  , iVertex, 0, rDensityProvider)) contact_bits |= CNAT_Center;
		if (dwCheckMask & CNAT_Left)   if (CheckTouchableMaterial(tx-1, ty, iVertex, 0, rDensityProvider)) contact_bits |= CNAT_Left;
		if (dwCheckMask & CNAT_Right)  if (CheckTouchableMaterial(tx+1, ty, iVertex, 0, rDensityProvider)) contact_bits |= CNAT_Right;
		if (dwCheckMask & CNAT_Top)    if (CheckTouchableMaterial(tx, ty-1, iVertex, 0, rDensityProvider)) contact_bits |= CNAT_Top;
		if (dwCheckMask & CNAT_Bottom) if (CheckTouchableMaterial(tx, ty+1, iVertex, 1, rDensityProvider)) contact_bits |= CNAT_Bottom;
	}
	// Return resulting bitmask
	return contact_bits;
}

void C4Shape::CreateOwnOriginalCopy(const C4Shape &source)
{
	// Copy vertices from original buffer into back half of own spill buffer, including count
	VtxNum = std::min<int32_t>(source.VtxNum, C4D_VertexCpyPos);
	EnsureCapacity(C4D_MaxVertex);
	C4Vertex *dst = VertexData() + C4D_VertexCpyPos;
	const int32_t copy_count = std::min<int32_t>(VtxNum, source.Capacity());
	std::copy_n(source.VertexData(), copy_count, dst);
	for (int32_t i = copy_count; i < VtxNum; ++i)
	{
		dst[i] = C4Vertex{};
	}
}

void C4Shape::CompileFunc(StdCompiler *pComp, const C4Shape *default_shape)
{
	const StdBitfieldEntry<int32_t> ContactDirections[] =
	{

		{ "CNAT_None", CNAT_None },
		{ "CNAT_Left", CNAT_Left },
		{ "CNAT_Right", CNAT_Right },
		{ "CNAT_Top", CNAT_Top },
		{ "CNAT_Bottom", CNAT_Bottom },
		{ "CNAT_Center", CNAT_Center },
		{ "CNAT_MultiAttach", CNAT_MultiAttach },
		{ "CNAT_NoCollision", CNAT_NoCollision },
		{ "CNAT_PhaseHalfVehicle", CNAT_PhaseHalfVehicle },

		{ nullptr, 0 }
	};

	// A default shape is given in object compilation context only
	bool fRuntime = !!default_shape;
	C4Shape default_def_shape;
	if (!default_shape)
	{
		default_shape = &default_def_shape;
	}

	int32_t vtx_x[C4D_MaxVertex] = { 0 };
	int32_t vtx_y[C4D_MaxVertex] = { 0 };
	int32_t vtx_cnat[C4D_MaxVertex] = { 0 };
	int32_t vtx_friction[C4D_MaxVertex] = { 0 };
	int32_t def_x[C4D_MaxVertex] = { 0 };
	int32_t def_y[C4D_MaxVertex] = { 0 };
	int32_t def_cnat[C4D_MaxVertex] = { 0 };
	int32_t def_friction[C4D_MaxVertex] = { 0 };

	const int32_t def_cap = default_shape->Capacity();
	const C4Vertex *def_verts = default_shape->VertexData();
	for (int32_t i = 0; i < def_cap; ++i)
	{
		def_x[i] = def_verts[i].x;
		def_y[i] = def_verts[i].y;
		def_cnat[i] = def_verts[i].cnat;
		def_friction[i] = def_verts[i].friction;
	}
	if (!pComp->isDeserializer())
	{
		const int32_t cap = Capacity();
		const C4Vertex *verts = VertexData();
		for (int32_t i = 0; i < cap; ++i)
		{
			vtx_x[i] = verts[i].x;
			vtx_y[i] = verts[i].y;
			vtx_cnat[i] = verts[i].cnat;
			vtx_friction[i] = verts[i].friction;
		}
	}

	// Note: Compiled directly into "Object" and "DefCore"-categories, so beware of name clashes
	// (see C4Object::CompileFunc and C4Def::CompileFunc)
	pComp->Value(mkNamingAdapt( Wdt,                        "Width",              default_shape->Wdt));
	pComp->Value(mkNamingAdapt( Hgt,                        "Height",             default_shape->Hgt));
	pComp->Value(mkNamingAdapt( mkArrayAdaptDefArr(&x,2,&default_shape->x),               "Offset",             &default_shape->x));
	pComp->Value(mkNamingAdapt( VtxNum,                                                   "Vertices",           default_shape->VtxNum));
	pComp->Value(mkNamingAdapt( mkArrayAdaptDMA(vtx_x, def_x),                            "VertexX",            def_x));
	pComp->Value(mkNamingAdapt( mkArrayAdaptDMA(vtx_y, def_y),                            "VertexY",            def_y));
	pComp->Value(mkNamingAdapt( mkArrayAdaptDMAM(vtx_cnat, def_cnat, [&](decltype(*vtx_cnat) &elem){ return mkBitfieldAdapt<int32_t>(elem, ContactDirections); }), "VertexCNAT", def_cnat));
	pComp->Value(mkNamingAdapt( mkArrayAdaptDMA(vtx_friction, def_friction),              "VertexFriction",     def_friction));
	pComp->Value(mkNamingAdapt( ContactDensity,             "ContactDensity",     default_shape->ContactDensity));
	if (fRuntime)
	{
		pComp->Value(mkNamingAdapt( iAttachX,                   "AttachX",            0                 ));
		pComp->Value(mkNamingAdapt( iAttachY,                   "AttachY",            0                 ));
		pComp->Value(mkNamingAdapt( iAttachVtx,                 "AttachVtx",          0                 ));
	}

	if (pComp->isDeserializer())
	{
		bool need_spill = VtxNum > InlineVertexCapacity;
		if (!need_spill)
		{
			for (int32_t i = InlineVertexCapacity; i < C4D_MaxVertex; ++i)
			{
				if (vtx_x[i] || vtx_y[i] || vtx_cnat[i] || vtx_friction[i])
				{
					need_spill = true;
					break;
				}
			}
		}
		if (need_spill)
		{
			EnsureCapacity(C4D_MaxVertex);
		}
		else
		{
			spill_vertices.reset();
		}
		const int32_t cap = Capacity();
		C4Vertex *verts = VertexData();
		for (int32_t i = 0; i < cap; ++i)
		{
			verts[i].x = vtx_x[i];
			verts[i].y = vtx_y[i];
			verts[i].cnat = vtx_cnat[i];
			verts[i].friction = vtx_friction[i];
			verts[i].contact_cnat = 0;
			verts[i].contact_mat = 0;
		}
	}
}
