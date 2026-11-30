#pragma once

#include "CoreMinimal.h"
#include "Materials/MaterialInterface.h"

class UMaterialInterface;

/**
 * File paths for one material's extracted Rend2 texture set.
 * Empty string = that map wasn't found/exported.
 *
 * NOTE: this is direct texture EXTRACTION by naming convention, not
 * shader baking and not graph-precise. It calls GetUsedTextures() to
 * find every texture used anywhere in the material (regardless of how
 * deeply nested in Material Functions, parameterized or hardcoded), then
 * matches each one to a channel by its ASSET NAME (e.g. T_Wall_Diffuse,
 * T_Wall_BC, T_Wall_N -- see the keyword/suffix lists in
 * MaterialBakerUtils.cpp). It does NOT know which pin a texture is
 * actually wired to -- it's guessing from naming convention, which
 * covers the vast majority of real asset-pack materials but isn't
 * graph-accurate. If a material's textures don't follow a recognizable
 * naming convention, or a material genuinely builds a channel from
 * multiple blended textures with no single "the" texture for that
 * channel, this will find nothing/find the wrong one for that channel --
 * check the Output Log warnings, and extend the keyword/suffix lists if
 * your naming convention isn't covered. Shader baking can be revisited
 * later if a specific material needs true procedural flattening.
 */
struct FRend2ExtractedTextures
{
	FString DiffusePath;
	FString NormalPath;
	FString RoughnessPath;
	FString MetallicPath;
	FString AmbientOcclusionPath;
	FString EmissivePath;

	// Transparency detection (for foliage/leaves etc). bHasTransparency is
	// true if the material's blend mode is Masked or Translucent.
	// bAlphaPackedInDiffuse is true if the Opacity/OpacityMask input
	// resolves to the SAME texture as Diffuse (very common for foliage --
	// SpeedTree-style packs usually pack alpha into the diffuse texture's
	// own alpha channel), in which case the .mtl's map_d re-references the
	// diffuse PNG directly rather than a separate file. If it's a genuinely
	// separate opacity/mask texture, that gets exported to OpacityPath
	// instead.
	bool bHasTransparency = false;
	bool bAlphaPackedInDiffuse = false;
	FString OpacityPath;
};

struct FRend2ExtractSettings
{
	FString OutputDir;
};

/**
 * Finds and exports whichever of Diffuse/Normal/Roughness/Metallic/AO/
 * Emissive can be matched by naming convention among this material's used
 * textures, saving each as its own PNG under Settings.OutputDir, named
 * "<MaterialName>_<Channel>.png". No packing -- RMO/Height packing is a
 * manual Substance step for now.
 *
 * Returns true if at least Diffuse was found and exported.
 */
bool ExtractMaterialTexturesForRend2(UMaterialInterface* Material, const FRend2ExtractSettings& Settings, FRend2ExtractedTextures& OutResult);
