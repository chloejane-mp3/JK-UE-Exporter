#include "Rend2ObjExporter.h"
#include "MaterialBakerUtils.h"
#include "Rend2ExporterSettings.h"

#include "Engine/StaticMesh.h"
#include "StaticMeshResources.h"
#include "Materials/MaterialInterface.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/FeedbackContext.h"
#include "HAL/FileManager.h"

URend2ObjExporter::URend2ObjExporter(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	SupportedClass = UStaticMesh::StaticClass();
	bText = false; // we build the file ourselves so we can also drop textures + .mtl next to it

	// CONFIRMED (via testing): registering under "OBJ" collides with the
	// stock UStaticMeshExporterOBJ, and since 4.27 has no ExportPriority
	// field to arbitrate, the built-in one wins silently -- no baking, no
	// .mtl, nothing from this plugin runs. Sidestepping the collision by
	// using a distinct extension instead. The output file will end in
	// ".r2obj" -- rename it to ".obj" after export (or point Blender's
	// importer at it directly with the extension typed in the filename
	// filter; most importers only care about the file contents, not the
	// literal extension). If you'd rather the file come out as ".obj"
	// directly, the alternative is a post-export rename step, which could
	// be added here later via IFileManager::Move.
	FormatExtension.Add(TEXT("r2obj"));
	FormatDescription.Add(TEXT("Wavefront OBJ, Rend2 textures (Diffuse/Normal/Roughness/Metallic/AO/Emissive)"));
}


namespace
{
	// Simple axis conversion: UE (X fwd, Y right, Z up, left-handed) ->
	// OBJ/common DCC convention (X right, Y up, Z fwd, right-handed).
	// VERIFY against your actual Blender/Substance import expectations --
	// if geometry comes in mirrored or rotated 90 degrees, flip the sign
	// or swap Y/Z here.
	FVector ConvertPosition(const FVector& In)
	{
		return FVector(In.X, In.Z, In.Y);
	}

	FVector ConvertNormal(const FVector& In)
	{
		return FVector(In.X, In.Z, In.Y);
	}

	FString SanitizeName(const FString& In)
	{
		FString Out = In;
		Out.ReplaceInline(TEXT(" "), TEXT("_"));
		return Out;
	}
}

bool URend2ObjExporter::ExportBinary(UObject* Object, const TCHAR* Type, FArchive& Ar, FFeedbackContext* Warn, int32 FileIndex, uint32 PortFlags)
{
	const URend2ExporterSettings* Settings = GetDefault<URend2ExporterSettings>();

	UStaticMesh* StaticMesh = Cast<UStaticMesh>(Object);
	if (!StaticMesh || !StaticMesh->GetRenderData())
	{
		Warn->Logf(ELogVerbosity::Error, TEXT("No render data on %s"), *GetNameSafe(Object));
		return false;
	}

	const int32 NumLODs = StaticMesh->GetRenderData()->LODResources.Num();
	const int32 LODIndex = FMath::Clamp(Settings->LODIndex, 0, FMath::Max(NumLODs - 1, 0));
	if (NumLODs == 0)
	{
		Warn->Logf(ELogVerbosity::Error, TEXT("%s has no LODs"), *GetNameSafe(Object));
		return false;
	}
	if (Settings->LODIndex >= NumLODs)
	{
		Warn->Logf(ELogVerbosity::Warning, TEXT("%s only has %d LOD(s); requested LOD %d, using LOD %d instead"),
			*GetNameSafe(Object), NumLODs, Settings->LODIndex, LODIndex);
	}

	const FStaticMeshLODResources& LOD = StaticMesh->GetRenderData()->LODResources[LODIndex];
	const FPositionVertexBuffer& PosBuffer = LOD.VertexBuffers.PositionVertexBuffer;
	const FStaticMeshVertexBuffer& VertBuffer = LOD.VertexBuffers.StaticMeshVertexBuffer;

	TArray<uint32> Indices;
	LOD.IndexBuffer.GetCopy(Indices);

	const FString MeshName = SanitizeName(StaticMesh->GetName());
	const FString ObjDir = FPaths::GetPath(CurrentFilename);
	const FString OutputDir = Settings->TextureSubfolder.IsEmpty()
		? ObjDir
		: FPaths::Combine(ObjDir, Settings->TextureSubfolder);
	const FString MtlFilename = MeshName + TEXT(".mtl");
	const FString MtlPath = FPaths::Combine(ObjDir, MtlFilename);

	// --- geometry -------------------------------------------------------
	FString Obj;
	Obj += FString::Printf(TEXT("mtllib %s\n"), *MtlFilename);
	Obj += FString::Printf(TEXT("o %s\n"), *MeshName);

	const uint32 NumVerts = PosBuffer.GetNumVertices();
	for (uint32 i = 0; i < NumVerts; ++i)
	{
		const FVector P = ConvertPosition(PosBuffer.VertexPosition(i));
		Obj += FString::Printf(TEXT("v %f %f %f\n"), P.X, P.Y, P.Z);
	}
	for (uint32 i = 0; i < NumVerts; ++i)
	{
		const FVector2D UV = VertBuffer.GetVertexUV(i, 0);
		Obj += FString::Printf(TEXT("vt %f %f\n"), UV.X, 1.0f - UV.Y); // OBJ V is flipped vs UE
	}
	for (uint32 i = 0; i < NumVerts; ++i)
	{
		const FVector N = ConvertNormal(VertBuffer.VertexTangentZ(i));
		Obj += FString::Printf(TEXT("vn %f %f %f\n"), N.X, N.Y, N.Z);
	}

	// --- per-section faces + material texture extraction -----------------
	const TArray<FStaticMaterial>& StaticMaterials = StaticMesh->GetStaticMaterials();
	TMap<UMaterialInterface*, FRend2ExtractedTextures> ExtractedByMaterial;

	FRend2ExtractSettings ExtractSettings;
	ExtractSettings.OutputDir = OutputDir;

	for (const FStaticMeshSection& Section : LOD.Sections)
	{
		UMaterialInterface* Material = StaticMaterials.IsValidIndex(Section.MaterialIndex)
			? StaticMaterials[Section.MaterialIndex].MaterialInterface
			: nullptr;

		const FString SlotName = StaticMaterials.IsValidIndex(Section.MaterialIndex)
			? SanitizeName(StaticMaterials[Section.MaterialIndex].MaterialSlotName.ToString())
			: FString::Printf(TEXT("Slot%d"), Section.MaterialIndex);

		if (Material && !ExtractedByMaterial.Contains(Material))
		{
			FRend2ExtractedTextures Extracted;
			if (ExtractMaterialTexturesForRend2(Material, ExtractSettings, Extracted))
			{
				ExtractedByMaterial.Add(Material, Extracted);
			}
			else
			{
				Warn->Logf(ELogVerbosity::Warning, TEXT("No Diffuse texture found on material %s by parameter name or asset naming convention -- see MaterialBakerUtils.h notes"), *Material->GetName());
			}
		}

		Obj += FString::Printf(TEXT("usemtl %s\n"), *SlotName);

		const uint32 FirstIndex = Section.FirstIndex;
		const uint32 NumTris = Section.NumTriangles;
		for (uint32 t = 0; t < NumTris; ++t)
		{
			// OBJ indices are 1-based; +1 on each.
			const uint32 I0 = Indices[FirstIndex + t * 3 + 0] + 1;
			const uint32 I1 = Indices[FirstIndex + t * 3 + 1] + 1;
			const uint32 I2 = Indices[FirstIndex + t * 3 + 2] + 1;
			Obj += FString::Printf(TEXT("f %d/%d/%d %d/%d/%d %d/%d/%d\n"),
				I0, I0, I0, I1, I1, I1, I2, I2, I2);
		}
	}

	// --- write .obj -------------------------------------------------------
	// Written directly to disk under a real ".obj" extension rather than
	// relying on Ar/CurrentFilename (which will be ".r2obj", since that's
	// the extension this exporter registered under to avoid colliding
	// with the stock exporter). This means you get a normal-looking .obj
	// with no manual rename step. Ar still gets the same content written
	// to it too, in case anything reads the .r2obj file directly.
	const FString RealObjPath = FPaths::Combine(ObjDir, MeshName + TEXT(".obj"));
	FFileHelper::SaveStringToFile(Obj, *RealObjPath);

	FTCHARToUTF8 Converted(*Obj);
	Ar.Serialize((void*)Converted.Get(), Converted.Length());

	// --- write .mtl referencing extracted textures -------------------------
	FString Mtl;
	for (const FStaticMaterial& SM : StaticMaterials)
	{
		if (!SM.MaterialInterface)
		{
			continue;
		}
		const FRend2ExtractedTextures* Extracted = ExtractedByMaterial.Find(SM.MaterialInterface);
		const FString SlotName = SanitizeName(SM.MaterialSlotName.ToString());

		// Texture lines are relative to the .obj/.mtl location, so when a
		// TextureSubfolder is set we need "subfolder/file.png", not just
		// the bare filename.
		auto RelativeTexPath = [&Settings](const FString& AbsPath) -> FString
		{
			const FString Clean = FPaths::GetCleanFilename(AbsPath);
			return Settings->TextureSubfolder.IsEmpty()
				? Clean
				: FPaths::Combine(Settings->TextureSubfolder, Clean);
		};

		Mtl += FString::Printf(TEXT("newmtl %s\n"), *SlotName);
		if (Extracted)
		{
			if (!Extracted->DiffusePath.IsEmpty())
			{
				Mtl += FString::Printf(TEXT("map_Kd %s\n"), *RelativeTexPath(Extracted->DiffusePath));
			}
			if (!Extracted->NormalPath.IsEmpty())
			{
				Mtl += FString::Printf(TEXT("map_Bump %s\n"), *RelativeTexPath(Extracted->NormalPath));
				Mtl += FString::Printf(TEXT("bump %s\n"), *RelativeTexPath(Extracted->NormalPath));
			}
			if (!Extracted->EmissivePath.IsEmpty())
			{
				Mtl += FString::Printf(TEXT("map_Ke %s\n"), *RelativeTexPath(Extracted->EmissivePath));
			}
			// Transparency (foliage/leaves etc): map_d is the standard MTL
			// alpha/dissolve directive. When alpha is packed into the
			// diffuse texture's own alpha channel, this points at the SAME
			// file as map_Kd -- Blender's OBJ importer recognizes that and
			// reuses the one image node, wiring its Alpha output straight
			// into the Principled BSDF's Alpha input. When it's a genuinely
			// separate opacity/mask texture, this points at that instead.
			if (Extracted->bHasTransparency)
			{
				if (Extracted->bAlphaPackedInDiffuse && !Extracted->DiffusePath.IsEmpty())
				{
					Mtl += FString::Printf(TEXT("map_d %s\n"), *RelativeTexPath(Extracted->DiffusePath));
				}
				else if (!Extracted->OpacityPath.IsEmpty())
				{
					Mtl += FString::Printf(TEXT("map_d %s\n"), *RelativeTexPath(Extracted->OpacityPath));
				}
			}
			// OBJ/MTL has no standard Roughness/Metallic/AO slots; these
			// still get exported as separate PNGs (see the log for exactly
			// which ones were found), just referenced here as comments so
			// the paths are visible on open. Combine into a packed RMO in
			// Substance, then wire that into your .mtr/shader directly --
			// same plan as Height.
			if (!Extracted->RoughnessPath.IsEmpty())
			{
				Mtl += FString::Printf(TEXT("# roughness_map %s\n"), *RelativeTexPath(Extracted->RoughnessPath));
			}
			if (!Extracted->MetallicPath.IsEmpty())
			{
				Mtl += FString::Printf(TEXT("# metallic_map %s\n"), *RelativeTexPath(Extracted->MetallicPath));
			}
			if (!Extracted->AmbientOcclusionPath.IsEmpty())
			{
				Mtl += FString::Printf(TEXT("# ao_map %s\n"), *RelativeTexPath(Extracted->AmbientOcclusionPath));
			}
		}
		Mtl += TEXT("\n");
	}
	FFileHelper::SaveStringToFile(Mtl, *MtlPath);

	return true;
}
