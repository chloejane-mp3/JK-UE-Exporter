#include "JAObjExporterModule.h"

#define LOCTEXT_NAMESPACE "FJAObjExporterModule"

void FJAObjExporterModule::StartupModule()
{
	// No manual registration needed: UExporter subclasses register
	// themselves automatically when their CDO is created (Unreal's
	// exporter registry scans all UExporter subclasses via reflection).
	// See URend2ObjExporter's constructor for the actual registration
	// data (SupportedClass, FormatExtension, ExportPriority).
	UE_LOG(LogTemp, Log, TEXT("JAObjExporter module loaded."));
}

void FJAObjExporterModule::ShutdownModule()
{
}

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FJAObjExporterModule, JAObjExporter)
