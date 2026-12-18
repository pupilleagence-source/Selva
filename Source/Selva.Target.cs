// Selva - cible jeu (packaging).

using UnrealBuildTool;

public class SelvaTarget : TargetRules
{
	public SelvaTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Game;
		DefaultBuildSettings = BuildSettingsVersion.Latest;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		ExtraModuleNames.Add("Selva");
	}
}
