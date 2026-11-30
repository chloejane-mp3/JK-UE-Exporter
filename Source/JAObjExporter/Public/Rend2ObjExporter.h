#pragma once

#include "CoreMinimal.h"
#include "Exporters/Exporter.h"
#include "Rend2ObjExporter.generated.h"

/**
 * Adds a "Rend2 OBJ" export option (extension .r2obj) alongside the
 * Content Browser's existing "Export as OBJ" for UStaticMesh -- rather
 * than trying to replace the built-in exporter, which 4.27 has no
 * mechanism to force (no ExportPriority field). Bakes materials to
 * Diffuse/Normal/RMO/Emissive(/Height) PNGs and writes a real .obj + .mtl
 * referencing them, straight to disk under normal .obj/.mtl extensions
 * (see ExportBinary -- it writes to disk directly rather than relying on
 * the engine's own file-write path, specifically so the output doesn't
 * end up stuck with the .r2obj extension).
 *
 * Registration is automatic: UExporter subclasses register themselves via
 * their CDO -- no manual setup needed beyond enabling the plugin.
 */
UCLASS()
class URend2ObjExporter : public UExporter
{
	GENERATED_BODY()

public:
	URend2ObjExporter(const FObjectInitializer& ObjectInitializer);

	virtual bool ExportBinary(UObject* Object, const TCHAR* Type, FArchive& Ar, FFeedbackContext* Warn, int32 FileIndex = 0, uint32 PortFlags = 0) override;
};
