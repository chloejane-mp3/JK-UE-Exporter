#include "MaterialBakerUtils.h"

#include "Engine/Texture2D.h"
#include "Modules/ModuleManager.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"

namespace
{
	bool SavePixelsAsPNG(const TArray<FColor>& Pixels, const FIntPoint& Size, const FString& Filename)
	{
		if (Pixels.Num() != Size.X * Size.Y)
		{
			UE_LOG(LogTemp, Error, TEXT("Pixel count mismatch writing %s"), *Filename);
			return false;
		}

		IImageWrapperModule& ImageWrapperModule = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
		TSharedPtr<IImageWrapper> ImageWrapper = ImageWrapperModule.CreateImageWrapper(EImageFormat::PNG);
		if (!ImageWrapper.IsValid())
		{
			return false;
		}

		ImageWrapper->SetRaw(Pixels.GetData(), Pixels.Num() * sizeof(FColor), Size.X, Size.Y, ERGBFormat::BGRA, 8);
		const TArray64<uint8> PNGData = ImageWrapper->GetCompressed(100);

		return FFileHelper::SaveArrayToFile(TArray<uint8>(PNGData), *Filename);
	}

	// "Contains" keywords (full words) per property -- matched as
	// case-insensitive substrings against each used texture's asset name.
	TArray<FString> GetContainsKeywordsForProperty(EMaterialProperty Property)
	{
		switch (Property)
		{
		case MP_BaseColor:        return { TEXT("diffuse"), TEXT("basecolor"), TEXT("base_color"), TEXT("albedo") };
		case MP_Normal:           return { TEXT("normal") };
		case MP_Roughness:        return { TEXT("roughness") };
		case MP_Metallic:         return { TEXT("metallic"), TEXT("metalness") };
		case MP_AmbientOcclusion: return { TEXT("occlusion"), TEXT("cavity") };
		case MP_EmissiveColor:    return { TEXT("emissive"), TEXT("emission") };
		case MP_OpacityMask:      // fall through -- opacity and opacity-mask
		case MP_Opacity:          return { TEXT("opacity"), TEXT("alpha"), TEXT("mask") };
		default:                  return {};
		}
	}

	// Short suffix/token codes per property -- matched as an EXACT token
	// after splitting the asset name on "_"/"-" (e.g. "T_Wall_BC" ->
	// tokens ["t","wall","bc"]). Kept separate from the contains-keywords
	// above and checked as exact matches, since short codes like "d" or
	// "n" would produce false positives as substrings.
	TArray<FString> GetSuffixTokensForProperty(EMaterialProperty Property)
	{
		switch (Property)
		{
		case MP_BaseColor:        return { TEXT("d"), TEXT("bc"), TEXT("alb") };
		case MP_Normal:           return { TEXT("n"), TEXT("nrm"), TEXT("norm") };
		case MP_Roughness:        return { TEXT("r"), TEXT("rough") };
		case MP_Metallic:         return { TEXT("m"), TEXT("metal") };
		case MP_AmbientOcclusion: return { TEXT("ao"), TEXT("occ") };
		case MP_EmissiveColor:    return { TEXT("e"), TEXT("em"), TEXT("emit"), TEXT("glow") };
		case MP_OpacityMask:      // fall through
		case MP_Opacity:          return { TEXT("o"), TEXT("a"), TEXT("op"), TEXT("mask"), TEXT("msk") };
		default:                  return {};
		}
	}

	bool TextureNameMatchesProperty(const FString& AssetName, EMaterialProperty Property)
	{
		const FString Lower = AssetName.ToLower();

		for (const FString& Keyword : GetContainsKeywordsForProperty(Property))
		{
			if (Lower.Contains(Keyword))
			{
				return true;
			}
		}

		TArray<FString> Tokens;
		Lower.Replace(TEXT("-"), TEXT("_")).ParseIntoArray(Tokens, TEXT("_"), true);
		const TArray<FString> SuffixTokens = GetSuffixTokensForProperty(Property);
		for (const FString& Token : Tokens)
		{
			if (SuffixTokens.Contains(Token))
			{
				return true;
			}
		}

		return false;
	}

	// First pass: match by texture PARAMETER name (e.g. a Material
	// Instance's "Diffuse" parameter). More authoritative than asset-name
	// guessing when available, since it reflects the material author's
	// actual intent rather than a naming convention on the underlying
	// asset -- a parameter named "Diffuse" might point at a texture asset
	// named nothing more specific than "T_Flora_04".
	// VERIFY: GetAllTextureParameterInfo is a long-standing
	// UMaterialInterface API; signature/behavior should be stable in
	// 4.27 but flagging in case your engine build differs.
	UTexture* FindTextureByParameterName(UMaterialInterface* MaterialInterface, EMaterialProperty Property)
	{
		TArray<FMaterialParameterInfo> ParamInfo;
		TArray<FGuid> ParamIds;
		MaterialInterface->GetAllTextureParameterInfo(ParamInfo, ParamIds);

		UTexture* Match = nullptr;
		int32 NumMatches = 0;
		for (const FMaterialParameterInfo& Info : ParamInfo)
		{
			if (TextureNameMatchesProperty(Info.Name.ToString(), Property))
			{
				UTexture* Tex = nullptr;
				if (MaterialInterface->GetTextureParameterValue(Info.Name, Tex) && Tex)
				{
					if (!Match)
					{
						Match = Tex;
					}
					++NumMatches;
				}
			}
		}

		if (NumMatches > 1)
		{
			UE_LOG(LogTemp, Warning, TEXT("[Rend2Extract] Multiple texture PARAMETERS matched property %d on %s -- using first match (%s)."),
				static_cast<int32>(Property), *MaterialInterface->GetName(), *Match->GetName());
		}

		return Match;
	}

	// Fallback: scans every texture used anywhere in the material's graph
	// (via GetUsedTextures -- works regardless of how deeply nested in
	// Material Functions, whether it's parameterized, or hardcoded) and
	// matches by the texture ASSET's own name instead. Needed for
	// materials that don't expose the relevant texture as a parameter at
	// all (e.g. hardcoded inside a master material's function).
	UTexture* FindTextureByAssetNameConvention(UMaterialInterface* MaterialInterface, EMaterialProperty Property)
	{
		TArray<UTexture*> UsedTextures;
		MaterialInterface->GetUsedTextures(UsedTextures, EMaterialQualityLevel::Num, true, ERHIFeatureLevel::Num, true);

		UTexture* Match = nullptr;
		int32 NumMatches = 0;
		for (UTexture* Tex : UsedTextures)
		{
			if (Tex && TextureNameMatchesProperty(Tex->GetName(), Property))
			{
				if (!Match)
				{
					Match = Tex;
				}
				++NumMatches;
			}
		}

		if (NumMatches > 1)
		{
			UE_LOG(LogTemp, Warning, TEXT("[Rend2Extract] Multiple textures matched property %d on %s by asset name -- using first match (%s). Check for ambiguous naming if this picked the wrong one."),
				static_cast<int32>(Property), *MaterialInterface->GetName(), *Match->GetName());
		}

		return Match;
	}

	// Finds a texture matching the given property, trying parameter-name
	// matching first (more authoritative when the material exposes texture
	// parameters) and falling back to asset-name convention matching
	// otherwise (needed for hardcoded/non-parameterized textures, e.g. a
	// master material with the texture wired directly inside a function).
	//
	// Deliberately simple and convention-based rather than precise: this
	// won't know which pin a texture is "really" wired to, just guesses
	// from naming. If neither pass finds a match, check the Output Log
	// warning and, if needed, extend the keyword/suffix lists above to
	// match your actual naming convention.
	UTexture* FindBoundTexture(UMaterialInterface* MaterialInterface, EMaterialProperty Property)
	{
		if (!MaterialInterface)
		{
			return nullptr;
		}

		if (UTexture* ByParam = FindTextureByParameterName(MaterialInterface, Property))
		{
			return ByParam;
		}

		return FindTextureByAssetNameConvention(MaterialInterface, Property);
	}

	// Exports a UTexture2D's original (uncompressed, editor-only) source
	// data as a PNG. Reading from Source rather than GPU-resident platform
	// data means this works regardless of what compression format the
	// texture is set to import as.
	bool ExportTextureToPNG(UTexture* Texture, const FString& OutPath)
	{
		UTexture2D* Tex2D = Cast<UTexture2D>(Texture);
		if (!Tex2D)
		{
			return false;
		}

		FTextureSource& Source = Tex2D->Source;
		if (!Source.IsValid())
		{
			return false;
		}

		const int32 SizeX = Source.GetSizeX();
		const int32 SizeY = Source.GetSizeY();
		const ETextureSourceFormat Format = Source.GetFormat();

		TArray64<uint8> RawData;
		if (!Source.GetMipData(RawData, 0))
		{
			UE_LOG(LogTemp, Warning, TEXT("Could not read source mip data for texture %s"), *Texture->GetName());
			return false;
		}

		TArray<FColor> Pixels;
		Pixels.SetNumUninitialized(SizeX * SizeY);

		if (Format == TSF_BGRA8)
		{
			FMemory::Memcpy(Pixels.GetData(), RawData.GetData(), SizeX * SizeY * sizeof(FColor));
		}
		else if (Format == TSF_RGBA8 || Format == TSF_RGBA16)
		{
			// RGBA16 gets truncated to 8-bit here -- fine for Diffuse/
			// Normal/Roughness/Metallic/AO/Emissive at typical asset
			// quality, but flag if you're working with genuine HDR source
			// data and need the full precision preserved.
			const int32 BytesPerPixel = (Format == TSF_RGBA16) ? 8 : 4;
			const int32 BytesPerChannel = (Format == TSF_RGBA16) ? 2 : 1;
			const uint8* Src = RawData.GetData();
			for (int32 i = 0; i < SizeX * SizeY; ++i)
			{
				const uint8* P = Src + i * BytesPerPixel;
				Pixels[i] = FColor(P[0 * BytesPerChannel], P[1 * BytesPerChannel], P[2 * BytesPerChannel], P[3 * BytesPerChannel]);
			}
		}
		else if (Format == TSF_G8)
		{
			const uint8* Src = RawData.GetData();
			for (int32 i = 0; i < SizeX * SizeY; ++i)
			{
				Pixels[i] = FColor(Src[i], Src[i], Src[i], 255);
			}
		}
		else
		{
			// VERIFY: other source formats (BGRE8 HDR, G16, RGBA32F, ASTC
			// source variants, etc.) not handled -- add a case here if a
			// specific texture needs it. Failing cleanly rather than
			// writing garbage.
			UE_LOG(LogTemp, Warning, TEXT("Unhandled texture source format (%d) for %s -- skipping"), static_cast<int32>(Format), *Texture->GetName());
			return false;
		}

		return SavePixelsAsPNG(Pixels, FIntPoint(SizeX, SizeY), OutPath);
	}

	FString ChannelPath(const FString& OutputDir, const FString& MaterialName, const TCHAR* Channel)
	{
		return FPaths::Combine(OutputDir, FString::Printf(TEXT("%s_%s.png"), *MaterialName, Channel));
	}

	// Finds + exports one channel, returns the output path on success or
	// an empty string if nothing was found/exportable.
	FString TryExtractChannel(UMaterialInterface* Material, EMaterialProperty Property, const FString& OutputDir, const FString& MatName, const TCHAR* ChannelLabel)
	{
		UTexture* Tex = FindBoundTexture(Material, Property);
		if (!Tex)
		{
			return FString();
		}
		const FString Path = ChannelPath(OutputDir, MatName, ChannelLabel);
		if (!ExportTextureToPNG(Tex, Path))
		{
			return FString();
		}
		return Path;
	}
}

bool ExtractMaterialTexturesForRend2(UMaterialInterface* Material, const FRend2ExtractSettings& Settings, FRend2ExtractedTextures& OutResult)
{
	if (!Material)
	{
		return false;
	}

	IFileManager::Get().MakeDirectory(*Settings.OutputDir, true);
	const FString MatName = Material->GetName();

	// Diffuse is looked up as a texture pointer (not just via
	// TryExtractChannel) because we need it below to check whether the
	// Opacity/OpacityMask input resolves to this SAME texture (alpha
	// packed in diffuse) or a separate one.
	UTexture* DiffuseTex = FindBoundTexture(Material, MP_BaseColor);
	if (DiffuseTex)
	{
		const FString Path = ChannelPath(Settings.OutputDir, MatName, TEXT("Diffuse"));
		if (ExportTextureToPNG(DiffuseTex, Path))
		{
			OutResult.DiffusePath = Path;
		}
	}

	OutResult.NormalPath = TryExtractChannel(Material, MP_Normal, Settings.OutputDir, MatName, TEXT("Normal"));
	OutResult.RoughnessPath = TryExtractChannel(Material, MP_Roughness, Settings.OutputDir, MatName, TEXT("Roughness"));
	OutResult.MetallicPath = TryExtractChannel(Material, MP_Metallic, Settings.OutputDir, MatName, TEXT("Metallic"));
	OutResult.AmbientOcclusionPath = TryExtractChannel(Material, MP_AmbientOcclusion, Settings.OutputDir, MatName, TEXT("AO"));
	OutResult.EmissivePath = TryExtractChannel(Material, MP_EmissiveColor, Settings.OutputDir, MatName, TEXT("Emissive"));

	// --- transparency (foliage/leaves etc) -----------------------------
	// VERIFY: GetBlendMode() is a long-standing UMaterialInterface API;
	// should be stable in 4.27.
	const EBlendMode Blend = Material->GetBlendMode();
	OutResult.bHasTransparency = (Blend == BLEND_Masked || Blend == BLEND_Translucent);

	if (OutResult.bHasTransparency)
	{
		UTexture* OpacityTex = FindBoundTexture(Material, MP_OpacityMask);
		if (!OpacityTex)
		{
			OpacityTex = FindBoundTexture(Material, MP_Opacity);
		}

		if (OpacityTex && DiffuseTex && OpacityTex == DiffuseTex)
		{
			// Same texture object as Diffuse -- alpha is packed into the
			// diffuse texture's own alpha channel (common for foliage).
			// No separate export needed; the .mtl writer will point map_d
			// at the same PNG as map_Kd, which Blender's OBJ importer
			// recognizes and reuses as a single image node with Alpha
			// wired into the Principled BSDF automatically.
			// VERIFY: this Blender behavior (reusing the image and wiring
			// Alpha when map_d == map_Kd) is based on general knowledge of
			// how Blender's OBJ importer handles this case -- worth
			// confirming on an actual test import.
			OutResult.bAlphaPackedInDiffuse = true;
		}
		else if (OpacityTex)
		{
			const FString Path = ChannelPath(Settings.OutputDir, MatName, TEXT("Opacity"));
			if (ExportTextureToPNG(OpacityTex, Path))
			{
				OutResult.OpacityPath = Path;
			}
		}
		else
		{
			UE_LOG(LogTemp, Warning, TEXT("[Rend2Extract] %s has a Masked/Translucent blend mode but no Opacity/OpacityMask texture could be found -- alpha won't be wired into the .mtl for this material."), *MatName);
		}
	}

	return !OutResult.DiffusePath.IsEmpty();
}
