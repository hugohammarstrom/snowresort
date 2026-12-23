using UnrealBuildTool;

public class SnowGroomEditorTarget : TargetRules
{
	public SnowGroomEditorTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Editor;
		DefaultBuildSettings = BuildSettingsVersion.V8;
		IncludeOrderVersion = EngineIncludeOrderVersion.Unreal5_9;
		ExtraModuleNames.Add("SnowGroom");
	}
}
