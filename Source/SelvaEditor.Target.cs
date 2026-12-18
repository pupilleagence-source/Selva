// Selva - cible éditeur (SelvaEditor Win64 Development).

using UnrealBuildTool;

public class SelvaEditorTarget : TargetRules
{
	public SelvaEditorTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Editor;
		DefaultBuildSettings = BuildSettingsVersion.Latest;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		ExtraModuleNames.Add("Selva");
	}
}
