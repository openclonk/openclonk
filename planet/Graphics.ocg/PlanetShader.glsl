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

// Inverse of C4Planet::GameToWindow. viewUV has its origin at the top left.
in vec2 viewUV;
out vec4 fragColor;
uniform sampler2D scene;
uniform vec4 camera;  // viewport size, centre Y, inverse zoom
uniform vec4 mapping; // outer radius, pixels per radian, angular scale, landscape height
uniform vec4 crop;    // world offset, world-to-texture scale
uniform vec2 fades;   // outer and inner fade widths in landscape pixels

slice(color)
{
	vec2 p = (viewUV - vec2(0.5, 0.0)) * camera.xy;
	p.y = camera.z - p.y;
	float radius = length(p);
	float y = mapping.x - radius * camera.w;
	if (y >= mapping.w)
	{
		fragColor = vec4(0, 0, 0, 1);
		return;
	}
	if (y <= 0.0)
	{
		fragColor = vec4(0.0);
		return;
	}
	float stretch = mapping.z;
	// tan(a/2) = sin(a)/(1+cos(a)). Use the complementary expression
	// on the far side to avoid cancellation at the antipode.
	float halfAngle = p.y >= 0.0 ? atan(stretch * p.x, radius + p.y)
		: (p.x < 0.0 ? -1.0 : 1.0) * atan(stretch * (radius - p.y), max(abs(p.x), 1e-6));
	vec2 world = vec2(2.0 * mapping.y * halfAngle, y);
	vec2 uv = (world + crop.xy) * crop.zw;
	// Stars and flat backgrounds are already drawn. Fade premultiplied RGB
	// and alpha together to reveal them at the outer edge. The inner edge
	// fades to opaque black so the background cannot show through the core.
	vec4 layer = textureLod(scene, vec2(uv.x, 1.0 - uv.y), 0.0);
	if (fades.x > 0.0) layer *= smoothstep(0.0, fades.x, y);
	if (fades.y > 0.0) layer = mix(vec4(0, 0, 0, 1), layer, smoothstep(0.0, fades.y, mapping.w - y));
	fragColor = layer;
}
