/*
 * OpenClonk, http://www.openclonk.org
 *
 * Copyright (c) 2026, The OpenClonk Team and contributors
 *
 * Distributed under the terms of the ISC license; see accompanying file
 * "COPYING" for details.
 */

#ifndef INC_C4RawMouse
#define INC_C4RawMouse

#include <memory>

class C4MultiMouse;

// A backend reports attached devices and pointer packets in drawable pixels.
// The session owns assignments, cursors, and all gameplay routing.
class C4RawMouse
{
public:
	virtual ~C4RawMouse() = default;
	virtual void Poll() = 0;
	virtual bool HasFocus() const = 0;
	static std::unique_ptr<C4RawMouse> Create(C4MultiMouse &session);
};

#endif
