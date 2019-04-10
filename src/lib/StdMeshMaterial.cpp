/*
 * OpenClonk, http://www.openclonk.org
 *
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

#include "C4Include.h"
#include "game/C4GraphicsSystem.h"
#include "game/C4Application.h"
#include <format>
#include "C4ForbidLibraryCompilation.h"
#include "lib/StdMeshMaterial.h"

#include "lib/StdMeshUpdate.h"
#include "graphics/C4DrawGL.h"
#include "graphics/C4Shader.h"

#ifdef WITH_GLIB
#include <glib.h>
#endif

namespace
{
	// String <-> Enum assocation
	template<typename EnumType>
	struct Enumerator
	{
		const char* Name;
		EnumType Value;
	};

	// Define a name for a sequence of enums
	template<int Num, typename EnumType>
	struct EnumeratorShortcut
	{
		const char* Name;
		EnumType Values[Num];
	};

	const Enumerator<StdMeshMaterialShaderParameter::Auto> ShaderParameterAutoEnumerators[] =
	{
		{ nullptr, static_cast<StdMeshMaterialShaderParameter::Auto>(0) }
	};

	const Enumerator<StdMeshMaterialTextureUnit::TexAddressModeType> TexAddressModeEnumerators[] =
	{
		{ "wrap", StdMeshMaterialTextureUnit::AM_Wrap },
		{ "clamp", StdMeshMaterialTextureUnit::AM_Clamp },
		{ "mirror", StdMeshMaterialTextureUnit::AM_Mirror },
		{ "border", StdMeshMaterialTextureUnit::AM_Border },
		{ nullptr, static_cast<StdMeshMaterialTextureUnit::TexAddressModeType>(0) }
	};

	const Enumerator<StdMeshMaterialTextureUnit::FilteringType> FilteringEnumerators[] =
	{
		{ "none", StdMeshMaterialTextureUnit::F_None },
		{ "point", StdMeshMaterialTextureUnit::F_Point },
		{ "linear", StdMeshMaterialTextureUnit::F_Linear },
		{ "anisotropic", StdMeshMaterialTextureUnit::F_Anisotropic },
		{ nullptr, static_cast<StdMeshMaterialTextureUnit::FilteringType>(0) }
	};

	const EnumeratorShortcut<3, StdMeshMaterialTextureUnit::FilteringType> FilteringShortcuts[] =
	{
		{ "none", { StdMeshMaterialTextureUnit::F_Point, StdMeshMaterialTextureUnit::F_Point, StdMeshMaterialTextureUnit::F_None } },
		{ "bilinear", { StdMeshMaterialTextureUnit::F_Linear, StdMeshMaterialTextureUnit::F_Linear, StdMeshMaterialTextureUnit::F_Point } },
		{ "trilinear", { StdMeshMaterialTextureUnit::F_Linear, StdMeshMaterialTextureUnit::F_Linear, StdMeshMaterialTextureUnit::F_Linear } },
		{ "anisotropic", { StdMeshMaterialTextureUnit::F_Anisotropic, StdMeshMaterialTextureUnit::F_Anisotropic, StdMeshMaterialTextureUnit::F_Linear } },
		{ nullptr, { static_cast<StdMeshMaterialTextureUnit::FilteringType>(0), static_cast<StdMeshMaterialTextureUnit::FilteringType>(0), static_cast<StdMeshMaterialTextureUnit::FilteringType>(0) } }
	};

	const Enumerator<StdMeshMaterialTextureUnit::BlendOpType> BlendOpEnumerators[] =
	{
		{ "replace", StdMeshMaterialTextureUnit::BO_Replace },
		{ "add", StdMeshMaterialTextureUnit::BO_Add },
		{ "modulate", StdMeshMaterialTextureUnit::BO_Modulate },
		{ "alpha_blend", StdMeshMaterialTextureUnit::BO_AlphaBlend },
		{ nullptr, static_cast<StdMeshMaterialTextureUnit::BlendOpType>(0) }
	};

	const Enumerator<StdMeshMaterialTextureUnit::BlendOpExType> BlendOpExEnumerators[] =
	{
		{ "source1", StdMeshMaterialTextureUnit::BOX_Source1 },
		{ "source2", StdMeshMaterialTextureUnit::BOX_Source2 },
		{ "modulate", StdMeshMaterialTextureUnit::BOX_Modulate },
		{ "modulate_x2", StdMeshMaterialTextureUnit::BOX_ModulateX2 },
		{ "modulate_x4", StdMeshMaterialTextureUnit::BOX_ModulateX4 },
		{ "add", StdMeshMaterialTextureUnit::BOX_Add },
		{ "add_signed", StdMeshMaterialTextureUnit::BOX_AddSigned },
		{ "add_smooth", StdMeshMaterialTextureUnit::BOX_AddSmooth },
		{ "subtract", StdMeshMaterialTextureUnit::BOX_Subtract },
		{ "blend_diffuse_alpha", StdMeshMaterialTextureUnit::BOX_BlendDiffuseAlpha },
		{ "blend_texture_alpha", StdMeshMaterialTextureUnit::BOX_BlendTextureAlpha },
		{ "blend_current_alpha", StdMeshMaterialTextureUnit::BOX_BlendCurrentAlpha },
		{ "blend_manual", StdMeshMaterialTextureUnit::BOX_BlendManual },
		{ "dotproduct", StdMeshMaterialTextureUnit::BOX_Dotproduct },
		{ "blend_diffuse_colour", StdMeshMaterialTextureUnit::BOX_BlendDiffuseColor },
		{ nullptr, static_cast<StdMeshMaterialTextureUnit::BlendOpExType>(0) }
	};

	const Enumerator<StdMeshMaterialTextureUnit::BlendOpSourceType> BlendOpSourceEnumerators[] =
	{
		{ "src_current", StdMeshMaterialTextureUnit::BOS_Current },
		{ "src_texture", StdMeshMaterialTextureUnit::BOS_Texture },
		{ "src_diffuse", StdMeshMaterialTextureUnit::BOS_Diffuse },
		{ "src_specular", StdMeshMaterialTextureUnit::BOS_Specular },
		{ "src_player_color", StdMeshMaterialTextureUnit::BOS_PlayerColor },
		{ "src_player_colour", StdMeshMaterialTextureUnit::BOS_PlayerColor },
		{ "src_manual", StdMeshMaterialTextureUnit::BOS_Manual },
		{ nullptr, static_cast<StdMeshMaterialTextureUnit::BlendOpSourceType>(0) }
	};

	const Enumerator<StdMeshMaterialTextureUnit::Transformation::XFormType> XFormTypeEnumerators[] =
	{
		{ "scroll_x", StdMeshMaterialTextureUnit::Transformation::XF_SCROLL_X },
		{ "scroll_y", StdMeshMaterialTextureUnit::Transformation::XF_SCROLL_Y },
		{ "rotate", StdMeshMaterialTextureUnit::Transformation::XF_ROTATE },
		{ "scale_x", StdMeshMaterialTextureUnit::Transformation::XF_SCALE_X },
		{ "scale_y", StdMeshMaterialTextureUnit::Transformation::XF_SCALE_Y },
		{ nullptr, static_cast<StdMeshMaterialTextureUnit::Transformation::XFormType>(0) }
	};

	const Enumerator<StdMeshMaterialTextureUnit::Transformation::WaveType> WaveTypeEnumerators[] =
	{
		{ "sine", StdMeshMaterialTextureUnit::Transformation::W_SINE },
		{ "triangle", StdMeshMaterialTextureUnit::Transformation::W_TRIANGLE },
		{ "square", StdMeshMaterialTextureUnit::Transformation::W_SQUARE },
		{ "sawtooth", StdMeshMaterialTextureUnit::Transformation::W_SAWTOOTH },
		{ "inverse_sawtooth", StdMeshMaterialTextureUnit::Transformation::W_INVERSE_SAWTOOTH },
		{ nullptr, static_cast<StdMeshMaterialTextureUnit::Transformation::WaveType>(0) }
	};

	const Enumerator<StdMeshMaterialPass::CullHardwareType> CullHardwareEnumerators[] =
	{
		{ "clockwise", StdMeshMaterialPass::CH_Clockwise },
		{ "anticlockwise", StdMeshMaterialPass::CH_CounterClockwise },
		{ "none", StdMeshMaterialPass::CH_None },
		{ nullptr, static_cast<StdMeshMaterialPass::CullHardwareType>(0) }
	};

	const Enumerator<StdMeshMaterialPass::SceneBlendType> SceneBlendEnumerators[] =
	{
		{ "one", StdMeshMaterialPass::SB_One },
		{ "zero", StdMeshMaterialPass::SB_Zero },
		{ "dest_colour", StdMeshMaterialPass::SB_DestColor },
		{ "src_colour", StdMeshMaterialPass::SB_SrcColor },
		{ "one_minus_dest_colour", StdMeshMaterialPass::SB_OneMinusDestColor },
		{ "one_minus_src_colour", StdMeshMaterialPass::SB_OneMinusSrcColor },
		{ "dest_alpha", StdMeshMaterialPass::SB_DestAlpha },
		{ "src_alpha", StdMeshMaterialPass::SB_SrcAlpha },
		{ "one_minus_dest_alpha", StdMeshMaterialPass::SB_OneMinusDestAlpha },
		{ "one_minus_src_alpha", StdMeshMaterialPass::SB_OneMinusSrcAlpha },
		{ nullptr, static_cast<StdMeshMaterialPass::SceneBlendType>(0) }
	};

	const EnumeratorShortcut<2, StdMeshMaterialPass::SceneBlendType> SceneBlendShortcuts[] =
	{
		{ "add", { StdMeshMaterialPass::SB_One, StdMeshMaterialPass::SB_One } },
		{ "modulate", { StdMeshMaterialPass::SB_DestColor, StdMeshMaterialPass::SB_Zero } },
		{ "colour_blend", { StdMeshMaterialPass::SB_SrcColor, StdMeshMaterialPass::SB_OneMinusSrcColor } },
		{ "alpha_blend", { StdMeshMaterialPass::SB_SrcAlpha, StdMeshMaterialPass::SB_OneMinusSrcAlpha } },
		{ nullptr, { static_cast<StdMeshMaterialPass::SceneBlendType>(0), static_cast<StdMeshMaterialPass::SceneBlendType>(0) } }
	};

	const Enumerator<StdMeshMaterialPass::DepthFunctionType> DepthFunctionEnumerators[] =
	{
		{ "always_fail", StdMeshMaterialPass::DF_AlwaysFail },
		{ "always_pass", StdMeshMaterialPass::DF_AlwaysPass },
		{ "less", StdMeshMaterialPass::DF_Less },
		{ "less_equal", StdMeshMaterialPass::DF_LessEqual },
		{ "equal", StdMeshMaterialPass::DF_Equal },
		{ "not_equal", StdMeshMaterialPass::DF_NotEqual },
		{ "greater_equal", StdMeshMaterialPass::DF_GreaterEqual },
		{ "greater", StdMeshMaterialPass::DF_Greater },
		{ nullptr, static_cast<StdMeshMaterialPass::DepthFunctionType>(0) }
	};
}

StdMeshMaterialError::StdMeshMaterialError(std::string_view message, const char* file, unsigned int line)
{
	Buf = std::format("{}:{}: {}", file, line, message);
}

enum Token
{
	TOKEN_IDTF,
	TOKEN_BRACE_OPEN,
	TOKEN_BRACE_CLOSE,
	TOKEN_COLON,
	TOKEN_EOF
};

class StdMeshMaterialParserCtx
{
public:
	StdMeshMaterialParserCtx(StdMeshMatManager& manager, const char* mat_script, const char* filename, StdMeshMaterialLoader& loader);

	void SkipWhitespace();
	Token Peek(std::string& name);
	Token Advance(std::string& name);
	Token AdvanceNonEOF(std::string& name);
	Token AdvanceRequired(std::string& name, Token expect);
	Token AdvanceRequired(std::string& name, Token expect1, Token expect2);
	int AdvanceInt();
	bool AdvanceIntOptional(int& value);
	float AdvanceFloat();
	bool AdvanceFloatOptional(float& value);
	void AdvanceColor(bool with_alpha, float Color[4]);
	bool AdvanceBoolean();
	template<typename EnumType> EnumType AdvanceEnum(const Enumerator<EnumType>* enumerators);
	template<int Num, typename EnumType> void AdvanceEnums(const Enumerator<EnumType>* enumerators, EnumType enums[Num]);
	template<int Num, typename EnumType> void AdvanceEnums(const Enumerator<EnumType>* enumerators, const EnumeratorShortcut<Num, EnumType>* shortcuts, EnumType enums[Num]);
	void Error(std::string_view message);
	void ErrorUnexpectedIdentifier(std::string_view identifier);
	void WarningNotSupported(const char* identifier);

	// Current parsing data
	unsigned int Line;
	const char* Script;

	StdMeshMatManager& Manager;
	std::string FileName;
	StdMeshMaterialLoader& Loader;
};

class StdMeshMaterialSubLoader
{
public:
	StdMeshMaterialSubLoader();

	template<typename SubT> void Load(StdMeshMaterialParserCtx& ctx, std::vector<SubT>& vec);
private:
	unsigned int CurIndex{0u};
};

StdMeshMaterialParserCtx::StdMeshMaterialParserCtx(StdMeshMatManager& manager, const char* mat_script, const char* filename, StdMeshMaterialLoader& loader):
		Line(1), Script(mat_script), Manager(manager), FileName(filename), Loader(loader)
{
}

void StdMeshMaterialParserCtx::SkipWhitespace()
{
	while (isspace(*Script))
	{
		if (*Script == '\n') ++Line;
		++Script;
	}

	if (*Script == '/')
	{
		if (*(Script+1) == '/')
		{
			Script += 2;
			while (*Script != '\n' && *Script != '\0')
				++Script;
			SkipWhitespace();
		}
		else if (*Script == '*')
		{
			for (Script += 2; *Script != '\0'; ++Script)
				if (*Script == '*' && *(Script+1) == '/')
					break;

			if (*Script == '*')
			{
				Script += 2;
				SkipWhitespace();
			}
		}
	}
}

Token StdMeshMaterialParserCtx::Peek(std::string& name)
{
	SkipWhitespace();

	const char* before = Script;
	Token tok = Advance(name);
	Script = before;
	return tok;
}

Token StdMeshMaterialParserCtx::Advance(std::string& name)
{
	SkipWhitespace();

	switch (*Script)
	{
	case '\0':
		name.clear();
		return TOKEN_EOF;
	case '{':
		++Script;
		name = "{";
		return TOKEN_BRACE_OPEN;
	case '}':
		++Script;
		name = "}";
		return TOKEN_BRACE_CLOSE;
	case ':':
		++Script;
		name = ":";
		return TOKEN_COLON;
	default:
		const char* begin = Script;
		// Advance to next whitespace
		do { ++Script; }
		while (!isspace(*Script) && *Script != '{' && *Script != '}' && *Script != ':');
		name.assign(begin, Script - begin);
		return TOKEN_IDTF;
	}
}

Token StdMeshMaterialParserCtx::AdvanceNonEOF(std::string& name)
{
	Token token = Advance(name);
	if (token == TOKEN_EOF) Error(std::string("Unexpected end of file"));
	return token;
}

Token StdMeshMaterialParserCtx::AdvanceRequired(std::string& name, Token expect)
{
	Token token = AdvanceNonEOF(name);
	// TODO: Explain what was actually expected
	if (token != expect) Error(std::string("'") + name + "' unexpected");
	return token;
}

Token StdMeshMaterialParserCtx::AdvanceRequired(std::string& name, Token expect1, Token expect2)
{
	Token token = AdvanceNonEOF(name);
	// TODO: Explain what was actually expected
	if (token != expect1 && token != expect2)
		Error(std::string("'") + name + "' unexpected");
	return token;
}

int StdMeshMaterialParserCtx::AdvanceInt()
{
	std::string buf;
	AdvanceRequired(buf, TOKEN_IDTF);
	int i;
#ifdef WITH_GLIB
	char* end;
	i = g_ascii_strtoll(buf.c_str(), &end, 10);
	if (*end != '\0')
#else
	if (!(std::istringstream(buf.c_str()) >> i))
#endif
		Error(std::string("Integer value expected"));

	return i;
}

bool StdMeshMaterialParserCtx::AdvanceIntOptional(int& value)
{
	std::string buf;
	Token tok = Peek(buf);

	if (tok == TOKEN_IDTF && isdigit(buf[0]))
	{
		value = AdvanceInt();
		return true;
	}

	return false;
}

float StdMeshMaterialParserCtx::AdvanceFloat()
{
	std::string buf;
	AdvanceRequired(buf, TOKEN_IDTF);
	float f;
#ifdef WITH_GLIB
	char* end;
	f = g_ascii_strtod(buf.c_str(), &end);
	if (*end != '\0')
#else
	if (!(std::istringstream(buf.c_str()) >> f))
#endif
		Error(std::string("Floating point value expected"));
	return f;
}

bool StdMeshMaterialParserCtx::AdvanceFloatOptional(float& value)
{
	std::string buf;
	Token tok = Peek(buf);

	if (tok == TOKEN_IDTF && isdigit(buf[0]))
	{
		value = AdvanceFloat();
		return true;
	}

	return false;
}

void StdMeshMaterialParserCtx::AdvanceColor(bool with_alpha, float Color[4])
{
	Color[0] = AdvanceFloat();
	Color[1] = AdvanceFloat();
	Color[2] = AdvanceFloat();
	if (with_alpha) AdvanceFloatOptional(Color[3]);
}

bool StdMeshMaterialParserCtx::AdvanceBoolean()
{
	std::string buf;
	AdvanceRequired(buf, TOKEN_IDTF);
	if (buf == "on") return true;
	if (buf == "off") return false;
	Error(std::string("Expected either 'on' or 'off', but not '") + buf + "'");
	return false; // Never reached
}

template<typename EnumType>
EnumType StdMeshMaterialParserCtx::AdvanceEnum(const Enumerator<EnumType>* enumerators)
{
	std::string buf;
	AdvanceRequired(buf, TOKEN_IDTF);

	for (const Enumerator<EnumType>* cur = enumerators; cur->Name; ++cur)
		if (buf == cur->Name)
			return cur->Value;

	ErrorUnexpectedIdentifier(buf);
	return EnumType(); // avoid compiler warning
}

template<int Num, typename EnumType>
void StdMeshMaterialParserCtx::AdvanceEnums(const Enumerator<EnumType>* enumerators, EnumType enums[Num])
{
	for (int i = 0; i < Num; ++i)
		enums[i] = AdvanceEnum(enumerators);
}

template<int Num, typename EnumType>
void StdMeshMaterialParserCtx::AdvanceEnums(const Enumerator<EnumType>* enumerators, const EnumeratorShortcut<Num, EnumType>* shortcuts, EnumType enums[Num])
{
	std::string buf;
	AdvanceRequired(buf, TOKEN_IDTF);

	const Enumerator<EnumType>* cenum;
	const EnumeratorShortcut<Num, EnumType>* cshort;

	for (cenum = enumerators; cenum->Name; ++cenum)
		if (buf == cenum->Name)
			break;
	for (cshort = shortcuts; cshort->Name; ++cshort)
		if (buf == cshort->Name)
			break;

	if (!cenum->Name && !cshort->Name)
	{
		ErrorUnexpectedIdentifier(buf);
	}
	else if (!cenum->Name && cshort->Name)
	{
		for (int i = 0; i < Num; ++i)
			enums[i] = cshort->Values[i];
	}
	else if (cenum->Name && (!cshort->Name || Num == 1))
	{
		enums[0] = cenum->Value;
		for (int i = 1; i < Num; ++i)
			enums[i] = AdvanceEnum(enumerators);
	}
	else
	{
		// Both enumerator and shortcut are possible, determine by look-ahead
		const Enumerator<EnumType>* cenum2 = nullptr;
		Token tok = Peek(buf);
		if (tok == TOKEN_IDTF)
		{
			for (cenum2 = enumerators; cenum2->Name; ++cenum2)
				if (buf == cenum2->Name)
					break;
		}

		if (cenum2 && cenum2->Name)
		{
			// The next item is an enumerator, so load as enumerators
			enums[0] = cenum->Value;
			for (int i = 1; i < Num; ++i)
				enums[i] = AdvanceEnum(enumerators);
		}
		else
		{
			// The next item is something else, so load the shortcut
			for (int i = 0; i < Num; ++i)
				enums[i] = cshort->Values[i];
		}
	}
}

void StdMeshMaterialParserCtx::Error(std::string_view message)
{
	throw StdMeshMaterialError(message, FileName.c_str(), Line);
}

void StdMeshMaterialParserCtx::ErrorUnexpectedIdentifier(std::string_view identifier)
{
	Error(std::string("Unexpected identifier: '").append(identifier) + "'");
}

void StdMeshMaterialParserCtx::WarningNotSupported(const char* identifier)
{
	DebugLogF(R"(%s:%d: Warning: "%s" is not supported!)", FileName.c_str(), Line, identifier);
}

StdMeshMaterialSubLoader::StdMeshMaterialSubLoader() = default;

template<typename SubT>
void StdMeshMaterialSubLoader::Load(StdMeshMaterialParserCtx& ctx, std::vector<SubT>& vec)
{
	std::vector<unsigned int> indices;

	std::string token_name;
	Token tok = ctx.AdvanceRequired(token_name, TOKEN_IDTF, TOKEN_BRACE_OPEN);
	if(tok == TOKEN_BRACE_OPEN)
	{
		// Unnamed section, name by running index
		indices.push_back(CurIndex);
		assert(CurIndex <= vec.size());
		if(CurIndex == vec.size())
		{
			vec.push_back(SubT());
			vec.back().Name = std::to_string(CurIndex);
		}

		++CurIndex;
	}
	else
	{
		unsigned int size_before = indices.size();
		for(unsigned int i = 0; i < vec.size(); ++i)
			if(SWildcardMatchEx(vec[i].Name.c_str(), token_name.c_str()))
				indices.push_back(i);

		// Only add new SubSection if no wildcard was given
		if(indices.size() == size_before)
		{
			if(std::strchr(token_name.c_str(), '*') == nullptr && std::strchr(token_name.c_str(), '?') == nullptr)
			{
				indices.push_back(vec.size());
				vec.push_back(SubT());
				vec.back().Name = token_name;
			}
		}

		ctx.AdvanceRequired(token_name, TOKEN_BRACE_OPEN);
	}
	
	if(indices.empty())
	{
		// Section is not used, parse anyway to advance script position
		// This can happen if there is inheritance by a non-matching wildcard
		SubT().Load(ctx);
	}
	else
	{
		// Parse section multiple times in case there is more than one match.
		// Not particularly elegant but working.
		for(unsigned int i = 0; i < indices.size()-1; ++i)
		{
			unsigned int old_line = ctx.Line;
			const char* old_pos = ctx.Script;
			vec[indices[i]].Load(ctx);
			ctx.Line = old_line;
			ctx.Script = old_pos;
		}

		vec[indices.back()].Load(ctx);
	}	
}

void LoadShader(StdMeshMaterialParserCtx& ctx, StdMeshMaterialShaderType type)
{
	std::string token_name;
	std::string name, language;
	ctx.AdvanceRequired(name, TOKEN_IDTF);
	ctx.AdvanceRequired(language, TOKEN_IDTF);
	ctx.AdvanceRequired(token_name, TOKEN_BRACE_OPEN);

	Token token;
	std::string source, code, syntax;
	while ((token = ctx.AdvanceNonEOF(token_name)) == TOKEN_IDTF)
	{
		if(token_name == "source")
		{
			ctx.AdvanceRequired(source, TOKEN_IDTF);
			code = ctx.Loader.LoadShaderCode(source.c_str());
			if(code.size() == 0)
				ctx.Error(std::string("Could not load shader code from '") + source + "'");
		}
		else if(token_name == "syntax")
		{
			ctx.AdvanceRequired(syntax, TOKEN_IDTF);
		}
		else
		{
			ctx.ErrorUnexpectedIdentifier(token_name);
		}
	}

	if (token != TOKEN_BRACE_CLOSE)
		ctx.Error(std::string("'") + token_name.c_str() + "' unexpected");

	ctx.Manager.AddShader(source.c_str(), name.c_str(), language.c_str(), type, code.c_str(), StdMeshMatManager::SMM_ForceReload);
}

StdMeshMaterialShaderParameter::StdMeshMaterialShaderParameter() = default;

StdMeshMaterialShaderParameter::StdMeshMaterialShaderParameter(Type type):
	type(type)
{
	if(type == MATRIX_4X4)
		matrix = new float[16];
}

StdMeshMaterialShaderParameter::StdMeshMaterialShaderParameter(const StdMeshMaterialShaderParameter& other)
{
	CopyDeep(other);
}

StdMeshMaterialShaderParameter::StdMeshMaterialShaderParameter(StdMeshMaterialShaderParameter &&other)
{
	Move(std::move(other));
}

StdMeshMaterialShaderParameter::~StdMeshMaterialShaderParameter()
{
	if(type == MATRIX_4X4)
		delete[] matrix;
}

StdMeshMaterialShaderParameter& StdMeshMaterialShaderParameter::operator=(const StdMeshMaterialShaderParameter& other)
{
	if(this == &other) return *this;

	if(type == MATRIX_4X4)
		delete[] matrix;

	CopyDeep(other);
	return *this;
}

StdMeshMaterialShaderParameter& StdMeshMaterialShaderParameter::operator=(StdMeshMaterialShaderParameter &&other)
{
	if(this == &other) return *this;

	if(type == MATRIX_4X4)
		delete[] matrix;

	Move(std::move(other));
	return *this;
}

void StdMeshMaterialShaderParameter::SetType(Type type)
{
	StdMeshMaterialShaderParameter other(type);
	Move(std::move(other));
}

void StdMeshMaterialShaderParameter::CopyShallow(const StdMeshMaterialShaderParameter& other)
{
	type = other.type;

	switch(type)
	{
	case AUTO:
		a = other.a;
		break;
	case AUTO_TEXTURE_MATRIX:
	case INT:
		i = other.i;
		break;
	case FLOAT4:
		f[3] = other.f[3];
		[[fallthrough]];
	case FLOAT3:
		f[2] = other.f[2];
		[[fallthrough]];
	case FLOAT2:
		f[1] = other.f[1];
		[[fallthrough]];
	case FLOAT:
		f[0] = other.f[0];
		break;
	case MATRIX_4X4:
		matrix = other.matrix;
		break;
	default:
		assert(false);
		break;
	}
}

void StdMeshMaterialShaderParameter::CopyDeep(const StdMeshMaterialShaderParameter& other)
{
	CopyShallow(other);

	if(type == MATRIX_4X4)
	{
		matrix = new float[16];
		for(int i = 0; i < 16; ++i)
			matrix[i] = other.matrix[i];
	}
}

void StdMeshMaterialShaderParameter::Move(StdMeshMaterialShaderParameter &&other)
{
	CopyShallow(other);
	other.type = FLOAT;
}

StdMeshMaterialShaderParameters::StdMeshMaterialShaderParameters() = default;

StdMeshMaterialShaderParameter StdMeshMaterialShaderParameters::LoadConstParameter(StdMeshMaterialParserCtx& ctx)
{
	std::string type_name;
	ctx.AdvanceRequired(type_name, TOKEN_IDTF);
	if(type_name == "int")
	{
		StdMeshMaterialShaderParameter param(StdMeshMaterialShaderParameter::INT);
		param.GetInt() = ctx.AdvanceInt();
		return param;
	}
	else if(type_name == "float")
	{
		StdMeshMaterialShaderParameter param(StdMeshMaterialShaderParameter::FLOAT);
		param.GetFloat() = ctx.AdvanceFloat();
		return param;
	}
	else if(type_name == "float2")
	{
		StdMeshMaterialShaderParameter param(StdMeshMaterialShaderParameter::FLOAT2);
		param.GetFloatv()[0] = ctx.AdvanceFloat();
		param.GetFloatv()[1] = ctx.AdvanceFloat();
		return param;
	}
	else if(type_name == "float3")
	{
		StdMeshMaterialShaderParameter param(StdMeshMaterialShaderParameter::FLOAT2);
		param.GetFloatv()[0] = ctx.AdvanceFloat();
		param.GetFloatv()[1] = ctx.AdvanceFloat();
		param.GetFloatv()[2] = ctx.AdvanceFloat();
		return param;
	}
	else if(type_name == "float4")
	{
		StdMeshMaterialShaderParameter param(StdMeshMaterialShaderParameter::FLOAT2);
		param.GetFloatv()[0] = ctx.AdvanceFloat();
		param.GetFloatv()[1] = ctx.AdvanceFloat();
		param.GetFloatv()[2] = ctx.AdvanceFloat();
		param.GetFloatv()[3] = ctx.AdvanceFloat();
		return param;
	}
	else
	{
		ctx.Error(FormatString(R"(Invalid type: "%s")", type_name.c_str()));
		return StdMeshMaterialShaderParameter();
	}
}

StdMeshMaterialShaderParameter StdMeshMaterialShaderParameters::LoadAutoParameter(StdMeshMaterialParserCtx& ctx)
{
	StdMeshMaterialShaderParameter param(StdMeshMaterialShaderParameter::AUTO);
	param.GetAuto() = ctx.AdvanceEnum(ShaderParameterAutoEnumerators);
	return param;
}

void StdMeshMaterialShaderParameters::Load(StdMeshMaterialParserCtx& ctx)
{
	std::string token_name;
	ctx.AdvanceRequired(token_name, TOKEN_BRACE_OPEN);

	Token token;
	while ((token = ctx.AdvanceNonEOF(token_name)) == TOKEN_IDTF)
	{
		if(token_name == "param_named")
		{
			std::string param_name;
			ctx.AdvanceRequired(param_name, TOKEN_IDTF);
			NamedParameters.push_back(std::make_pair(std::string(param_name), LoadConstParameter(ctx)));
		}
		else if(token_name == "param_named_auto")
		{
			std::string param_name;
			ctx.AdvanceRequired(param_name, TOKEN_IDTF);
			NamedParameters.push_back(std::make_pair(std::string(param_name), LoadAutoParameter(ctx)));
		}
		else
		{
			ctx.ErrorUnexpectedIdentifier(token_name);
		}
	}

	if (token != TOKEN_BRACE_CLOSE)
		ctx.Error(std::string("'") + token_name.c_str() + "' unexpected");
}

StdMeshMaterialShaderParameter& StdMeshMaterialShaderParameters::AddParameter(const char* name, StdMeshMaterialShaderParameter::Type type)
{
	NamedParameters.push_back(std::make_pair(std::string(name), StdMeshMaterialShaderParameter(type)));
	return NamedParameters.back().second;
}

StdMeshMaterialProgram::StdMeshMaterialProgram(const char* name, const StdMeshMaterialShader* fragment_shader, const StdMeshMaterialShader* vertex_shader, const StdMeshMaterialShader* geometry_shader):
	Name(name), FragmentShader(fragment_shader), VertexShader(vertex_shader), GeometryShader(geometry_shader)
{
	assert(FragmentShader != nullptr);
	assert(VertexShader != nullptr);
	// Geometry shader is optional (and not even implemented at the moment!)
}

bool StdMeshMaterialProgram::AddParameterNames(const StdMeshMaterialShaderParameters& parameters)
{
	// TODO: This is O(n^2) -- not optimal!
	bool added = false;
	for (const auto & NamedParameter : parameters.NamedParameters)
	{
		const std::vector<std::string>::const_iterator iter = std::find(ParameterNames.begin(), ParameterNames.end(), NamedParameter.first);
		if (iter == ParameterNames.end())
		{
			ParameterNames.push_back(NamedParameter.first);
			added = true;
		}
	}

	return added;
}

namespace
{
	void FillMeshShaderUniformsAndAttributes(const std::vector<std::string>& parameter_names,
		std::vector<const char*>& uniformNames, std::vector<const char*>& attributeNames)
	{
#ifndef USE_CONSOLE
		uniformNames.resize(C4SSU_Count + parameter_names.size() + 1);
		uniformNames[C4SSU_ProjectionMatrix] = "projectionMatrix";
		uniformNames[C4SSU_ModelViewMatrix] = "modelviewMatrix";
		uniformNames[C4SSU_NormalMatrix] = "normalMatrix";
		uniformNames[C4SSU_ClrMod] = "clrMod";
		uniformNames[C4SSU_Gamma] = "gamma";
		uniformNames[C4SSU_Resolution] = "resolution";
		uniformNames[C4SSU_BaseTex] = "baseTex"; // unused
		uniformNames[C4SSU_OverlayTex] = "overlayTex"; // unused
		uniformNames[C4SSU_OverlayClr] = "oc_PlayerColor";
		uniformNames[C4SSU_LightTex] = "lightTex";
		uniformNames[C4SSU_LightTransform] = "lightTransform";
		uniformNames[C4SSU_NormalTex] = "normalTex"; // unused
		uniformNames[C4SSU_AmbientTex] = "ambientTex";
		uniformNames[C4SSU_AmbientTransform] = "ambientTransform";
		uniformNames[C4SSU_AmbientBrightness] = "ambientBrightness";
		uniformNames[C4SSU_AmbientColor] = "ambientColor";
		uniformNames[C4SSU_MaterialAmbient] = "materialAmbient";
		uniformNames[C4SSU_MaterialDiffuse] = "materialDiffuse";
		uniformNames[C4SSU_MaterialSpecular] = "materialSpecular";
		uniformNames[C4SSU_MaterialEmission] = "materialEmission";
		uniformNames[C4SSU_MaterialShininess] = "materialShininess";
		uniformNames[C4SSU_Bones] = "bones";
		uniformNames[C4SSU_CullMode] = "cullMode";
		uniformNames[C4SSU_FrameCounter] = "frameCounter";
		for (unsigned int i = 0; i < parameter_names.size(); ++i)
			uniformNames[C4SSU_Count + i] = parameter_names[i].c_str();
		uniformNames[C4SSU_Count + parameter_names.size()] = nullptr;
		attributeNames.resize(C4SSA_Count + 1);
		attributeNames[C4SSA_Position] = "oc_Position";
		attributeNames[C4SSA_Normal] = "oc_Normal";
		attributeNames[C4SSA_TexCoord] = "oc_TexCoord";
		attributeNames[C4SSA_Color] = "oc_Color"; // unused
		attributeNames[C4SSA_BoneIndices0] = "oc_BoneIndices0";
		attributeNames[C4SSA_BoneIndices1] = "oc_BoneIndices1";
		attributeNames[C4SSA_BoneWeights0] = "oc_BoneWeights0";
		attributeNames[C4SSA_BoneWeights1] = "oc_BoneWeights1";
		attributeNames[C4SSA_Count] = nullptr;
#else
		(void)parameter_names;
		uniformNames.push_back(nullptr);
		attributeNames.push_back(nullptr);
#endif
	}
}

bool StdMeshMaterialProgram::CompileShaderWithLoader(StdMeshMaterialLoader& loader, C4Shader& shader, int ssc) const
{
	shader.Clear();
	shader.ClearSlices();
	// Add standard slices
	loader.AddShaderSlices(shader, ssc);
	// Add our slices
	shader.AddVertexSlices(VertexShader->GetFilename(), VertexShader->GetCode(), VertexShader->GetFilename());
	shader.AddFragmentSlices(FragmentShader->GetFilename(), FragmentShader->GetCode(), FragmentShader->GetFilename());
	std::vector<const char*> uniformNames;
	std::vector<const char*> attributeNames;
	FillMeshShaderUniformsAndAttributes(ParameterNames, uniformNames, attributeNames);
	// Compile the shader
	std::string name(Name);
#ifndef USE_CONSOLE
	if (ssc != 0) name += ":";
	if (ssc & C4SSC_LIGHT) name += "Light";
	if (ssc & C4SSC_MOD2) name += "Mod2";
	if (ssc & C4SSC_NO_BONES) name += "NoBones";
	else if (ssc & C4SSC_BONES_4) name += "Bones4";
#endif
	return shader.Init(name.c_str(), &uniformNames[0], &attributeNames[0]);
}

std::shared_ptr<C4Shader> StdMeshMaterialProgram::CompileVariantFromBaseSlices(int ssc) const
{
#ifndef USE_CONSOLE
	const bool script_shaders_empty = C4Application::Instance().GraphicsSystem.ScriptShader.IsEmpty();
	std::string cache_key;
	if (script_shaders_empty)
	{
		cache_key.reserve(512);
		cache_key += std::to_string(ssc);
		cache_key.push_back('\0');
		for (const auto& s : BaseSlices)
		{
			cache_key += s.Text;
			cache_key.push_back('\0');
		}
		cache_key += VertexShader->GetCode();
		cache_key.push_back('\0');
		cache_key += FragmentShader->GetCode();
		cache_key.push_back('\0');
		for (const auto& p : ParameterNames)
		{
			cache_key += p;
			cache_key.push_back('\0');
		}
		if (auto cached = C4Application::Instance().GraphicsSystem.MeshMaterialManager.FindCachedShader(cache_key))
			return cached;
	}

	auto shader = std::make_shared<C4Shader>();
	shader->AddDefine("OPENCLONK");
	shader->AddDefine("OC_MESH");
	if (ssc & C4SSC_MOD2) shader->AddDefine("OC_CLRMOD_MOD2");
	if (ssc & C4SSC_LIGHT) shader->AddDefine("OC_DYNAMIC_LIGHT");
	if (ssc & C4SSC_NO_BONES) shader->AddDefine("OC_NO_BONES");
	if (ssc & C4SSC_BONES_4) shader->AddDefine("OC_MAX_BONES_4");
	if (ssc & C4SSC_BASE) shader->AddDefine("OC_HAVE_BASE");
	if (ssc & C4SSC_OVERLAY) shader->AddDefine("OC_HAVE_OVERLAY");
	for (const auto& s : BaseSlices)
		shader->AddFragmentSlices(s.What.c_str(), s.Text.c_str(), s.Source.c_str(), s.SourceTime);
	shader->SetScriptCategories({"Common", "Object"});
	shader->AddVertexSlices(VertexShader->GetFilename(), VertexShader->GetCode(), VertexShader->GetFilename());
	shader->AddFragmentSlices(FragmentShader->GetFilename(), FragmentShader->GetCode(), FragmentShader->GetFilename());

	std::vector<const char*> uniformNames;
	std::vector<const char*> attributeNames;
	FillMeshShaderUniformsAndAttributes(ParameterNames, uniformNames, attributeNames);

	std::string name(Name);
	if (ssc != 0) name += ":";
	if (ssc & C4SSC_LIGHT) name += "Light";
	if (ssc & C4SSC_MOD2) name += "Mod2";
	if (ssc & C4SSC_NO_BONES) name += "NoBones";
	else if (ssc & C4SSC_BONES_4) name += "Bones4";
	if (!shader->Init(name.c_str(), &uniformNames[0], &attributeNames[0]))
		return nullptr;

	if (script_shaders_empty)
		C4Application::Instance().GraphicsSystem.MeshMaterialManager.CacheShader(cache_key, shader);
	return shader;
#else
	(void)ssc;
	return nullptr;
#endif
}

bool StdMeshMaterialProgram::Compile(StdMeshMaterialLoader& loader)
{
#ifndef USE_CONSOLE
	for (size_t i = 0; i < NumShaderVariants; ++i)
	{
		Shaders[i].reset();
		CompileFailed[i] = false;
	}
	const char* vcode = VertexShader ? VertexShader->GetCode() : nullptr;
	HasBoneVariants = vcode && (std::strstr(vcode, "OC_NO_BONES") != nullptr || std::strstr(vcode, "OC_MAX_BONES_4") != nullptr);

	BaseSlices.clear();
	HasBaseSlices = loader.CaptureBaseShaderSlices(BaseSlices);
	if (HasBaseSlices)
	{
		// Compile only the base variant (ssc=0) upfront to validate shader/driver compatibility
		// (e.g. LowMaxVertexUniformCount fallback). Mod2/Light/Bones4/NoBones variants compile lazily
		// on first draw and hit the cross-round CompiledShaderCache on subsequent rounds.
		Shaders[0] = CompileVariantFromBaseSlices(0);
		if (!Shaders[0])
		{
			CompileFailed[0] = true;
			return false;
		}
		return true;
	}
	// Fallback for custom loaders without base slice capture: compile all variants eagerly.
	const int bone_flags[3] = { 0, C4SSC_BONES_4, C4SSC_NO_BONES };
	const int num_tiers = HasBoneVariants ? 3 : 1;
	for (int b = 0; b < num_tiers; ++b)
	{
		for (int m = 0; m < 4; ++m)
		{
			const int idx = b * 4 + m;
			int ssc = bone_flags[b];
			if (m & 1) ssc |= C4SSC_MOD2;
			if (m & 2) ssc |= C4SSC_LIGHT;
			auto sh = std::make_shared<C4Shader>();
			if (!CompileShaderWithLoader(loader, *sh, ssc))
				return false;
			Shaders[idx] = std::move(sh);
		}
	}
#else
	(void)loader;
#endif
	return true;
}

const C4Shader* StdMeshMaterialProgram::GetShader(int ssc) const
{
#ifndef USE_CONSOLE
	int index = 0;
	if (ssc & C4SSC_MOD2) index += 1;
	if (ssc & C4SSC_LIGHT) index += 2;
	if (HasBoneVariants)
	{
		if (ssc & C4SSC_NO_BONES) index += 8;
		else if (ssc & C4SSC_BONES_4) index += 4;
	}

	assert(index >= 0 && static_cast<size_t>(index) < NumShaderVariants);
	if (!Shaders[index] && HasBaseSlices && !CompileFailed[index])
	{
		const int bone_flags[3] = { 0, C4SSC_BONES_4, C4SSC_NO_BONES };
		const int variant_ssc = bone_flags[index / 4]
			| ((index & 1) ? C4SSC_MOD2 : 0)
			| ((index & 2) ? C4SSC_LIGHT : 0);
		Shaders[index] = CompileVariantFromBaseSlices(variant_ssc);
		if (!Shaders[index])
		{
			CompileFailed[index] = true;
			LogF("  gl: Failed to lazily compile mesh shader variant %s (ssc=%d), falling back to base shader", Name.c_str(), variant_ssc);
		}
	}
	if (!Shaders[index] && index != 0)
		return Shaders[0].get();
	return Shaders[index].get();
#else
	(void)ssc;
	return nullptr;
#endif
}

int StdMeshMaterialProgram::GetParameterIndex(const char* name) const
{
#ifndef USE_CONSOLE
	std::vector<std::string>::const_iterator iter = std::find(ParameterNames.begin(), ParameterNames.end(), name);
	if(iter == ParameterNames.end()) return -1;
	return C4SSU_Count + std::distance(ParameterNames.begin(), iter);
#else
	return -1;
#endif
}

double StdMeshMaterialTextureUnit::Transformation::GetWaveXForm(double t) const
{
	assert(TransformType == T_WAVE_XFORM);
	const double val = fmod(WaveXForm.Frequency * t + WaveXForm.Phase, 1.0);
	switch (WaveXForm.Wave)
	{
	case W_SINE: return WaveXForm.Base + WaveXForm.Amplitude*0.5*(1.0 + sin(val * 2.0 * M_PI));
	case W_TRIANGLE: if (val < 0.5) return WaveXForm.Base + WaveXForm.Amplitude*2.0*val; else return WaveXForm.Base + WaveXForm.Amplitude*2.0*(1.0 - val);
	case W_SQUARE: if (val < 0.5) return WaveXForm.Base; else return WaveXForm.Base + WaveXForm.Amplitude;
	case W_SAWTOOTH: return WaveXForm.Base + WaveXForm.Amplitude*val;
	case W_INVERSE_SAWTOOTH: return WaveXForm.Base + WaveXForm.Amplitude*(1.0-val);
	default: assert(false); return 0.0;
	}
}

StdMeshMaterialTextureUnit::Tex::Tex(std::unique_ptr<C4Surface> Surface)
	: RefCount(1), Surf(std::move(Surface))
{
}

StdMeshMaterialTextureUnit::Tex::Tex(std::string file_path, StdBuf raw_bytes, std::string ext, std::string texname)
	: RefCount(1), LazyFilePath(std::move(file_path)), LazyRawBytes(std::move(raw_bytes)), LazyExt(std::move(ext)), TexName(std::move(texname))
{
}

StdMeshMaterialTextureUnit::Tex::~Tex()
{
	assert(RefCount == 0);
}

const C4TexRef &StdMeshMaterialTextureUnit::Tex::EnsureLoaded()
{
	if (!Surf)
	{
		C4DecodedImage decoded;
		bool ok = false;
		if (!LazyRawBytes.isNull())
		{
			ok = C4Surface::DecodeImageFromMemory(static_cast<const uint8_t *>(LazyRawBytes.getData()), LazyRawBytes.getSize(), LazyExt.c_str(), decoded);
			LazyRawBytes.Clear();
		}
		else if (!LazyFilePath.empty())
		{
			ok = C4Surface::DecodeImageFromFile(LazyFilePath.c_str(), LazyExt.c_str(), decoded);
			LazyFilePath.clear();
		}
		auto sfc = std::make_unique<C4Surface>();
		if (ok && decoded.Wdt > 0 && decoded.Hgt > 0)
		{
			if (decoded.Wdt != decoded.Hgt)
				LogF("Warning: mesh texture '%s' is not quadratic (%dx%d)", TexName.c_str(), decoded.Wdt, decoded.Hgt);
			ok = sfc->CreateFromPixels(decoded.Wdt, decoded.Hgt, C4SF_MipMap, decoded.Pixels.get());
		}
		else
		{
			ok = false;
		}
		if (!ok || !sfc->texture)
		{
			LogF("Warning: failed to lazy-load mesh texture '%s'", TexName.c_str());
			uint32_t fallback_px = 0xffffffff;
			sfc->CreateFromPixels(1, 1, C4SF_MipMap, &fallback_px);
		}
		Surf = std::move(sfc);
		GlParamsApplied = false;
	}
	return *Surf->texture;
}

StdMeshMaterialTextureUnit::TexPtr::TexPtr(std::unique_ptr<C4Surface> Surface)
		: pTex(new Tex(std::move(Surface)))
{
}

StdMeshMaterialTextureUnit::TexPtr::TexPtr(std::string file_path, StdBuf raw_bytes, std::string ext, std::string texname)
		: pTex(new Tex(std::move(file_path), std::move(raw_bytes), std::move(ext), std::move(texname)))
{
}

StdMeshMaterialTextureUnit::TexPtr::TexPtr(const TexPtr& other)
		: pTex(other.pTex)
{
	++pTex->RefCount;
}

StdMeshMaterialTextureUnit::TexPtr::~TexPtr()
{
	if(!--pTex->RefCount)
		delete pTex;
}

StdMeshMaterialTextureUnit::TexPtr& StdMeshMaterialTextureUnit::TexPtr::operator=(const TexPtr& other)
{
	if(&other == this) return *this;

	if(!--pTex->RefCount)
		delete pTex;

	pTex = other.pTex;
	++pTex->RefCount;

	return *this;
}

StdMeshMaterialTextureUnit::StdMeshMaterialTextureUnit()
{
	TexBorderColor[0] = TexBorderColor[1] = TexBorderColor[2] = 0.0f; TexBorderColor[3] = 1.0f;
	Filtering[0] = Filtering[1] = F_Linear; Filtering[2] = F_Point;
	ColorOpSources[0] = BOS_Current; ColorOpSources[1] = BOS_Texture;
	AlphaOpSources[0] = BOS_Current; AlphaOpSources[1] = BOS_Texture;
	ColorOpManualColor1[0] = ColorOpManualColor1[1] = ColorOpManualColor1[2] = AlphaOpManualAlpha1 = 0.0f;
	ColorOpManualColor2[0] = ColorOpManualColor2[1] = ColorOpManualColor2[2] = AlphaOpManualAlpha2 = 0.0f;
}

void StdMeshMaterialTextureUnit::LoadTexture(StdMeshMaterialParserCtx& ctx, const char* texname)
{
	std::string lazy_path, lazy_ext;
	StdBuf lazy_raw;
	if (ctx.Loader.LoadTextureLazy(texname, lazy_path, lazy_raw, lazy_ext))
	{
		Textures.emplace_back(std::move(lazy_path), std::move(lazy_raw), std::move(lazy_ext), texname ? texname : "");
		return;
	}
	std::unique_ptr<C4Surface> surface = ctx.Loader.LoadTexture(texname);
	if (!surface.get())
		ctx.Error(std::string("Could not load texture '") + texname + "'");

	if (surface->Wdt != surface->Hgt)
		ctx.Error(std::string("Texture '") + texname + "' is not quadratic");

	Textures.emplace_back(std::move(surface));
}

void StdMeshMaterialTextureUnit::Load(StdMeshMaterialParserCtx& ctx)
{
	Token token;
	std::string token_name;
	while ((token = ctx.AdvanceNonEOF(token_name)) == TOKEN_IDTF)
	{
		if (token_name == "texture")
		{
			Textures.clear();
			ctx.AdvanceRequired(token_name, TOKEN_IDTF);
			LoadTexture(ctx, token_name.c_str());
		}
		else if (token_name == "anim_texture")
		{
			Textures.clear();

			std::string base_name;
			ctx.AdvanceRequired(base_name, TOKEN_IDTF);

			int num_frames;
			if (ctx.AdvanceIntOptional(num_frames))
			{
				const char* data = base_name.c_str();
				const char* sep = strrchr(data, '.');
				for (int i = 0; i < num_frames; ++i)
				{
					std::string buf;
					if (sep)
						buf = std::format("{}_{}.{}", std::string_view(data, sep - data), i, sep + 1);
					else
						buf = std::format("{}_{}", data, i);

					LoadTexture(ctx, buf.c_str());
				}

				Duration = ctx.AdvanceFloat();
			}
			else
			{
				LoadTexture(ctx, base_name.c_str());
				while (!ctx.AdvanceFloatOptional(Duration))
				{
					ctx.AdvanceRequired(token_name, TOKEN_IDTF);
					LoadTexture(ctx, token_name.c_str());
				}
			}
		}
		else if (token_name == "tex_address_mode")
		{
			TexAddressMode = ctx.AdvanceEnum(TexAddressModeEnumerators);
		}
		else if (token_name == "tex_border_colour")
		{
			ctx.AdvanceColor(true, TexBorderColor);
		}
		else if (token_name == "filtering")
		{
			ctx.AdvanceEnums<3, StdMeshMaterialTextureUnit::FilteringType>(FilteringEnumerators, FilteringShortcuts, Filtering);
			if (Filtering[0] == F_None || Filtering[1] == F_None)
				ctx.Error(std::string("'none' is only valid for the mip filter"));
			if (Filtering[2] == F_Anisotropic)
				ctx.Error(std::string("'anisotropic' is not a valid mip filter"));
		}
		else if (token_name == "colour_op")
		{
			BlendOpType ColorOp = ctx.AdvanceEnum(BlendOpEnumerators);
			switch (ColorOp)
			{
			case BO_Replace:
				ColorOpEx = BOX_Source1;
				break;
			case BO_Add:
				ColorOpEx = BOX_Add;
				break;
			case BO_Modulate:
				ColorOpEx = BOX_Modulate;
				break;
			case BO_AlphaBlend:
				ColorOpEx = BOX_BlendTextureAlpha;
				break;
			}

			ColorOpSources[0] = BOS_Texture;
			ColorOpSources[1] = BOS_Current;
		}
		else if (token_name == "colour_op_ex")
		{
			ColorOpEx = ctx.AdvanceEnum(BlendOpExEnumerators);
			ColorOpSources[0] = ctx.AdvanceEnum(BlendOpSourceEnumerators);
			ColorOpSources[1] = ctx.AdvanceEnum(BlendOpSourceEnumerators);
			if (ColorOpEx == BOX_BlendManual) ColorOpManualFactor = ctx.AdvanceFloat();
			if (ColorOpSources[0] == BOS_Manual) ctx.AdvanceColor(false, ColorOpManualColor1);
			if (ColorOpSources[1] == BOS_Manual) ctx.AdvanceColor(false, ColorOpManualColor2);
		}
		else if (token_name == "alpha_op_ex")
		{
			AlphaOpEx = ctx.AdvanceEnum(BlendOpExEnumerators);
			AlphaOpSources[0] = ctx.AdvanceEnum(BlendOpSourceEnumerators);
			AlphaOpSources[1] = ctx.AdvanceEnum(BlendOpSourceEnumerators);
			if (AlphaOpEx == BOX_BlendManual) AlphaOpManualFactor = ctx.AdvanceFloat();
			if (AlphaOpSources[0] == BOS_Manual) AlphaOpManualAlpha1 = ctx.AdvanceFloat();
			if (AlphaOpSources[1] == BOS_Manual) AlphaOpManualAlpha2 = ctx.AdvanceFloat();
		}
		else if (token_name == "scroll")
		{
			Transformation trans;
			trans.TransformType = Transformation::T_SCROLL;
			trans.Scroll.X = ctx.AdvanceFloat();
			trans.Scroll.Y = ctx.AdvanceFloat();
			Transformations.push_back(trans);
		}
		else if (token_name == "scroll_anim")
		{
			Transformation trans;
			trans.TransformType = Transformation::T_SCROLL_ANIM;
			trans.ScrollAnim.XSpeed = ctx.AdvanceFloat();
			trans.ScrollAnim.YSpeed = ctx.AdvanceFloat();
			Transformations.push_back(trans);
		}
		else if (token_name == "rotate")
		{
			Transformation trans;
			trans.TransformType = Transformation::T_ROTATE;
			trans.Rotate.Angle = ctx.AdvanceFloat();
			Transformations.push_back(trans);
		}
		else if (token_name == "rotate_anim")
		{
			Transformation trans;
			trans.TransformType = Transformation::T_ROTATE_ANIM;
			trans.RotateAnim.RevsPerSec = ctx.AdvanceFloat();
			Transformations.push_back(trans);
		}
		else if (token_name == "scale")
		{
			Transformation trans;
			trans.TransformType = Transformation::T_SCALE;
			trans.Scale.X = ctx.AdvanceFloat();
			trans.Scale.Y = ctx.AdvanceFloat();
			Transformations.push_back(trans);
		}
		else if (token_name == "transform")
		{
			Transformation trans;
			trans.TransformType = Transformation::T_TRANSFORM;
			for (float & i : trans.Transform.M)
				i = ctx.AdvanceFloat();
			Transformations.push_back(trans);
		}
		else if (token_name == "wave_xform")
		{
			Transformation trans;
			trans.TransformType = Transformation::T_WAVE_XFORM;
			trans.WaveXForm.XForm = ctx.AdvanceEnum(XFormTypeEnumerators);
			trans.WaveXForm.Wave = ctx.AdvanceEnum(WaveTypeEnumerators);
			trans.WaveXForm.Base = ctx.AdvanceFloat();
			trans.WaveXForm.Frequency = ctx.AdvanceFloat();
			trans.WaveXForm.Phase = ctx.AdvanceFloat();
			trans.WaveXForm.Amplitude = ctx.AdvanceFloat();
			Transformations.push_back(trans);
		}
		else
			ctx.ErrorUnexpectedIdentifier(token_name);
	}

	if (token != TOKEN_BRACE_CLOSE)
		ctx.Error(std::string("'") + token_name.c_str() + "' unexpected");
}

StdMeshMaterialPass::ProgramInstance::ProgramInstance(const StdMeshMaterialProgram* program, const ShaderInstance* fragment_instance, const ShaderInstance* vertex_instance, const ShaderInstance* geometry_instance):
	Program(program)
{
	// Consistency check
	assert(Program->GetFragmentShader() == fragment_instance->Shader);
	assert(Program->GetVertexShader() == vertex_instance->Shader);
	assert(Program->GetGeometryShader() == geometry_instance->Shader);

	// Load instance parameters, i.e. connect parameter values with uniform index
	LoadParameterRefs(fragment_instance);
	LoadParameterRefs(vertex_instance);
	LoadParameterRefs(geometry_instance);
}

void StdMeshMaterialPass::ProgramInstance::LoadParameterRefs(const ShaderInstance* instance)
{
	for(const auto & NamedParameter : instance->Parameters.NamedParameters)
	{
		const int index = Program->GetParameterIndex(NamedParameter.first.c_str());
		assert(index != -1);

		const std::vector<ParameterRef>::const_iterator parameter_iter =
			std::find_if(Parameters.begin(), Parameters.end(), [index](const ParameterRef& ref) { return ref.UniformIndex == index; });
		if(parameter_iter != Parameters.end())
		{
			// TODO: Check that the current parameter has the same value as the found one
			continue;
		}
		else
		{
			ParameterRef ref;
			ref.Parameter = &NamedParameter.second;
			ref.UniformIndex = index;
			Parameters.push_back(ref);
		}
	}
}

StdMeshMaterialPass::StdMeshMaterialPass()
{
	Ambient[0]  = Ambient[1]  = Ambient[2]  = 1.0f; Ambient[3]  = 1.0f;
	Diffuse[0]  = Diffuse[1]  = Diffuse[2]  = 1.0f; Diffuse[3]  = 1.0f;
	Specular[0] = Specular[1] = Specular[2] = 0.0f; Specular[3] = 0.0f;
	Emissive[0] = Emissive[1] = Emissive[2] = 0.0f; Emissive[3] = 0.0f;
	Shininess = 0.0f;
	SceneBlendFactors[0] = SB_One; SceneBlendFactors[1] = SB_Zero;
	AlphaRejectionFunction = DF_AlwaysPass; AlphaRejectionValue = 0.0f;
	AlphaToCoverage = false;
	VertexShader.Shader = FragmentShader.Shader = GeometryShader.Shader = nullptr;
}

void StdMeshMaterialPass::LoadShaderRef(StdMeshMaterialParserCtx& ctx, StdMeshMaterialShaderType type)
{
	std::string program_name, token;
	ctx.AdvanceRequired(program_name, TOKEN_IDTF);

	ShaderInstance* cur_shader;
	const StdMeshMaterialShader* shader;
	const char* shader_type_name;

	switch(type)
	{
	case SMMS_FRAGMENT:
		cur_shader = &FragmentShader;
		shader = ctx.Manager.GetFragmentShader(program_name.c_str());
		shader_type_name = "fragment";
		break;
	case SMMS_VERTEX:
		cur_shader = &VertexShader;
		shader = ctx.Manager.GetVertexShader(program_name.c_str());
		shader_type_name = "vertex";
		break;
	case SMMS_GEOMETRY:
		cur_shader = &GeometryShader;
		shader = ctx.Manager.GetGeometryShader(program_name.c_str());
		shader_type_name = "geometry";
		break;
	default: // can't happen
		assert(0);
		return;
	}

	if(cur_shader->Shader != nullptr)
		ctx.Error(std::format("There is already a {} shader in this pass", shader_type_name));
	if(!shader)
		ctx.Error(std::format("There is no such {} shader with name {}", shader_type_name, program_name));

	cur_shader->Shader = shader;
	cur_shader->Parameters.Load(ctx);
}

void StdMeshMaterialPass::Load(StdMeshMaterialParserCtx& ctx)
{
	Token token;
	std::string token_name;
	StdMeshMaterialSubLoader texture_unit_loader;
	while ((token = ctx.AdvanceNonEOF(token_name)) == TOKEN_IDTF)
	{
		if (token_name == "texture_unit")
		{
			texture_unit_loader.Load(ctx, TextureUnits);
		}
		else if (token_name == "ambient")
		{
			ctx.AdvanceColor(true, Ambient);
		}
		else if (token_name == "diffuse")
		{
			ctx.AdvanceColor(true, Diffuse);
		}
		else if (token_name == "specular")
		{
			Specular[0] = ctx.AdvanceFloat();
			Specular[1] = ctx.AdvanceFloat();
			Specular[2] = ctx.AdvanceFloat();

			// The fourth argument is optional, not the fifth:
			float specular3 = ctx.AdvanceFloat();

			float shininess;
			if (ctx.AdvanceFloatOptional(shininess))
			{
				Specular[3] = specular3;
				Shininess = shininess;
			}
			else
			{
				Shininess = specular3;
			}
		}
		else if (token_name == "emissive")
		{
			ctx.AdvanceColor(true, Emissive);
		}
		else if (token_name == "depth_check")
		{
			DepthCheck = ctx.AdvanceBoolean();
		}
		else if (token_name == "depth_write")
		{
			DepthWrite = ctx.AdvanceBoolean();
		}
		else if (token_name == "cull_hardware")
		{
			CullHardware = ctx.AdvanceEnum(CullHardwareEnumerators);
		}
		else if (token_name == "scene_blend")
		{
			ctx.AdvanceEnums<2, StdMeshMaterialPass::SceneBlendType>(SceneBlendEnumerators, SceneBlendShortcuts, SceneBlendFactors);
		}
		else if (token_name == "scene_blend_op")
		{
			std::string op;
			ctx.AdvanceRequired(op, TOKEN_IDTF);
			ctx.WarningNotSupported(token_name.c_str());
		}
		else if (token_name == "alpha_rejection")
		{
			AlphaRejectionFunction = ctx.AdvanceEnum(DepthFunctionEnumerators);
			if (AlphaRejectionFunction != DF_AlwaysFail && AlphaRejectionFunction != DF_AlwaysPass)
				AlphaRejectionValue = ctx.AdvanceFloat() / 255.0f;
		}
		else if (token_name == "alpha_to_coverage")
		{
			AlphaToCoverage = ctx.AdvanceBoolean();
		}
		else if (token_name == "colour_write")
		{
			ctx.AdvanceBoolean();
			ctx.WarningNotSupported("colour_write");
		}
		else if (token_name == "depth_func")
		{
			std::string func;
			ctx.AdvanceRequired(func, TOKEN_IDTF);
			ctx.WarningNotSupported(token_name.c_str());
		}
		else if (token_name == "illumination_stage")
		{
			ctx.WarningNotSupported(token_name.c_str());
		}
		else if (token_name == "light_clip_planes")
		{
			ctx.AdvanceBoolean();
			ctx.WarningNotSupported(token_name.c_str());
		}
		else if (token_name == "light_scissor")
		{
			ctx.AdvanceBoolean();
			ctx.WarningNotSupported(token_name.c_str());
		}
		else if (token_name == "lighting")
		{
			ctx.AdvanceBoolean();
			ctx.WarningNotSupported(token_name.c_str());
		}
		else if (token_name == "normalise_normals" || token_name == "normalize_normals")
		{
			ctx.AdvanceBoolean();
			ctx.WarningNotSupported(token_name.c_str());
		}
		else if (token_name == "polygon_mode")
		{
			std::string mode;
			ctx.AdvanceRequired(mode, TOKEN_IDTF);
			ctx.WarningNotSupported(token_name.c_str());
		}
		else if (token_name == "shading")
		{
			std::string shading;
			ctx.AdvanceRequired(shading, TOKEN_IDTF);
			ctx.WarningNotSupported(token_name.c_str());
		}
		else if (token_name == "transparent_sorting")
		{
			ctx.AdvanceBoolean();
			ctx.WarningNotSupported(token_name.c_str());
		}
		else if (token_name == "vertex_program_ref")
		{
			LoadShaderRef(ctx, SMMS_VERTEX);
		}
		else if (token_name == "fragment_program_ref")
		{
			LoadShaderRef(ctx, SMMS_FRAGMENT);
		}
		else if (token_name == "geometry_program_ref")
		{
			LoadShaderRef(ctx, SMMS_GEOMETRY);
		}
		else
			ctx.ErrorUnexpectedIdentifier(token_name);
	}

	if (token != TOKEN_BRACE_CLOSE)
		ctx.Error(std::string("'") + token_name.c_str() + "' unexpected");
}

StdMeshMaterialTechnique::StdMeshMaterialTechnique() = default;

void StdMeshMaterialTechnique::Load(StdMeshMaterialParserCtx& ctx)
{
	Token token;
	std::string token_name;
	StdMeshMaterialSubLoader pass_loader;
	while ((token = ctx.AdvanceNonEOF(token_name)) == TOKEN_IDTF)
	{
		if (token_name == "pass")
		{
			pass_loader.Load(ctx, Passes);
		}
		else
			ctx.ErrorUnexpectedIdentifier(token_name);
	}

	if (token != TOKEN_BRACE_CLOSE)
		ctx.Error(std::string("'") + token_name.c_str() + "' unexpected");
}

bool StdMeshMaterialTechnique::IsOpaque() const
{
	// Technique is opaque if one of the passes is opaque (subsequent
	// non-opaque passes will just depend on the opaque value drawn in
	// the previous pass; total result will not depend on original
	// frame buffer value).
	for(const auto & Pass : Passes)
		if(Pass.IsOpaque())
			return true;
	return false;
}

StdMeshMaterial::StdMeshMaterial() = default;

void StdMeshMaterial::Load(StdMeshMaterialParserCtx& ctx)
{
	Token token;
	std::string token_name;
	StdMeshMaterialSubLoader technique_loader;
	while ((token = ctx.AdvanceNonEOF(token_name)) == TOKEN_IDTF)
	{
		if (token_name == "technique")
		{
			technique_loader.Load(ctx, Techniques);
		}
		else if (token_name == "receive_shadows")
		{
			ReceiveShadows = ctx.AdvanceBoolean();
		}
		else
			ctx.ErrorUnexpectedIdentifier(token_name);
	}

	if (token != TOKEN_BRACE_CLOSE)
		ctx.Error(std::string("'") + token_name.c_str() + "' unexpected");
}

void StdMeshMatManager::Clear()
{
	Materials.clear();

	Programs.clear();
	FragmentShaders.clear();
	VertexShaders.clear();
	GeometryShaders.clear();
}

void StdMeshMatManager::ClearShaderCache()
{
	CompiledShaderCache.clear();
}

std::shared_ptr<C4Shader> StdMeshMatManager::FindCachedShader(const std::string& key) const
{
	auto it = CompiledShaderCache.find(key);
	if (it == CompiledShaderCache.end()) return nullptr;
	return it->second;
}

void StdMeshMatManager::CacheShader(const std::string& key, std::shared_ptr<C4Shader> shader)
{
	if (!shader) return;
	// Cap cache size to prevent unbounded growth in pathological modding sessions
	if (CompiledShaderCache.size() >= 256)
		return;
	CompiledShaderCache.emplace(key, std::move(shader));
}

std::set<std::string> StdMeshMatManager::Parse(const char* mat_script, const char* filename, StdMeshMaterialLoader& loader)
{
	StdMeshMaterialParserCtx ctx(*this, mat_script, filename, loader);

	Token token;
	std::string token_name;

	std::set<std::string> loaded_materials;

	while ((token = ctx.Advance(token_name)) == TOKEN_IDTF)
	{
		if (token_name == "material")
		{
			// Read name
			std::string material_name;
			ctx.AdvanceRequired(material_name, TOKEN_IDTF);

			// Check for uniqueness
			std::map<std::string, StdMeshMaterial, std::less<>>::iterator iter = Materials.find(material_name);
			if (iter != Materials.end())
				ctx.Error(std::format("Material with name '{}' is already defined in {}:{}", material_name, iter->second.FileName, iter->second.Line));

			// Check if there is a parent given
			Token next = ctx.AdvanceRequired(token_name, TOKEN_BRACE_OPEN, TOKEN_COLON);
			// Read parent name, if any
			StdMeshMaterial* parent = nullptr;
			if (next == TOKEN_COLON)
			{
				// Note that if there is a parent, then it needs to be loaded
				// already. This currently makes only sense when its defined above
				// in the same material script file or in a parent definition.
				// We could later support material scripts in the System.ocg.
				std::string parent_name;
				ctx.AdvanceRequired(parent_name, TOKEN_IDTF);
				ctx.AdvanceRequired(token_name, TOKEN_BRACE_OPEN);

				iter = Materials.find(parent_name);
				if (iter == Materials.end())
					ctx.Error(std::string("Parent material '") + parent_name + "' does not exist (or is not yet loaded)");
				parent = &iter->second;
			}

			// Copy properties from parent if one is given, otherwise
			// default-construct the material.
			StdMeshMaterial mat = parent ? StdMeshMaterial(*parent) : StdMeshMaterial();

			// Set/Overwrite source and name
			mat.Name = material_name;
			mat.FileName = ctx.FileName;
			mat.Line = ctx.Line;

			mat.Load(ctx);

			Materials[material_name] = mat;

#ifndef USE_CONSOLE
			// To Gfxspecific setup of the material; choose working techniques
			if (!C4Application::Instance().pDraw->PrepareMaterial(*this, loader, Materials[material_name]))
			{
				Materials.erase(material_name);
				ctx.Error(std::string("No working technique for material '") + material_name + "'");
			}
#endif
			loaded_materials.insert(material_name);
		}
		else if (token_name == "vertex_program")
		{
			LoadShader(ctx, SMMS_VERTEX);
		}
		else if (token_name == "fragment_program")
		{
			LoadShader(ctx, SMMS_FRAGMENT);
		}
		else if (token_name == "geometry_program")
		{
			LoadShader(ctx, SMMS_GEOMETRY);
		}
		else
			ctx.ErrorUnexpectedIdentifier(token_name);
	}

	if (token != TOKEN_EOF)
		ctx.Error(std::string("'") + token_name.c_str() + "' unexpected");

	return loaded_materials;
}

const StdMeshMaterial* StdMeshMatManager::GetMaterial(const char* material_name) const
{
	std::map<std::string, StdMeshMaterial, std::less<>>::const_iterator iter = Materials.find(std::string(material_name));
	if (iter == Materials.end()) return nullptr;
	return &iter->second;
}

StdMeshMatManager::Iterator StdMeshMatManager::Remove(const Iterator& iter, StdMeshMaterialUpdate* update)
{
	if(update) update->Add(&*iter);
	Iterator next_iter = iter;
	++next_iter;
	Materials.erase(iter.iter_);
	return next_iter;
}

void StdMeshMatManager::Remove(std::string_view name, StdMeshMaterialUpdate *update)
{
	auto it = Materials.find(std::string(name));
	if (it == Materials.end())
		return;
	if (update) update->Add(&it->second);
	Materials.erase(it);
}

const StdMeshMaterialShader* StdMeshMatManager::GetFragmentShader(const char* name) const
{
	ShaderMap::const_iterator iter = FragmentShaders.find(std::string(name));
	if(iter == FragmentShaders.end()) return nullptr;
	return iter->second.get();
}

const StdMeshMaterialShader* StdMeshMatManager::GetVertexShader(const char* name) const
{
	ShaderMap::const_iterator iter = VertexShaders.find(std::string(name));
	if(iter == VertexShaders.end()) return nullptr;
	return iter->second.get();
}

const StdMeshMaterialShader* StdMeshMatManager::GetGeometryShader(const char* name) const
{
	ShaderMap::const_iterator iter = GeometryShaders.find(std::string(name));
	if(iter == GeometryShaders.end()) return nullptr;
	return iter->second.get();
}

const StdMeshMaterialShader* StdMeshMatManager::AddShader(const char* filename, const char* name, const char* language, StdMeshMaterialShaderType type, const char* text, uint32_t load_flags)
{
	ShaderMap* map = nullptr;
	switch(type)
	{
	case SMMS_FRAGMENT:
		map = &FragmentShaders;
		break;
	case SMMS_VERTEX:
		map = &VertexShaders;
		break;
	case SMMS_GEOMETRY:
		map = &GeometryShaders;
		break;
	}

	std::string name_buf(name);
	ShaderMap::iterator iter = map->find(name_buf);
	
	if(iter != map->end())
	{
		// Shader exists
		if ((load_flags & SMM_ForceReload) == SMM_ForceReload)
			map->erase(iter);
		else if ((load_flags & SMM_AcceptExisting) == SMM_AcceptExisting)
			return iter->second.get();
		else
			return nullptr;
	}

	std::unique_ptr<StdMeshMaterialShader> shader(new StdMeshMaterialShader(filename, name, language, type, text));
	std::pair<ShaderMap::iterator, bool> inserted = map->insert(std::make_pair(name_buf, std::move(shader)));
	assert(inserted.second == true);
	iter = inserted.first;

	return iter->second.get();
}

const StdMeshMaterialProgram* StdMeshMatManager::AddProgram(const char* name, StdMeshMaterialLoader& loader, const StdMeshMaterialPass::ShaderInstance& fragment_shader, const StdMeshMaterialPass::ShaderInstance& vertex_shader, const StdMeshMaterialPass::ShaderInstance& geometry_shader)
{
	std::tuple<const StdMeshMaterialShader*, const StdMeshMaterialShader*, const StdMeshMaterialShader*> key = std::make_tuple(fragment_shader.Shader, vertex_shader.Shader, geometry_shader.Shader);
	ProgramMap::iterator iter = Programs.find(key);
	if(iter == Programs.end())
	{
		std::unique_ptr<StdMeshMaterialProgram> program(new StdMeshMaterialProgram(name, fragment_shader.Shader, vertex_shader.Shader, geometry_shader.Shader));
		iter = Programs.insert(std::make_pair(key, std::move(program))).first;
	}

	StdMeshMaterialProgram& inserted_program = *iter->second;

	const bool fragment_added = inserted_program.AddParameterNames(fragment_shader.Parameters);
	const bool vertex_added = inserted_program.AddParameterNames(vertex_shader.Parameters);
	const bool geometry_added = inserted_program.AddParameterNames(geometry_shader.Parameters);

	// Re-compile the program (and assign new uniform locations if new
	// parameters were encountered).
	if(!inserted_program.IsCompiled() || fragment_added || vertex_added || geometry_added)
		if(!inserted_program.Compile(loader))
			return nullptr;

	return &inserted_program;
}
