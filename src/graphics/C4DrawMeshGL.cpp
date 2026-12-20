/*
 * OpenClonk, http://www.openclonk.org
 *
 * Copyright (c) 2001-2009, RedWolf Design GmbH, http://www.clonk.de/
 * Copyright (c) 2013-2016, The OpenClonk Team and contributors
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

/* OpenGL implementation of Mesh Rendering */

#include "C4Include.h"
#include "game/C4Application.h"
#include "game/C4Game.h"
#include "C4ForbidLibraryCompilation.h"

#include "graphics/C4DrawGL.h"
#include "graphics/C4GraphicsResource.h"
#include "landscape/fow/C4FoWRegion.h"
#include "lib/SHA1.h"
#include "lib/StdMesh.h"

#include <clocale>

#ifndef USE_CONSOLE

namespace
{
	template<int category>
	class ScopedLocale
	{
		// We need to make a copy of the return value of setlocale, because
		// it's using TLS
		std::string saved_loc;
	public:
		explicit ScopedLocale(const char *locale)
		{
			const char *old_loc = setlocale(category, locale);
			if (old_loc == nullptr)
				throw std::invalid_argument("Argument to setlocale was invalid");
			saved_loc = old_loc;
		}
		~ScopedLocale()
		{
			setlocale(category, saved_loc.c_str());
		}
	};

	////////////////////////////////////////////
	// Shader code generation
	// This translates the fixed function instructions in a material script
	// to an equivalent fragment shader. The generated code can certainly
	// be optimized more.
	////////////////////////////////////////////
	std::string Texture2DToCode(int index, bool hasTextureAnimation)
	{
		if (hasTextureAnimation) return FormatString("texture(oc_Texture%d, (oc_TextureMatrix%d * vec4(texcoord, 0.0, 1.0)).xy)", index, index);
		return FormatString("texture(oc_Texture%d, texcoord)", index);
	}

	std::string TextureUnitSourceToCode(int index, StdMeshMaterialTextureUnit::BlendOpSourceType source, const float manualColor[3], float manualAlpha, bool hasTextureAnimation)
	{
		switch(source)
		{
		case StdMeshMaterialTextureUnit::BOS_Current: return "currentColor";
		case StdMeshMaterialTextureUnit::BOS_Texture: return Texture2DToCode(index, hasTextureAnimation);
		case StdMeshMaterialTextureUnit::BOS_Diffuse: return "diffuse";
		case StdMeshMaterialTextureUnit::BOS_Specular: return "diffuse"; // TODO: Should be specular
		case StdMeshMaterialTextureUnit::BOS_PlayerColor: return "vec4(oc_PlayerColor, 1.0)";
		case StdMeshMaterialTextureUnit::BOS_Manual: return FormatString("vec4(%f, %f, %f, %f)", manualColor[0], manualColor[1], manualColor[2], manualAlpha);
		default: assert(false); return "vec4(0.0, 0.0, 0.0, 0.0)";
		}
	}

	std::string TextureUnitBlendToCode(int index, StdMeshMaterialTextureUnit::BlendOpExType blend_type, const char* source1, const char* source2, float manualFactor, bool hasTextureAnimation)
	{
		switch(blend_type)
		{
		case StdMeshMaterialTextureUnit::BOX_Source1: return source1;
		case StdMeshMaterialTextureUnit::BOX_Source2: return source2;
		case StdMeshMaterialTextureUnit::BOX_Modulate: return FormatString("%s * %s", source1, source2);
		case StdMeshMaterialTextureUnit::BOX_ModulateX2: return FormatString("2.0 * %s * %s", source1, source2);
		case StdMeshMaterialTextureUnit::BOX_ModulateX4: return FormatString("4.0 * %s * %s", source1, source2);
		case StdMeshMaterialTextureUnit::BOX_Add: return FormatString("%s + %s", source1, source2);
		case StdMeshMaterialTextureUnit::BOX_AddSigned: return FormatString("%s + %s - 0.5", source1, source2);
		case StdMeshMaterialTextureUnit::BOX_AddSmooth: return FormatString("%s + %s - %s*%s", source1, source2, source1, source2);
		case StdMeshMaterialTextureUnit::BOX_Subtract: return FormatString("%s - %s", source1, source2);
		case StdMeshMaterialTextureUnit::BOX_BlendDiffuseAlpha: return FormatString("diffuse.a * %s + (1.0 - diffuse.a) * %s", source1, source2);
		case StdMeshMaterialTextureUnit::BOX_BlendTextureAlpha: return FormatString("%s.a * %s + (1.0 - %s.a) * %s", Texture2DToCode(index, hasTextureAnimation).c_str(), source1, Texture2DToCode(index, hasTextureAnimation).c_str(), source2);
		case StdMeshMaterialTextureUnit::BOX_BlendCurrentAlpha: return FormatString("currentColor.a * %s + (1.0 - currentColor.a) * %s", source1, source2);
		case StdMeshMaterialTextureUnit::BOX_BlendManual: return FormatString("%f * %s + (1.0 - %f) * %s", manualFactor, source1, manualFactor, source2);
		case StdMeshMaterialTextureUnit::BOX_Dotproduct: return FormatString("vec3(4.0 * dot(%s - 0.5, %s - 0.5), 4.0 * dot(%s - 0.5, %s - 0.5), 4.0 * dot(%s - 0.5, %s - 0.5))", source1, source2, source1, source2, source1, source2); // TODO: Needs special handling for the case of alpha
		case StdMeshMaterialTextureUnit::BOX_BlendDiffuseColor: return FormatString("diffuse.rgb * %s + (1.0 - diffuse.rgb) * %s", source1, source2);
		default: assert(false); return source1;
		}
	}

	std::string TextureUnitToCode(int index, const StdMeshMaterialTextureUnit& texunit)
	{
		ScopedLocale<LC_NUMERIC> scoped_c_locale("C");
		const bool hasTextureAnimation = texunit.HasTexCoordAnimation();

		std::string color_source1 = FormatString("%s.rgb", TextureUnitSourceToCode(index, texunit.ColorOpSources[0], texunit.ColorOpManualColor1, texunit.AlphaOpManualAlpha1, hasTextureAnimation).c_str());
		std::string color_source2 = FormatString("%s.rgb", TextureUnitSourceToCode(index, texunit.ColorOpSources[1], texunit.ColorOpManualColor2, texunit.AlphaOpManualAlpha2, hasTextureAnimation).c_str());
		std::string alpha_source1 = FormatString("%s.a", TextureUnitSourceToCode(index, texunit.AlphaOpSources[0], texunit.ColorOpManualColor1, texunit.AlphaOpManualAlpha1, hasTextureAnimation).c_str());
		std::string alpha_source2 = FormatString("%s.a", TextureUnitSourceToCode(index, texunit.AlphaOpSources[1], texunit.ColorOpManualColor2, texunit.AlphaOpManualAlpha2, hasTextureAnimation).c_str());

		return FormatString("currentColor = vec4(%s, %s);\n", TextureUnitBlendToCode(index, texunit.ColorOpEx, color_source1.c_str(), color_source2.c_str(), texunit.ColorOpManualFactor, hasTextureAnimation).c_str(), TextureUnitBlendToCode(index, texunit.AlphaOpEx, alpha_source1.c_str(), alpha_source2.c_str(), texunit.AlphaOpManualFactor, hasTextureAnimation).c_str());
	}

	std::string AlphaTestToCode(const StdMeshMaterialPass& pass)
	{
		ScopedLocale<LC_NUMERIC> scoped_c_locale("C");
		switch (pass.AlphaRejectionFunction)
		{
		case StdMeshMaterialPass::DF_AlwaysPass:
			return "";
		case StdMeshMaterialPass::DF_AlwaysFail:
			return "discard;";
		case StdMeshMaterialPass::DF_Less:
			return FormatString("if (!(fragColor.a < %f)) discard;", pass.AlphaRejectionValue);
		case StdMeshMaterialPass::DF_LessEqual:
			return FormatString("if (!(fragColor.a <= %f)) discard;", pass.AlphaRejectionValue);
		case StdMeshMaterialPass::DF_Equal:
			return FormatString("if (!(fragColor.a == %f)) discard;", pass.AlphaRejectionValue);
		case StdMeshMaterialPass::DF_NotEqual:
			return FormatString("if (!(fragColor.a != %f)) discard;", pass.AlphaRejectionValue);
		case StdMeshMaterialPass::DF_Greater:
			return FormatString("if (!(fragColor.a > %f)) discard;", pass.AlphaRejectionValue);
		case StdMeshMaterialPass::DF_GreaterEqual:
			return FormatString("if (!(fragColor.a >= %f)) discard;", pass.AlphaRejectionValue);
		default:
			assert(false);
			return std::string();
		}
	}

	// Simple helper function
	inline GLenum OgreBlendTypeToGL(StdMeshMaterialPass::SceneBlendType blend)
	{
		switch(blend)
		{
		case StdMeshMaterialPass::SB_One: return GL_ONE;
		case StdMeshMaterialPass::SB_Zero: return GL_ZERO;
		case StdMeshMaterialPass::SB_DestColor: return GL_DST_COLOR;
		case StdMeshMaterialPass::SB_SrcColor: return GL_SRC_COLOR;
		case StdMeshMaterialPass::SB_OneMinusDestColor: return GL_ONE_MINUS_DST_COLOR;
		case StdMeshMaterialPass::SB_OneMinusSrcColor: return GL_ONE_MINUS_SRC_COLOR;
		case StdMeshMaterialPass::SB_DestAlpha: return GL_DST_ALPHA;
		case StdMeshMaterialPass::SB_SrcAlpha: return GL_SRC_ALPHA;
		case StdMeshMaterialPass::SB_OneMinusDestAlpha: return GL_ONE_MINUS_DST_ALPHA;
		case StdMeshMaterialPass::SB_OneMinusSrcAlpha: return GL_ONE_MINUS_SRC_ALPHA;
		default: assert(false); return GL_ZERO;
		}
	}

	std::string GetVertexShaderCodeForPass(const StdMeshMaterialPass& pass, bool LowMaxVertexUniformCount)
	{
		std::string buf;

		if (std::optional<std::string> loaded_code = C4Application::Instance().GraphicsResource.Files.LoadEntryString("MeshVertexShader.glsl"))
		{
			buf = std::move(*loaded_code);
		}
		else
		{
			// Fall back just in case
			buf = (
				"in vec3 oc_Position;\n"
				"in vec3 oc_Normal;\n"
				"in vec2 oc_TexCoord;\n"
				"out vec3 vtxNormal;\n"
				"out vec2 texcoord;\n"
				"uniform mat4 projectionMatrix;\n"
				"uniform mat4 modelviewMatrix;\n"
				"uniform mat3 normalMatrix;\n"
				"\n"
				"slice(position)\n"
				"{\n"
				"  gl_Position = projectionMatrix * modelviewMatrix * vec4(oc_Position, 1.0);\n"
				"}\n"
				"\n"
				"slice(texcoord)\n"
				"{\n"
				"  texcoord = oc_TexCoord;\n"
				"}\n"
				"\n"
				"slice(normal)\n"
				"{\n"
				"  vtxNormal = normalize(normalMatrix * oc_Normal);\n"
				"}\n"
			);
		}

		if (C4Application::Instance().pGL->Workarounds.ForceSoftwareTransform)
			buf = "#define OC_WA_FORCE_SOFTWARE_TRANSFORM\n" + buf;

		if (LowMaxVertexUniformCount)
			return "#define OC_WA_LOW_MAX_VERTEX_UNIFORM_COMPONENTS\n" + buf;
		else
			return buf;
	}

	// Note this only gets the code which inserts the slices specific for the pass
	// -- other slices are independent from this!
	std::string GetFragmentShaderCodeForPass(const StdMeshMaterialPass& pass, StdMeshMaterialShaderParameters& params)
	{
		// Produce the fragment shader... first we create one code fragment for each
		// texture unit, and we count the number of active textures, i.e. texture
		// units that actually use a texture.
		unsigned int texIndex = 0;
		std::string textureUnitCode, textureUnitDeclCode;
		for(const auto & texunit : pass.TextureUnits)
		{
			textureUnitCode += TextureUnitToCode(texIndex, texunit);

			if(texunit.HasTexture())
			{
				textureUnitDeclCode += FormatString("uniform sampler2D oc_Texture%u;\n", texIndex);
				params.AddParameter(FormatString("oc_Texture%u", texIndex).c_str(), StdMeshMaterialShaderParameter::INT).GetInt() = texIndex;

				// If the texture unit has texture coordinate transformations,
				// add a corresponding texture matrix uniform.
				if(texunit.HasTexCoordAnimation())
				{
					textureUnitDeclCode += FormatString("uniform mat4 oc_TextureMatrix%u;\n", texIndex);
					params.AddParameter(FormatString("oc_TextureMatrix%u", texIndex).c_str(), StdMeshMaterialShaderParameter::AUTO_TEXTURE_MATRIX).GetInt() = texIndex;
				}

				++texIndex;
			}
		}

		return FormatString(
			"%s\n" // Texture units with active textures, only if >0 texture units
			"uniform vec3 oc_PlayerColor;\n" // This needs to be in-sync with the naming in StdMeshMaterialProgram::CompileShader()
			"\n"
			"slice(texture)\n"
			"{\n"
			"  vec4 diffuse = fragColor;\n"
			"  vec4 currentColor = diffuse;\n"
			"  %s\n"
			"  fragColor = currentColor;\n"
			"}\n"
			"\n"
			"slice(finish)\n"
			"{\n"
			"  %s\n"
			"}\n",
			textureUnitDeclCode.c_str(),
			textureUnitCode.c_str(),
			AlphaTestToCode(pass).c_str()
		);
	}

	std::string GetSHA1HexDigest(std::string_view text)
	{
		sha1 ctx;
		ctx.process_bytes(text.data(), text.size());
		unsigned int digest[5];
		ctx.get_digest(digest);

		return FormatString("%08x%08x%08x%08x%08x", digest[0], digest[1], digest[2], digest[3], digest[4]);
	}
} // anonymous namespace

namespace
{
	void ApplyMeshTextureGLParams(const StdMeshMaterialTextureUnit &texunit, const C4TexRef &texture)
	{
		glBindTexture(GL_TEXTURE_2D, texture.texName);
		switch (texunit.TexAddressMode)
		{
		case StdMeshMaterialTextureUnit::AM_Wrap:
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
			break;
		case StdMeshMaterialTextureUnit::AM_Border:
#ifndef OC_PLATFORM_WEB
			if (!C4Application::Instance().pGL->IsGLES)
			{
				glTexParameterfv(GL_TEXTURE_2D, GL_TEXTURE_BORDER_COLOR, texunit.TexBorderColor);
				glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER);
				glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER);
				break;
			}
#endif
			// fallthrough
		case StdMeshMaterialTextureUnit::AM_Clamp:
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
			break;
		case StdMeshMaterialTextureUnit::AM_Mirror:
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_MIRRORED_REPEAT);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_MIRRORED_REPEAT);
			break;
		}

		switch (texunit.Filtering[0]) // min
		{
		case StdMeshMaterialTextureUnit::F_Point:
			switch (texunit.Filtering[2]) // mip
			{
			case StdMeshMaterialTextureUnit::F_None:   glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST); break;
			case StdMeshMaterialTextureUnit::F_Point:  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST_MIPMAP_NEAREST); break;
			case StdMeshMaterialTextureUnit::F_Linear: glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST_MIPMAP_LINEAR); break;
			default: break;
			}
			break;
		case StdMeshMaterialTextureUnit::F_Linear:
			switch (texunit.Filtering[2]) // mip
			{
			case StdMeshMaterialTextureUnit::F_None:   glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR); break;
			case StdMeshMaterialTextureUnit::F_Point:  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_NEAREST); break;
			case StdMeshMaterialTextureUnit::F_Linear: glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR); break;
			default: break;
			}
			break;
		default: break;
		}

		switch (texunit.Filtering[1]) // max
		{
		case StdMeshMaterialTextureUnit::F_Point:  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST); break;
		case StdMeshMaterialTextureUnit::F_Linear: glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR); break;
		default: break;
		}
	}
}

bool CStdGL::PrepareMaterial(StdMeshMatManager& mat_manager, StdMeshMaterialLoader& loader, StdMeshMaterial& mat)
{
	// TODO: If a technique is not available, show an error message what the problem is

	// select context, if not already done
	if (!pCurrCtx) return false;

	for (unsigned int i = 0; i < mat.Techniques.size(); ++i)
	{
		StdMeshMaterialTechnique& technique = mat.Techniques[i];
		technique.Available = true;
		for (unsigned int j = 0; j < technique.Passes.size(); ++j)
		{
			StdMeshMaterialPass& pass = technique.Passes[j];

			GLint max_texture_units;
			glGetIntegerv(GL_MAX_TEXTURE_IMAGE_UNITS, &max_texture_units);

			// OpenGL 3.x guarantees at least 16 TIUs. If the above returns
			// less it's probably a driver bug. So just keep going.
			assert(max_texture_units >= 16);
			max_texture_units = std::min<GLint>(max_texture_units, 16);
			// All materials have a lit variant using light and ambient samplers.
			max_texture_units -= 2;

			unsigned int active_texture_units = 0;
			for(auto & TextureUnit : pass.TextureUnits)
				if(TextureUnit.HasTexture())
					++active_texture_units;

			if (active_texture_units > static_cast<unsigned int>(max_texture_units))
				technique.Available = false;

			for (auto & texunit : pass.TextureUnits)
			{
				// Validate filtering parameters upfront without forcing lazy textures to decode/upload yet
				if (texunit.HasTexture())
				{
					if (texunit.Filtering[0] == StdMeshMaterialTextureUnit::F_None ||
					    texunit.Filtering[0] == StdMeshMaterialTextureUnit::F_Anisotropic ||
					    texunit.Filtering[2] == StdMeshMaterialTextureUnit::F_Anisotropic ||
					    texunit.Filtering[1] == StdMeshMaterialTextureUnit::F_None ||
					    texunit.Filtering[1] == StdMeshMaterialTextureUnit::F_Anisotropic)
					{
						technique.Available = false;
					}
					for (unsigned int l = 0; l < texunit.GetNumTextures(); ++l)
					{
						if (texunit.IsTextureLoaded(l))
						{
							ApplyMeshTextureGLParams(texunit, texunit.GetTexture(l));
							texunit.MarkTextureGLParamsApplied(l);
						}
					}
				}
			} // loop over texture units

			// Create fragment and/or vertex shader
			// if a custom shader is not provided.
			// Re-use existing programs if the generated
			// code is the same (determined by SHA1 hash).
			bool custom_shader = true;
			if(!pass.VertexShader.Shader)
			{
				std::string buf = GetVertexShaderCodeForPass(pass, Workarounds.LowMaxVertexUniformCount);
				std::string hash = GetSHA1HexDigest(buf);
				pass.VertexShader.Shader = mat_manager.AddShader("auto-generated vertex shader", hash.c_str(), "glsl", SMMS_VERTEX, buf.c_str(), StdMeshMatManager::SMM_AcceptExisting);
				custom_shader = false;
			}

			if(!pass.FragmentShader.Shader)
			{
				// TODO: Should use shared_params once we introduce them
				std::string buf = GetFragmentShaderCodeForPass(pass, pass.FragmentShader.Parameters);
				std::string hash = GetSHA1HexDigest(buf);
				pass.FragmentShader.Shader = mat_manager.AddShader("auto-generated fragment shader", hash.c_str(), "glsl", SMMS_FRAGMENT, buf.c_str(), StdMeshMatManager::SMM_AcceptExisting);
			}

			// Then, link the program, and resolve parameter locations
			std::string name(FormatString("%s:%s:%s", mat.Name.c_str(), technique.Name.c_str(), pass.Name.c_str()));
			const StdMeshMaterialProgram* added_program = mat_manager.AddProgram(name.c_str(), loader, pass.FragmentShader, pass.VertexShader, pass.GeometryShader);
			if(!added_program)
			{
				// If the program could not be compiled, try again with the LowMaxVertexUniformCount workaround.
				// See bug #1368.
				if (!custom_shader && !Workarounds.LowMaxVertexUniformCount)
				{
					std::string buf = GetVertexShaderCodeForPass(pass, true);
					std::string hash = GetSHA1HexDigest(buf);
					pass.VertexShader.Shader = mat_manager.AddShader("auto-generated vertex shader", hash.c_str(), "glsl", SMMS_VERTEX, buf.c_str(), StdMeshMatManager::SMM_AcceptExisting);

					added_program = mat_manager.AddProgram(name.c_str(), loader, pass.FragmentShader, pass.VertexShader, pass.GeometryShader);
					if(added_program)
					{
						// If this actually work, cache the result, so we don't
						// need to fail again next time before trying the workaround.
						Workarounds.LowMaxVertexUniformCount = true;
						Log("  gl: Enabling low max vertex uniform workaround");
					}
				}
			}

			if (!added_program)
			{
				technique.Available = false;
			}
			else
			{
				pass.Program = std::make_unique<StdMeshMaterialPass::ProgramInstance>(added_program, &pass.FragmentShader, &pass.VertexShader, &pass.GeometryShader);
			}
		}

		if (technique.Available && mat.BestTechniqueIndex == -1)
			mat.BestTechniqueIndex = i;
	}

	return mat.BestTechniqueIndex != -1;
}

// TODO: We should add a class, C4MeshRenderer, which contains all the functions
// in this namespace, and avoids passing around so many parameters.
namespace
{
	// Apply Zoom and Transformation to the current matrix stack. Return
	// parity of the transformation.
	bool ApplyZoomAndTransform(float ZoomX, float ZoomY, float Zoom, C4BltTransform* pTransform, StdProjectionMatrix& projection)
	{
		// Apply zoom
		Translate(projection, ZoomX, ZoomY, 0.0f);
		Scale(projection, Zoom, Zoom, 1.0f);
		Translate(projection, -ZoomX, -ZoomY, 0.0f);

		// Apply transformation
		if (pTransform)
		{
			StdProjectionMatrix transform;
			transform(0, 0) = pTransform->mat[0];
			transform(0, 1) = pTransform->mat[1];
			transform(0, 2) = 0.0f;
			transform(0, 3) = pTransform->mat[2];
			transform(1, 0) = pTransform->mat[3];
			transform(1, 1) = pTransform->mat[4];
			transform(1, 2) = 0.0f;
			transform(1, 3) = pTransform->mat[5];
			transform(2, 0) = 0.0f;
			transform(2, 1) = 0.0f;
			transform(2, 2) = 1.0f;
			transform(2, 3) = 0.0f;
			transform(3, 0) = pTransform->mat[6];
			transform(3, 1) = pTransform->mat[7];
			transform(3, 2) = 0.0f;
			transform(3, 3) = pTransform->mat[8];
			projection *= transform;

			// Compute parity of the transformation matrix - if parity is swapped then
			// we need to cull front faces instead of back faces.
			const float det = transform(0,0)*transform(1,1)*transform(3,3)
			                + transform(1,0)*transform(3,1)*transform(0,3)
			                + transform(3,0)*transform(0,1)*transform(1,3)
			                - transform(0,0)*transform(3,1)*transform(1,3)
			                - transform(1,0)*transform(0,1)*transform(3,3)
			                - transform(3,0)*transform(1,1)*transform(0,3);

			return det > 0;
		}

		return true;
	}

	struct MeshRenderContext
	{
		const C4FoWRegion* pFoW;
		C4Rect clipRect;
		C4Rect outRect;
		GLuint lightTex{0};
		GLuint ambientTex{0};
		float ambientBrightness{1.0f};
		const float* ambientColor{nullptr};
		float lightTransform[6]{};
		float ambientTransform[6]{};

		MeshRenderContext(const C4FoWRegion* fow, const C4Rect& clip, const C4Rect& out)
			: pFoW(fow), clipRect(clip), outRect(out)
		{
			if (pFoW != nullptr)
			{
				lightTex = pFoW->getSurfaceName();
				pFoW->GetFragTransform(clipRect, outRect, lightTransform);
				ambientTex = pFoW->getFoW()->Ambient.Tex;
				ambientBrightness = pFoW->getFoW()->Ambient.GetBrightness();
				ambientColor = pFoW->getFoW()->Ambient.GetColorRGB();
				pFoW->getFoW()->Ambient.GetFragTransform(pFoW->getViewportRegion(), clipRect, outRect, ambientTransform);
			}
		}
	};

	void SetStandardUniforms(C4ShaderCall& call, uint32_t dwModClr, uint32_t dwPlayerColor, bool cullFace, const MeshRenderContext& ctx)
	{
		// Draw transform
		const float fMod[4] = {
			((dwModClr >> 16) & 0xff) / 255.0f,
			((dwModClr >>  8) & 0xff) / 255.0f,
			((dwModClr      ) & 0xff) / 255.0f,
			((dwModClr >> 24) & 0xff) / 255.0f
		};
		call.SetUniform4fv(C4SSU_ClrMod, 1, fMod);
		call.SetUniform3fv(C4SSU_Gamma, 1, C4Application::Instance().pDraw->gammaOut);
		call.SetUniform2f(C4SSU_Resolution, ctx.outRect.Wdt, ctx.outRect.Hgt);

		// Player color
		const float fPlrClr[3] = {
			((dwPlayerColor >> 16) & 0xff) / 255.0f,
			((dwPlayerColor >>  8) & 0xff) / 255.0f,
			((dwPlayerColor      ) & 0xff) / 255.0f,
		};
		call.SetUniform3fv(C4SSU_OverlayClr, 1, fPlrClr);

		// Backface culling flag
		call.SetUniform1f(C4SSU_CullMode, cullFace ? 0.0f : 1.0f);

		// Dynamic light
		if (ctx.pFoW != nullptr)
		{
			call.AllocTexUnit(C4SSU_LightTex);
			glBindTexture(GL_TEXTURE_2D, ctx.lightTex);
			call.SetUniformMatrix2x3fv(C4SSU_LightTransform, 1, ctx.lightTransform);

			call.AllocTexUnit(C4SSU_AmbientTex);
			glBindTexture(GL_TEXTURE_2D, ctx.ambientTex);
			call.SetUniform1f(C4SSU_AmbientBrightness, ctx.ambientBrightness);
			call.SetUniform3fv(C4SSU_AmbientColor, 1, ctx.ambientColor);
			call.SetUniformMatrix2x3fv(C4SSU_AmbientTransform, 1, ctx.ambientTransform);
		}

		// Current frame counter
		call.SetUniform1i(C4SSU_FrameCounter, C4Game::Active().FrameCounter);
	}

	bool ResolveAutoParameter(C4ShaderCall& call, StdMeshMaterialShaderParameter& parameter, StdMeshMaterialShaderParameter::Auto value, uint32_t dwModClr, uint32_t dwPlayerColor, uint32_t dwBlitMode, const C4FoWRegion* pFoW, const C4Rect& clipRect)
	{
		// There are no auto parameters implemented yet
		assert(false);
		return false;
	}

	StdProjectionMatrix ResolveAutoTextureMatrix(const StdSubMeshInstance& instance, const StdMeshMaterialTechnique& technique, unsigned int passIndex, unsigned int texUnitIndex)
	{
		assert(passIndex < technique.Passes.size());
		const StdMeshMaterialPass& pass = technique.Passes[passIndex];

		assert(texUnitIndex < pass.TextureUnits.size());
		const StdMeshMaterialTextureUnit& texunit = pass.TextureUnits[texUnitIndex];

		StdProjectionMatrix matrix = StdProjectionMatrix::Identity();
		const double Position = instance.GetTexturePosition(passIndex, texUnitIndex);

		for (const auto & trans : texunit.Transformations)
		{
			StdProjectionMatrix temp_matrix;
			switch (trans.TransformType)
			{
			case StdMeshMaterialTextureUnit::Transformation::T_SCROLL:
				Translate(matrix, trans.Scroll.X, trans.Scroll.Y, 0.0f);
				break;
			case StdMeshMaterialTextureUnit::Transformation::T_SCROLL_ANIM:
				Translate(matrix, trans.GetScrollX(Position), trans.GetScrollY(Position), 0.0f);
				break;
			case StdMeshMaterialTextureUnit::Transformation::T_ROTATE:
				Rotate(matrix, trans.Rotate.Angle, 0.0f, 0.0f, 1.0f);
				break;
			case StdMeshMaterialTextureUnit::Transformation::T_ROTATE_ANIM:
				Rotate(matrix, trans.GetRotate(Position), 0.0f, 0.0f, 1.0f);
				break;
			case StdMeshMaterialTextureUnit::Transformation::T_SCALE:
				Scale(matrix, trans.Scale.X, trans.Scale.Y, 1.0f);
				break;
			case StdMeshMaterialTextureUnit::Transformation::T_TRANSFORM:
				for (int i = 0; i < 16; ++i)
					temp_matrix(i / 4, i % 4) = trans.Transform.M[i];
				matrix *= temp_matrix;
				break;
			case StdMeshMaterialTextureUnit::Transformation::T_WAVE_XFORM:
				switch (trans.WaveXForm.XForm)
				{
				case StdMeshMaterialTextureUnit::Transformation::XF_SCROLL_X:
					Translate(matrix, trans.GetWaveXForm(Position), 0.0f, 0.0f);
					break;
				case StdMeshMaterialTextureUnit::Transformation::XF_SCROLL_Y:
					Translate(matrix, 0.0f, trans.GetWaveXForm(Position), 0.0f);
					break;
				case StdMeshMaterialTextureUnit::Transformation::XF_ROTATE:
					Rotate(matrix, trans.GetWaveXForm(Position), 0.0f, 0.0f, 1.0f);
					break;
				case StdMeshMaterialTextureUnit::Transformation::XF_SCALE_X:
					Scale(matrix, trans.GetWaveXForm(Position), 1.0f, 1.0f);
					break;
				case StdMeshMaterialTextureUnit::Transformation::XF_SCALE_Y:
					Scale(matrix, 1.0f, trans.GetWaveXForm(Position), 1.0f);
					break;
				}
				break;
			}
		}

		return matrix;
	}

	static_assert(sizeof(StdMeshMatrix) == 12 * sizeof(float), "StdMeshMatrix must be tightly packed 3x4 floats");

	// Returns pointer to contiguous 3x4 bone transform floats without heap allocation.
	const float* GetBoneTransformData(const StdMeshInstance& mesh_instance, size_t& out_count, std::vector<StdMeshMatrix>& scratch)
	{
		const size_t count = mesh_instance.GetBoneCount();
		if (count == 0)
		{
			static const StdMeshMatrix dummy_bone = StdMeshMatrix::Identity();
			out_count = 1;
			return dummy_bone.data();
		}
		out_count = count;
		if (const StdMeshMatrix* direct = mesh_instance.GetBoneTransformsDirect())
		{
			return direct->data();
		}
		scratch.resize(count);
		for (size_t i = 0; i < count; ++i)
			scratch[i] = mesh_instance.GetBoneTransform(i);
		return scratch[0].data();
	}

	struct PretransformedMeshVertex
	{
		float nx, ny, nz;
		float x, y, z;
	};

	void PretransformMeshVertex(PretransformedMeshVertex *out, const StdMeshVertex &in, const StdMeshInstance &mesh_instance)
	{
		// If the first bone assignment has a weight of 0, all others are zero
		// as well, or the loader would have overwritten the assignment
		if (in.bone_weight[0] == 0.0f || mesh_instance.GetBoneCount() == 0)
		{
			out->x = in.x;
			out->y = in.y;
			out->z = in.z;
			out->nx = in.nx;
			out->ny = in.ny;
			out->nz = in.nz;
		}
		else
		{
			PretransformedMeshVertex vtx{ 0, 0, 0, 0, 0, 0 };
			for (size_t i = 0; i < StdMeshVertex::MaxBoneWeightCount && in.bone_weight[i] > 0; ++i)
			{
				float weight = in.bone_weight[i];
				const auto &bone = mesh_instance.GetBoneTransform(in.bone_index[i]);
				auto vertex = weight * (bone * in);
				vtx.nx += vertex.nx;
				vtx.ny += vertex.ny;
				vtx.nz += vertex.nz;
				vtx.x += vertex.x;
				vtx.y += vertex.y;
				vtx.z += vertex.z;
			}
			*out = vtx;
		}
	}

	void PretransformMeshVertices(const StdMeshInstance &mesh_instance, const StdSubMeshInstance& instance, GLuint vbo)
	{
		assert(C4Application::Instance().pGL->Workarounds.ForceSoftwareTransform);
		glBindBuffer(GL_ARRAY_BUFFER, vbo);

		const auto &local_vertices = instance.GetSubMesh().GetVertices();
		const auto &original_vertices = local_vertices.empty() ? mesh_instance.GetSharedVertices() : local_vertices;
		const size_t vertex_count = original_vertices.size();

		std::vector<PretransformedMeshVertex> vertices(vertex_count);
		for (size_t i = 0; i < vertex_count; ++i)
			PretransformMeshVertex(&vertices[i], original_vertices[i], mesh_instance);
		glBufferData(GL_ARRAY_BUFFER, vertices.size() * sizeof(vertices[0]), vertices.data(), GL_STREAM_DRAW);
		// Unbind the buffer so following rendering calls do not use it
		glBindBuffer(GL_ARRAY_BUFFER, 0);
	}

	void RenderSubMeshImpl(const StdProjectionMatrix& projectionMatrix, const StdMeshMatrix& modelviewMatrix, const StdMeshMatrix& normalMatrixTranspose, const StdMeshInstance& mesh_instance, const StdSubMeshInstance& instance, uint32_t dwModClr, uint32_t dwBlitMode, uint32_t dwPlayerColor, const MeshRenderContext& ctx, bool parity, int bone_ssc, const float* bones_data, size_t bone_count)
	{
		const StdMeshMaterial& material = instance.GetMaterial();
		assert(material.BestTechniqueIndex != -1);
		const StdMeshMaterialTechnique& technique = material.Techniques[material.BestTechniqueIndex];

		bool using_shared_vertices = instance.GetSubMesh().GetVertices().empty();
		size_t vertex_buffer_offset = using_shared_vertices ? 0 : instance.GetSubMesh().GetOffsetInVBO();
		size_t index_buffer_offset = instance.GetSubMesh().GetOffsetInIBO(); // note this is constant

		const bool ForceSoftwareTransform = C4Application::Instance().pGL->Workarounds.ForceSoftwareTransform;
		GLuint pretransform_vbo = 0;

		if (ForceSoftwareTransform)
		{
			glGenBuffers(1, &pretransform_vbo);
			PretransformMeshVertices(mesh_instance, instance, pretransform_vbo);
		}

		// Render each pass
		for (unsigned int i = 0; i < technique.Passes.size(); ++i)
		{
			const StdMeshMaterialPass& pass = technique.Passes[i];

			if (!pass.DepthCheck)
				glDisable(GL_DEPTH_TEST);

			glDepthMask(pass.DepthWrite ? GL_TRUE : GL_FALSE);

			if (pass.AlphaToCoverage)
				glEnable(GL_SAMPLE_ALPHA_TO_COVERAGE);
			else
				glDisable(GL_SAMPLE_ALPHA_TO_COVERAGE);

			glFrontFace(parity ? GL_CW : GL_CCW);
			if (mesh_instance.GetCompletion() < 1.0f)
			{
				// Backfaces might be visible when completion is < 1.0f since front
				// faces might be omitted.
				glDisable(GL_CULL_FACE);
			}
			else
			{
				switch (pass.CullHardware)
				{
				case StdMeshMaterialPass::CH_Clockwise:
					glEnable(GL_CULL_FACE);
					glCullFace(GL_BACK);
					break;
				case StdMeshMaterialPass::CH_CounterClockwise:
					glEnable(GL_CULL_FACE);
					glCullFace(GL_FRONT);
					break;
				case StdMeshMaterialPass::CH_None:
					glDisable(GL_CULL_FACE);
					break;
				}
			}

			// Overwrite blend mode with default alpha blending when alpha in clrmod
			// is <255. This makes sure that normal non-blended meshes can have
			// blending disabled in their material script (which disables expensive
			// face ordering) but when they are made translucent via clrmod
			if (!(dwBlitMode & C4GFXBLIT_ADDITIVE))
			{
				if (((dwModClr >> 24) & 0xff) < 0xff) // && (!(dwBlitMode & C4GFXBLIT_MOD2)) )
					C4GLBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
				else
					C4GLBlendFunc(OgreBlendTypeToGL(pass.SceneBlendFactors[0]),
						OgreBlendTypeToGL(pass.SceneBlendFactors[1]));
			}
			else
			{
				if (((dwModClr >> 24) & 0xff) < 0xff) // && (!(dwBlitMode & C4GFXBLIT_MOD2)) )
					C4GLBlendFunc(GL_SRC_ALPHA, GL_ONE);
				else
					C4GLBlendFunc(OgreBlendTypeToGL(pass.SceneBlendFactors[0]), GL_ONE);
			}

			assert(pass.Program.get() != nullptr);

			// Upload all parameters to the shader
			int ssc = bone_ssc;
			if (dwBlitMode & C4GFXBLIT_MOD2) ssc |= C4SSC_MOD2;
			if (ctx.pFoW != nullptr) ssc |= C4SSC_LIGHT;
			const C4Shader* shader = pass.Program->Program->GetShader(ssc);
			if (!shader)
			{
				if (!pass.DepthCheck)
					glEnable(GL_DEPTH_TEST);
				continue;
			}
			C4ShaderCall call(shader);
			call.Start();

			// Upload projection, modelview and normal matrices
			call.SetUniformMatrix4x4(C4SSU_ProjectionMatrix, projectionMatrix);
			call.SetUniformMatrix4x4(C4SSU_ModelViewMatrix, modelviewMatrix);
			call.SetUniformMatrix3x3Transpose(C4SSU_NormalMatrix, normalMatrixTranspose);

			// Upload material properties
			call.SetUniform4fv(C4SSU_MaterialAmbient, 1, pass.Ambient);
			call.SetUniform4fv(C4SSU_MaterialDiffuse, 1, pass.Diffuse);
			call.SetUniform4fv(C4SSU_MaterialSpecular, 1, pass.Specular);
			call.SetUniform4fv(C4SSU_MaterialEmission, 1, pass.Emissive);
			call.SetUniform1f(C4SSU_MaterialShininess, pass.Shininess);

			// Upload the current bone transformation matrices only if the shader uses them
			if (!ForceSoftwareTransform && shader->HaveUniform(C4SSU_Bones))
			{
				const float* upload_bones = bones_data;
				size_t upload_count = bone_count;
				thread_local std::vector<StdMeshMatrix> fallback_scratch;
				if (!upload_bones)
					upload_bones = GetBoneTransformData(mesh_instance, upload_count, fallback_scratch);

				if (C4Application::Instance().pGL->Workarounds.LowMaxVertexUniformCount)
					glUniformMatrix3x4fv(shader->GetUniform(C4SSU_Bones), static_cast<GLsizei>(upload_count), GL_FALSE, upload_bones);
				else
					glUniformMatrix4x3fv(shader->GetUniform(C4SSU_Bones), static_cast<GLsizei>(upload_count), GL_TRUE, upload_bones);
			}
			if (!C4Application::Instance().pGL->HasBaseVertex)
			{
				// Indices are relative to the shared or local vertex range. Without
				// glDrawElementsBaseVertex, draw indices directly and offset the static UV attribute.
				glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, mesh_instance.GetIBO());
				glBindBuffer(GL_ARRAY_BUFFER, mesh_instance.GetMesh().GetVBO());
				const GLint uv = shader->GetAttribute(C4SSA_TexCoord);
				if (uv >= 0)
				{
					const auto offset = vertex_buffer_offset + offsetof(StdMeshVertex, u);
					glVertexAttribPointer(uv, 2, GL_FLOAT, GL_FALSE, sizeof(StdMeshVertex),
					                      reinterpret_cast<const void *>(offset));
					glEnableVertexAttribArray(uv);
				}
				else
					glDisableVertexAttribArray(C4SSA_TexCoord);
			}

			if (ForceSoftwareTransform)
			{
				glBindBuffer(GL_ARRAY_BUFFER, pretransform_vbo);
#define VERTEX_OFFSET(field) reinterpret_cast<const uint8_t *>(offsetof(PretransformedMeshVertex, field))
				glVertexAttribPointer(C4SSA_Position, 3, GL_FLOAT, GL_FALSE, sizeof(PretransformedMeshVertex), VERTEX_OFFSET(x));
				glEnableVertexAttribArray(C4SSA_Position);
				glVertexAttribPointer(C4SSA_Normal, 3, GL_FLOAT, GL_FALSE, sizeof(PretransformedMeshVertex), VERTEX_OFFSET(nx));
				glEnableVertexAttribArray(C4SSA_Normal);
#undef VERTEX_OFFSET
				glBindBuffer(GL_ARRAY_BUFFER, 0);
			}

			// Bind textures
			for (unsigned int j = 0; j < pass.TextureUnits.size(); ++j)
			{
				const StdMeshMaterialTextureUnit& texunit = pass.TextureUnits[j];
				if (texunit.HasTexture())
				{
					call.AllocTexUnit(-1);
					const unsigned int Phase = instance.GetTexturePhase(i, j);
					const C4TexRef &texture = texunit.GetTexture(Phase);
					if (!texunit.AreTextureGLParamsApplied(Phase))
					{
						ApplyMeshTextureGLParams(texunit, texture);
						texunit.MarkTextureGLParamsApplied(Phase);
					}
					else
					{
						glBindTexture(GL_TEXTURE_2D, texture.texName);
					}
				}
			}

			// Set uniforms and instance parameters
			SetStandardUniforms(call, dwModClr, dwPlayerColor, pass.CullHardware != StdMeshMaterialPass::CH_None, ctx);
			for(auto & Parameter : pass.Program->Parameters)
			{
				const int uniform = Parameter.UniformIndex;
				if(!shader->HaveUniform(uniform)) continue; // optimized out

				const StdMeshMaterialShaderParameter* parameter = Parameter.Parameter;

				StdMeshMaterialShaderParameter auto_resolved;
				if(parameter->GetType() == StdMeshMaterialShaderParameter::AUTO)
				{
					if(!ResolveAutoParameter(call, auto_resolved, parameter->GetAuto(), dwModClr, dwPlayerColor, dwBlitMode, ctx.pFoW, ctx.clipRect))
						continue;
					parameter = &auto_resolved;
				}

				switch(parameter->GetType())
				{
				case StdMeshMaterialShaderParameter::AUTO_TEXTURE_MATRIX:
					call.SetUniformMatrix4x4(uniform, ResolveAutoTextureMatrix(instance, technique, i, parameter->GetInt()));
					break;
				case StdMeshMaterialShaderParameter::INT:
					call.SetUniform1i(uniform, parameter->GetInt());
					break;
				case StdMeshMaterialShaderParameter::FLOAT:
					call.SetUniform1f(uniform, parameter->GetFloat());
					break;
				case StdMeshMaterialShaderParameter::FLOAT2:
					call.SetUniform2fv(uniform, 1, parameter->GetFloatv());
					break;
				case StdMeshMaterialShaderParameter::FLOAT3:
					call.SetUniform3fv(uniform, 1, parameter->GetFloatv());
					break;
				case StdMeshMaterialShaderParameter::FLOAT4:
					call.SetUniform4fv(uniform, 1, parameter->GetFloatv());
					break;
				case StdMeshMaterialShaderParameter::MATRIX_4X4:
					call.SetUniformMatrix4x4fv(uniform, 1, parameter->GetMatrix());
					break;
				default:
					assert(false);
					break;
				}
			}

			C4Application::Instance().pDraw->scriptUniform.Apply(call);

			size_t vertex_count = 3 * instance.GetNumFaces();
#ifdef OC_PLATFORM_WEB
			glDrawElements(GL_TRIANGLES, vertex_count, GL_UNSIGNED_INT, reinterpret_cast<const void *>(index_buffer_offset));
#else
			if (!C4Application::Instance().pGL->HasBaseVertex)
			{
				glDrawElements(GL_TRIANGLES, vertex_count, GL_UNSIGNED_INT, reinterpret_cast<const void *>(index_buffer_offset));
			}
			else
			{
				assert (vertex_buffer_offset % sizeof(StdMeshVertex) == 0);
				size_t base_vertex = vertex_buffer_offset / sizeof(StdMeshVertex);
				glDrawElementsBaseVertex(GL_TRIANGLES, vertex_count, GL_UNSIGNED_INT, reinterpret_cast<void*>(index_buffer_offset), base_vertex);
			}
#endif
			call.Finish();

			if(!pass.DepthCheck)
				glEnable(GL_DEPTH_TEST);
		}

		if (ForceSoftwareTransform)
			glDeleteBuffers(1, &pretransform_vbo);
	}

	void RenderMeshImpl(const StdProjectionMatrix& projectionMatrix, const StdMeshMatrix& modelviewMatrix, StdMeshInstance& instance, uint32_t dwModClr, uint32_t dwBlitMode, uint32_t dwPlayerColor, const MeshRenderContext& ctx, bool parity); // Needed by RenderAttachedMesh

	void RenderAttachedMesh(const StdProjectionMatrix& projectionMatrix, const StdMeshMatrix& modelviewMatrix, StdMeshInstance::AttachedMesh* attach, uint32_t dwModClr, uint32_t dwBlitMode, uint32_t dwPlayerColor, const MeshRenderContext& ctx, bool parity)
	{
		const StdMeshMatrix& FinalTrans = attach->GetFinalTransformation();

		// Take render overrides (ColorMod, BlitMode, PlayerColor) from the attached object if present.
		if (attach->ChildDenumerator)
		{
			uint32_t mod_clr = dwModClr, blit_mode = dwBlitMode, player_clr = dwPlayerColor;
			if (attach->ChildDenumerator->GetRenderProperties(mod_clr, blit_mode, player_clr))
			{
				dwModClr = mod_clr;
				dwBlitMode = blit_mode;
				dwPlayerColor = player_clr;
			}
		}

		if (FinalTrans.Determinant() < 0.0f)
			parity = !parity;

		StdMeshMatrix newModelviewMatrix = modelviewMatrix * FinalTrans;
		RenderMeshImpl(projectionMatrix, newModelviewMatrix, *attach->Child, dwModClr, dwBlitMode, dwPlayerColor, ctx, parity);
	}

	void RenderMeshImpl(const StdProjectionMatrix& projectionMatrix, const StdMeshMatrix& modelviewMatrix, StdMeshInstance& instance, uint32_t dwModClr, uint32_t dwBlitMode, uint32_t dwPlayerColor, const MeshRenderContext& ctx, bool parity)
	{
		const StdMesh& mesh = instance.GetMesh();

		// Render AM_DrawBefore attached meshes
		StdMeshInstance::AttachedMeshIter attach_iter = instance.AttachedMeshesBegin();

		for (; attach_iter != instance.AttachedMeshesEnd() && ((*attach_iter)->GetFlags() & StdMeshInstance::AM_DrawBefore); ++attach_iter)
			RenderAttachedMesh(projectionMatrix, modelviewMatrix, *attach_iter, dwModClr, dwBlitMode, dwPlayerColor, ctx, parity);

		// Render this mesh's own submeshes if modelview matrix is non-degenerate
		if (mesh.GetNumSubMeshes() > 0 && std::fabs(modelviewMatrix.Determinant()) >= 1e-6f)
		{
			// Hoist matrix inverse, bone shader selection, bone data lookup, and VAO binding out of the per-submesh loop
			const StdMeshMatrix normalMatrixTranspose = StdMeshMatrix::Inverse(modelviewMatrix);
			const bool ForceSoftwareTransform = C4Application::Instance().pGL->Workarounds.ForceSoftwareTransform;

			int bone_ssc = 0;
			const float* bones_data = nullptr;
			size_t bone_count = 0;
			thread_local std::vector<StdMeshMatrix> bone_scratch;
			if (!ForceSoftwareTransform)
			{
				if (!instance.HasActiveSkinning())
				{
					bone_ssc = C4SSC_NO_BONES;
				}
				else
				{
					if (mesh.GetMaxBoneWeightsPerVertex() <= 4)
						bone_ssc = C4SSC_BONES_4;
					bones_data = GetBoneTransformData(instance, bone_count, bone_scratch);
				}
			}

			// Bind the VAO once for all submeshes of this instance (attributes are at fixed C4SSA_* locations)
			GLuint vao;
			const bool has_vao = C4Application::Instance().pGL->GetVAO(instance.GetVAOID(), vao);
			glBindVertexArray(vao);
			if (!has_vao)
			{
				glBindBuffer(GL_ARRAY_BUFFER, mesh.GetVBO());
				glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, instance.GetIBO());
#define VERTEX_OFFSET(field) reinterpret_cast<const uint8_t *>(offsetof(StdMeshVertex, field))
				glVertexAttribPointer(C4SSA_TexCoord, 2, GL_FLOAT, GL_FALSE, sizeof(StdMeshVertex), VERTEX_OFFSET(u));
				glEnableVertexAttribArray(C4SSA_TexCoord);
				if (!ForceSoftwareTransform)
				{
					glVertexAttribPointer(C4SSA_Position, 3, GL_FLOAT, GL_FALSE, sizeof(StdMeshVertex), VERTEX_OFFSET(x));
					glVertexAttribPointer(C4SSA_Normal, 3, GL_FLOAT, GL_FALSE, sizeof(StdMeshVertex), VERTEX_OFFSET(nx));
					glEnableVertexAttribArray(C4SSA_Position);
					glEnableVertexAttribArray(C4SSA_Normal);

					glVertexAttribPointer(C4SSA_BoneWeights0, 4, GL_FLOAT, GL_FALSE, sizeof(StdMeshVertex), VERTEX_OFFSET(bone_weight));
					glVertexAttribPointer(C4SSA_BoneWeights1, 4, GL_FLOAT, GL_FALSE, sizeof(StdMeshVertex), VERTEX_OFFSET(bone_weight) + 4 * sizeof(std::remove_all_extents<decltype(StdMeshVertex::bone_weight)>::type));
					glVertexAttribPointer(C4SSA_BoneIndices0, 4, GL_SHORT, GL_FALSE, sizeof(StdMeshVertex), VERTEX_OFFSET(bone_index));
					glVertexAttribPointer(C4SSA_BoneIndices1, 4, GL_SHORT, GL_FALSE, sizeof(StdMeshVertex), VERTEX_OFFSET(bone_index) + 4 * sizeof(std::remove_all_extents<decltype(StdMeshVertex::bone_index)>::type));
					glEnableVertexAttribArray(C4SSA_BoneWeights0);
					glEnableVertexAttribArray(C4SSA_BoneWeights1);
					glEnableVertexAttribArray(C4SSA_BoneIndices0);
					glEnableVertexAttribArray(C4SSA_BoneIndices1);
				}
#undef VERTEX_OFFSET
			}

			// Check if we should draw in wireframe or normal mode
#ifndef OC_PLATFORM_WEB
			if (!C4Application::Instance().pGL->IsGLES && (dwBlitMode & C4GFXBLIT_WIREFRAME))
				glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
#endif

			// Render each submesh
			for (unsigned int i = 0; i < mesh.GetNumSubMeshes(); ++i)
				RenderSubMeshImpl(projectionMatrix, modelviewMatrix, normalMatrixTranspose, instance, instance.GetSubMeshOrdered(i), dwModClr, dwBlitMode, dwPlayerColor, ctx, parity, bone_ssc, bones_data, bone_count);

			// reset old mode to prevent rendering errors
#ifndef OC_PLATFORM_WEB
			if (!C4Application::Instance().pGL->IsGLES && (dwBlitMode & C4GFXBLIT_WIREFRAME))
				glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
#endif

			glBindVertexArray(0);
		}

		// Render non-AM_DrawBefore attached meshes
		for (; attach_iter != instance.AttachedMeshesEnd(); ++attach_iter)
			RenderAttachedMesh(projectionMatrix, modelviewMatrix, *attach_iter, dwModClr, dwBlitMode, dwPlayerColor, ctx, parity);
	}
}

void CStdGL::PerformMesh(StdMeshInstance &instance, float tx, float ty, float twdt, float thgt, uint32_t dwPlayerColor, C4BltTransform* pTransform)
{
	if (!pCurrCtx) return;

	// Field of View for perspective projection, in degrees
	static const float FOV = 60.0f;
	static const float TAN_FOV = tan(FOV / 2.0f / 180.0f * M_PI);

	// Check mesh transformation; abort when it is degenerate.
	bool mesh_transform_parity = false;
	if (MeshTransform)
	{
		const float det = MeshTransform->Determinant();
		if (fabs(det) < 1e-6)
			return;
		else if (det < 0.0f)
			mesh_transform_parity = true;
	}

	const StdMesh& mesh = instance.GetMesh();

	bool parity = false;

	// Convert bounding box to clonk coordinate system
	// (TODO: We should cache this, not sure where though)
	const StdMeshBox& box = mesh.GetBoundingBox();
	StdMeshVector v1, v2;
	v1.x = box.x1; v1.y = box.y1; v1.z = box.z1;
	v2.x = box.x2; v2.y = box.y2; v2.z = box.z2;

	// Vector from origin of mesh to center of mesh
	const StdMeshVector MeshCenter = (v1 + v2)/2.0f;

	// Lazily query depth buffer precision on the currently bound draw framebuffer.
	// Without GL_DEPTH_CLAMP (e.g. WebGL 2 / GLES 3.0), narrow Z-slices would clip
	// orthographic meshes whose depth extends outside the slice, so fall back to 1 slice.
	if (pCurrCtx->DepthSliceCount == 0)
	{
		if (!has_depth_clamp)
		{
			pCurrCtx->DepthSliceCount = 1;
		}
		else
		{
			// Drain any unrelated pre-existing GL error so we only test our attachment query
			while (glGetError() != GL_NO_ERROR) {}
			GLint fbo = 0;
			glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &fbo);
			GLint depth_bits = 0;
			glGetFramebufferAttachmentParameteriv(GL_DRAW_FRAMEBUFFER, fbo == 0 ? GL_DEPTH : GL_DEPTH_ATTACHMENT, GL_FRAMEBUFFER_ATTACHMENT_DEPTH_SIZE, &depth_bits);
			if (glGetError() != GL_NO_ERROR) depth_bits = 0;
			if (depth_bits >= 24)
				pCurrCtx->DepthSliceCount = 256;
			else if (depth_bits >= 16)
				pCurrCtx->DepthSliceCount = 16;
			else
				pCurrCtx->DepthSliceCount = 1;
		}
		pCurrCtx->DepthSliceIndex = 0;
		pCurrCtx->DepthBufferNeedsClear = true;
	}

	const bool use_gles_depth_range = IsGLES;
	const auto set_depth_range = [use_gles_depth_range](double near_d, double far_d) {
#ifdef OC_PLATFORM_WEB
		(void)use_gles_depth_range;
		glDepthRangef(static_cast<GLfloat>(near_d), static_cast<GLfloat>(far_d));
#else
		if (use_gles_depth_range)
			glDepthRangef(static_cast<GLfloat>(near_d), static_cast<GLfloat>(far_d));
		else
			glDepthRange(near_d, far_d);
#endif
	};

	// Perspective projection has non-linear depth distribution, so give perspective meshes the full
	// [0, 1] depth range; orthographic meshes share the depth buffer via back-to-front Z-slices.
	bool used_depth_slice = false;
	if (fUsePerspective)
	{
		if (pCurrCtx->DepthBufferNeedsClear || pCurrCtx->DepthSliceIndex > 0)
		{
			glDepthMask(GL_TRUE);
			glClear(GL_DEPTH_BUFFER_BIT);
		}
		set_depth_range(0.0, 1.0);
		pCurrCtx->DepthSliceIndex = 0;
		pCurrCtx->DepthBufferNeedsClear = true;
	}
	else
	{
		if (pCurrCtx->DepthBufferNeedsClear || pCurrCtx->DepthSliceIndex >= pCurrCtx->DepthSliceCount)
		{
			glDepthMask(GL_TRUE);
			glClear(GL_DEPTH_BUFFER_BIT);
			pCurrCtx->DepthBufferNeedsClear = false;
			pCurrCtx->DepthSliceIndex = 0;
		}
		const int depth_slice = pCurrCtx->DepthSliceIndex++;
		const int depth_slices = pCurrCtx->DepthSliceCount;
		if (depth_slices > 1)
		{
			const double slot = 1.0 / static_cast<double>(depth_slices);
			const double gap = slot / 256.0;
			const double far_d = 1.0 - depth_slice * slot;
			const double near_d = 1.0 - (depth_slice + 1) * slot + gap;
			set_depth_range(near_d, far_d);
			used_depth_slice = true;
		}
	}

	glEnable(GL_DEPTH_TEST);
#ifndef OC_PLATFORM_WEB
	const bool enable_depth_clamp = !fUsePerspective && has_depth_clamp;
	if (enable_depth_clamp)
		glEnable(GL_DEPTH_CLAMP);
#endif
	glEnable(GL_BLEND); // TODO: Shouldn't this always be enabled? - blending does not work for meshes without this though.

	// TODO: We ignore the additive drawing flag for meshes but instead
	// set the blending mode of the corresponding material. I'm not sure
	// how the two could be combined.
	// TODO: Maybe they can be combined using a pixel shader which does
	// ftransform() and then applies colormod, additive and mod2
	// on the result (with alpha blending).
	//int iAdditive = dwBlitMode & C4GFXBLIT_ADDITIVE;
	//glBlendFunc(GL_SRC_ALPHA, iAdditive ? GL_ONE : GL_ONE_MINUS_SRC_ALPHA);

	// Mesh extents
	const float b = fabs(v2.x - v1.x)/2.0f;
	const float h = fabs(v2.y - v1.y)/2.0f;
	const float l = fabs(v2.z - v1.z)/2.0f;

	// Set up projection matrix first. We do transform and Zoom with the
	// projection matrix, so that lighting is applied to the untransformed/unzoomed
	// mesh.
	StdProjectionMatrix projectionMatrix;
	if (!fUsePerspective)
	{
		// Load the orthographic projection
		projectionMatrix = ProjectionMatrix;

		if (!ApplyZoomAndTransform(ZoomX, ZoomY, Zoom, pTransform, projectionMatrix))
			parity = !parity;

		// Scale so that the mesh fits in (tx,ty,twdt,thgt)
		const float rx = -std::min(v1.x,v2.x) / fabs(v2.x - v1.x);
		const float ry = -std::min(v1.y,v2.y) / fabs(v2.y - v1.y);
		const float dx = tx + rx*twdt;
		const float dy = ty + ry*thgt;

		// Scale so that Z coordinate is between -1 and 1, otherwise parts of
		// the mesh could be clipped away by the near or far clipping plane.
		// Note that this only works for the projection matrix, otherwise
		// lighting is screwed up.

		// This technique might also enable us not to clear the depth buffer
		// after every mesh rendering - we could simply scale the first mesh
		// of the scene so that it's Z coordinate is between 0 and 1, scale
		// the second mesh that it is between 1 and 2, and so on.
		// This of course requires an orthogonal projection so that the
		// meshes don't look distorted - if we should ever decide to use
		// a perspective projection we need to think of something different.
		// Take also into account that the depth is not linear but linear
		// in the logarithm (if I am not mistaken), so goes as 1/z

		// Scale Z so the mesh (including any MeshTransform Z scaling/translation) fits in [-1, 1].
		// GL_DEPTH_CLAMP (when available) also prevents oversized attached meshes from clipping.
		float max_z = mesh.GetBoundingRadius();
		if (MeshTransform)
		{
			const StdMeshMatrix& m = *MeshTransform;
			const float z_row_norm = std::sqrt(m(2, 0) * m(2, 0) + m(2, 1) * m(2, 1) + m(2, 2) * m(2, 2));
			max_z = max_z * z_row_norm + std::fabs(m(2, 3));
		}
		const float scz = (max_z > 1e-6f) ? (1.0f / max_z) : 1.0f;

		Translate(projectionMatrix, dx, dy, 0.0f);
		Scale(projectionMatrix, 1.0f, 1.0f, scz);
	}
	else
	{
		// Perspective projection. This code transforms the projected
		// 3D model into the target area.
		const C4Rect clipRect = GetClipRect();
		projectionMatrix = StdProjectionMatrix::Identity();

		// Back to GL device coordinates
		Translate(projectionMatrix, -1.0f, 1.0f, 0.0f);
		Scale(projectionMatrix, 2.0f/clipRect.Wdt, -2.0f/clipRect.Hgt, 1.0f);

		Translate(projectionMatrix, -clipRect.x, -clipRect.y, 0.0f);
		if (!ApplyZoomAndTransform(ZoomX, ZoomY, Zoom, pTransform, projectionMatrix))
			parity = !parity;

		// Move to target location and compensate for 1.0f aspect
		float ttx = tx, tty = ty, ttwdt = twdt, tthgt = thgt;
		if(twdt > thgt)
		{
			tty += (thgt-twdt)/2.0;
			tthgt = twdt;
		}
		else
		{
			ttx += (twdt-thgt)/2.0;
			ttwdt = thgt;
		}

		Translate(projectionMatrix, ttx, tty, 0.0f);
		Scale(projectionMatrix, ((float)ttwdt)/clipRect.Wdt, ((float)tthgt)/clipRect.Hgt, 1.0f);

		// Return to Clonk coordinate frame
		Scale(projectionMatrix, clipRect.Wdt/2.0, -clipRect.Hgt/2.0, 1.0f);
		Translate(projectionMatrix, 1.0f, -1.0f, 0.0f);

		// Fix for the case when we have different aspect ratios
		const float ta = twdt / thgt;
		const float ma = b / h;
		if(ta <= 1 && ta/ma <= 1)
			Scale(projectionMatrix, std::max(ta, ta/ma), std::max(ta, ta/ma), 1.0f);
		else if(ta >= 1 && ta/ma >= 1)
			Scale(projectionMatrix, std::max(1.0f/ta, ma/ta), std::max(1.0f/ta, ma/ta), 1.0f);

		// Apply perspective projection. After this, x and y range from
		// -1 to 1, and this is mapped into tx/ty/twdt/thgt by the above code.
		// Aspect is 1.0f which is changed above as well.
		Perspective(projectionMatrix, 1.0f/TAN_FOV, 1.0f, 0.1f, 100.0f);
	}

	// Now set up the modelview matrix
	StdMeshMatrix modelviewMatrix;
	if (fUsePerspective)
	{
		// Setup camera position so that the mesh with uniform transformation
		// fits well into a square target (without distortion).
		const float EyeR = l + std::max(b/TAN_FOV, h/TAN_FOV);
		const StdMeshVector Eye = StdMeshVector::Translate(MeshCenter.x, MeshCenter.y, MeshCenter.z + EyeR);

		// Up vector is unit vector in theta direction
		const StdMeshVector Up = StdMeshVector::Translate(0.0f, -1.0f, 0.0f);

		// Fix X axis (???)
		modelviewMatrix = StdMeshMatrix::Scale(-1.0f, 1.0f, 1.0f);

		// center on mesh's bounding box, so that the mesh is really in the center of the viewport
		modelviewMatrix *= StdMeshMatrix::LookAt(Eye, MeshCenter, Up);
	}
	else
	{
		modelviewMatrix = StdMeshMatrix::Identity();
	}

	// Apply mesh transformation matrix
	if (MeshTransform)
	{
		// Apply MeshTransformation (in the Mesh's coordinate system)
		modelviewMatrix *= *MeshTransform;
		// Keep track of parity
		if (mesh_transform_parity) parity = !parity;
	}

	uint32_t dwModClr = BlitModulated ? BlitModulateClr : 0xffffffff;

	const MeshRenderContext ctx(pFoW, GetClipRect(), GetOutRect());

	RenderMeshImpl(projectionMatrix, modelviewMatrix, instance, dwModClr, dwBlitMode, dwPlayerColor, ctx, parity);

	// Reset state
	//glActiveTexture(GL_TEXTURE0);
#ifndef OC_PLATFORM_WEB
	if (enable_depth_clamp)
		glDisable(GL_DEPTH_CLAMP);
#endif
	if (used_depth_slice)
		set_depth_range(0.0, 1.0);
	glDepthMask(GL_TRUE);
	glDisable(GL_DEPTH_TEST);
	glDisable(GL_CULL_FACE);
	glDisable(GL_SAMPLE_ALPHA_TO_COVERAGE);
}

#endif // USE_CONSOLE
