using UnrealBuildTool;

public class SnowGroom : ModuleRules
{
	public SnowGroom(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new string[] {
			"Core", "CoreUObject", "Engine", "InputCore", "Slate", "SlateCore", "RenderCore", "RHI",
			"ProceduralMeshComponent", "MeshDescription", "StaticMeshDescription", "AudioMixer", "UMG"
		});
	}
}
