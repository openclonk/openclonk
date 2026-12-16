// Distributed under the ISC license. See COPYING.
#pragma once

#include "lib/C4Real.h"

enum MaterialInteractionEvent
{
	meePXSPos=0,  // PXS check before movement
	meePXSMove=1, // PXS movement
	meeMassMove=2 // MassMover-movement
};

// Reactions modify the moving pixel in place. The contact coordinates
// and target material stay fixed even when both positions coincide.
struct C4MaterialContact
{
	int32_t &x, &y;
	int32_t targetX, targetY;
	C4Real &xDir, &yDir;
	int32_t &material;
	int32_t targetMaterial;
	MaterialInteractionEvent event;
	bool *stopMovement = nullptr;

	bool ConvertTo(int32_t target, int32_t materialCount) const
	{
		material = target;
		if (target < 0 || target >= materialCount) return true; // consumed
		xDir = yDir = 0;
		if (stopMovement) *stopMovement = true;
		return false;
	}

	struct ScriptVelocity { int32_t x, y; };
	ScriptVelocity GetScriptVelocity() const { return {fixtoi(xDir, 100), fixtoi(yDir, 100)}; }

	void ApplyScriptMotion(ScriptVelocity before, int32_t newX, int32_t newY, ScriptVelocity after) const
	{
		// Script speeds use hundredths. Keep fractional velocity on a no-op.
		if (x == newX && y == newY && before.x == after.x && before.y == after.y)
			return;
		if (stopMovement) *stopMovement = true;
		x = newX;
		y = newY;
		xDir = C4REAL100(after.x);
		yDir = C4REAL100(after.y);
	}
};
