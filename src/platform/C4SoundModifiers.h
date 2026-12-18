/*
 * OpenClonk, http://www.openclonk.org
 *
 * Copyright (c) 1998-2000, Matthes Bender
 * Copyright (c) 2001-2009, RedWolf Design GmbH, http://www.clonk.de/
 * Copyright (c) 2015-2016, The OpenClonk Team and contributors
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

/* Plays sound effects */

#ifndef INC_C4SoundModifiers
#define INC_C4SoundModifiers

#include "platform/C4SoundIncludes.h"
#include "script/C4PropList.h"

class C4SoundModifier
{
public:
	C4SoundModifier(C4PropList *in_props);
	virtual ~C4SoundModifier();

private:
	// associated prop list for script interface
	C4Value props;

	// number of sound instances currently using the modifier
	int32_t instance_count;

	// set to true for sound modifiers released by script but with instance_count>0
	bool released;

protected:
	unsigned int effect{0}, slot{0};

protected:
	// get a property from the props proplist and divide by factor for float representation
	float GetFloatProp(C4PropertyName key, float ratio, float default_value);
	bool GetBoolProp(C4PropertyName key, bool default_value);

public:
	// update from props and mark as not released
	virtual void Update();

	// effect is deleted when marked for release and no instances are running
	void Release() {
		if (!instance_count) delete this; else { released = true; props.Set0(); }
	}
	void AddRef() { ++instance_count; }
	void DelRef() { if (!--instance_count && released) delete this; }
	int32_t GetRefCount() const { return instance_count; }

	const C4PropList *GetProps() const { return props._getPropList(); }

	// apply to AL buffer
	void ApplyTo(unsigned int source);
};

// Reverb sound modifier: Adds effect of sound reflections in enclosed spaces
class C4SoundModifierReverb : public C4SoundModifier
{
public:
	C4SoundModifierReverb(C4PropList *in_props);

public:
	void Update() override;
};

// Echo: Repeats dampened version of input signal
class C4SoundModifierEcho : public C4SoundModifier
{
public:
	C4SoundModifierEcho(C4PropList *in_props);

public:
	void Update() override;
};

// Equalizer: Allows to specify low- mid- and high-frequency amplification and reduction
class C4SoundModifierEqualizer : public C4SoundModifier
{
public:
	C4SoundModifierEqualizer(C4PropList *in_props);

public:
	void Update() override;
};

#endif
