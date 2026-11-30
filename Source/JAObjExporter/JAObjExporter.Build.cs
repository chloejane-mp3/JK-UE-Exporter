using UnrealBuildTool;

public class JAObjExporter : ModuleRules
{
	public JAObjExporter(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
		});

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"UnrealEd",
			"ImageWrapper",     // PNG writing
			"RenderCore",
			"RHI",
			"AssetTools",
			"EditorScriptingUtilities",
			"DeveloperSettings",
		});

		// NOTE: dropped the "MaterialBaking" module dependency -- we no
		// longer bake materials through IMaterialBakingModule (that
		// pipeline turned out to be unreliable for real-world materials,
		// even via UE's own built-in bake tool). MaterialBakerUtils.cpp
		// now reads textures directly off each material's expression graph
		// instead, which needs no plugin dependency beyond what's already
		// listed here.
	}
}
