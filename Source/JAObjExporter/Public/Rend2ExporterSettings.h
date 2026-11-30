#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "Rend2ExporterSettings.generated.h"

/**
 * Project Settings > Plugins > JA Rend2 OBJ Exporter
 * Lets you tweak LOD / output layout without recompiling.
 */
UCLASS(config = Editor, defaultconfig, meta = (DisplayName = "JA Rend2 OBJ Exporter"))
class URend2ExporterSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	URend2ExporterSettings();

	/** Which LOD to export geometry from and extract textures against. */
	UPROPERTY(EditAnywhere, config, Category = "Export", meta = (ClampMin = "0"))
	int32 LODIndex = 0;

	/** Optional subfolder (relative to the .obj) to drop extracted textures into, e.g. "textures". Leave blank for same folder as the .obj. */
	UPROPERTY(EditAnywhere, config, Category = "Export")
	FString TextureSubfolder;
};
