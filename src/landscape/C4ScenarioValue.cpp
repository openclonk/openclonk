// Distributed under the ISC license. See COPYING.
#include "C4Include.h"
#include "lib/StdAdaptors.h"
#include "landscape/C4Scenario.h"
#include "lib/C4Random.h"

C4SVal::C4SVal(int32_t std, int32_t rnd, int32_t min, int32_t max)
		: Std(std), Rnd(rnd), Min(min), Max(max)
{
}

void C4SVal::Set(int32_t std, int32_t rnd, int32_t min, int32_t max)
{
	Std=std; Rnd=rnd; Min=min; Max=max;
}

void C4SVal::SetConstant(int32_t val)
{
	// Set to constant value and ensure limits allow it
	Std = val;
	Rnd = 0;
	Min = std::min<int32_t>(Min, val);
	Max = std::max<int32_t>(Max, val);
}

int32_t C4SVal::Evaluate() const
{
	return Evaluate(SynchronizedRandom());
}

int32_t C4SVal::Evaluate(C4RandomStream &stream) const
{
	return Clamp<int32_t>(Std + stream.Draw(2 * Rnd + 1) - Rnd, Min, Max);
}

void C4SVal::Default()
{
	Set();
}

void C4SVal::CompileFunc(StdCompiler *pComp)
{
	pComp->Value(mkDefaultAdapt(Std, 0));
	if (!pComp->Separator()) return;
	pComp->Value(mkDefaultAdapt(Rnd, 0));
	if (!pComp->Separator()) return;
	pComp->Value(mkDefaultAdapt(Min, 0));
	if (!pComp->Separator()) return;
	pComp->Value(mkDefaultAdapt(Max, 100));
}
