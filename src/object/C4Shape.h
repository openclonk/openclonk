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

#ifndef INC_C4Shape
#define INC_C4Shape

#include "config/C4Constants.h"
#include "lib/C4Rect.h"

#include <memory>

#define C4D_VertexCpyPos (C4D_MaxVertex/2)

// a functional class to provide density for coordinates
class C4DensityProvider
{
public:
	virtual int32_t GetDensity(int32_t x, int32_t y) const = 0;
	virtual ~C4DensityProvider() = default;
};

struct C4Vertex
{
	int32_t x = 0;
	int32_t y = 0;
	int32_t cnat = 0;
	int32_t friction = 0;
	int16_t contact_cnat = 0;
	int16_t contact_mat = 0;
};

class C4Shape : public C4Rect
{
public:
	// Inline capacity covers 100% of DefCore.txt definitions (max 12, Clonk = 9)
	// with zero heap allocations; dynamic lines/ropes and fOwnVertices spill to
	// a full C4D_MaxVertex buffer on demand.
	static constexpr int32_t InlineVertexCapacity = 12;

	C4Shape() = default;
	C4Shape(const C4Shape &other);
	C4Shape &operator=(const C4Shape &other);
	C4Shape(C4Shape &&other) noexcept = default;
	C4Shape &operator=(C4Shape &&other) noexcept = default;
	~C4Shape() = default;

	// remember to adjust C4Shape::CopyFrom and CreateOwnOriginalCopy when adding members here!
	int32_t VtxNum = 0;
	int32_t ContactDensity = C4M_Solid;
	int32_t ContactCNAT = 0;
	int32_t ContactCount = 0;
	int32_t AttachMat = MNone;
	int32_t iAttachX = 0, iAttachY = 0, iAttachVtx = 0;

private:
	std::unique_ptr<C4Vertex[]> spill_vertices;
	C4Vertex inline_vertices[InlineVertexCapacity];

	int32_t Capacity() const { return spill_vertices ? C4D_MaxVertex : InlineVertexCapacity; }
	const C4Vertex *VertexData() const { return spill_vertices ? spill_vertices.get() : inline_vertices; }
	C4Vertex *VertexData() { return spill_vertices ? spill_vertices.get() : inline_vertices; }
	void EnsureCapacity(int32_t needed);

public:
	const C4Vertex &GetVertex(int32_t i) const
	{
		static constexpr C4Vertex kZero{};
		return (i >= 0 && i < Capacity()) ? VertexData()[i] : kZero;
	}
	C4Vertex &VertexMut(int32_t i)
	{
		EnsureCapacity(i + 1);
		return VertexData()[i];
	}

	int32_t VtxX(int32_t i) const { return GetVertex(i).x; }
	int32_t VtxY(int32_t i) const { return GetVertex(i).y; }
	int32_t VtxCNAT(int32_t i) const { return GetVertex(i).cnat; }
	int32_t VtxFriction(int32_t i) const { return GetVertex(i).friction; }
	int32_t VtxContactCNAT(int32_t i) const { return GetVertex(i).contact_cnat; }
	int32_t VtxContactMat(int32_t i) const { return GetVertex(i).contact_mat; }

	void SetVertexX(int32_t i, int32_t v) { VertexMut(i).x = v; }
	void SetVertexY(int32_t i, int32_t v) { VertexMut(i).y = v; }
	void SetVertexPos(int32_t i, int32_t vx, int32_t vy) { C4Vertex &v = VertexMut(i); v.x = vx; v.y = vy; }
	void SetVertexCNAT(int32_t i, int32_t v) { VertexMut(i).cnat = v; }
	void SetVertexFriction(int32_t i, int32_t v) { VertexMut(i).friction = v; }

public:
	void Default();
	void Rotate(C4Real Angle, bool bUpdateVertices);
	void Stretch(int32_t iCon, bool bUpdateVertices);
	void Jolt(int32_t iCon, bool bUpdateVertices);
	void GetVertexOutline(C4Rect &rRect);
	int32_t GetVertexY(int32_t iVertex);
	int32_t GetVertexX(int32_t iVertex);
	int32_t GetX() const { return x; }
	int32_t GetY() const { return y; }
	bool AddVertex(int32_t iX, int32_t iY);
	bool CheckContact(const class C4Landscape &landscape, int32_t cx, int32_t cy);
	bool ContactCheck(const class C4Landscape &landscape, int32_t cx, int32_t cy, uint32_t *border_hack_contacts=nullptr, bool collide_halfvehic=false);
	bool Attach(const C4Landscape &landscape, int32_t &cx, int32_t &cy, uint8_t cnat_pos);
	bool LineConnect(const C4Landscape &land, int32_t tx, int32_t ty, int32_t cvtx, int32_t ld, int32_t oldx, int32_t oldy);
	bool InsertVertex(int32_t iPos, int32_t tx, int32_t ty);
	bool RemoveVertex(int32_t iPos);
	void CopyFrom(const C4Shape &rFrom, bool bCpyVertices, bool fCopyVerticesFromSelf);
	int32_t GetBottomVertex();
	int GetBottom(); // return lowest vertex Y
	int32_t GetVertexContact(const C4Landscape &landscape, int32_t iVtx, uint32_t dwCheckMask, int32_t tx, int32_t ty, const C4DensityProvider *provider = nullptr); // get CNAT-mask for given vertex - does not check range for iVtx!
	bool CheckScaleToWalk(const C4Landscape &landscape, int x, int y);
	void CreateOwnOriginalCopy(const C4Shape &rFrom); // create copy of all vertex members in back area of own buffers
	void CompileFunc(StdCompiler *pComp, const C4Shape *default_shape);
private:
	bool CheckTouchableMaterial(const C4Landscape &landscape, int32_t x, int32_t y, int32_t vtx_i, int32_t y_dir = 0);
};

#endif // INC_C4Shape
