// Distributed under the ISC license. See COPYING.
#pragma once

#include <cstdint>
#include <string>

class C4Def;

// Definition lookup and lifecycle operations used by the script linker.
// Standalone scripts pass nullptr and need no game definition registry.
class C4ScriptDefinitions
{
public:
	virtual C4Def *GetByName(const std::string &name) = 0;
	virtual C4Def *GetDef(int32_t index) = 0;
	virtual int32_t GetDefCount() = 0;
	virtual void SortByPriority() = 0;
	virtual void CallEveryDefinition() = 0;
	virtual void ResetIncludeDependencies() = 0;

protected:
	~C4ScriptDefinitions() = default;
};
