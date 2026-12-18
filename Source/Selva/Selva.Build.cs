// Selva - module de jeu principal.

using UnrealBuildTool;

public class Selva : ModuleRules
{
	public Selva(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"PhysicsCore",
			"InputCore",
			"EnhancedInput",
			"NetCore",
			"ProceduralMeshComponent",
			"Landscape",
			"Foliage",
			"RenderCore",
			"RHI",
			"AnimationCore",
			// IA des ennemis (lot 1) : perception, navigation, StateTree.
			"AIModule",
			"NavigationSystem",
			"GameplayTasks",
			"GameplayTags",
			"StateTreeModule",
			"GameplayStateTreeModule",
			// Interface (HUD dessiné en code) : polices Slate, données de la carte en JSON, réglages.
			"Slate",
			"SlateCore",
			"Json",
			"DeveloperSettings",
			// Corps d'Elio : reciblage en jeu du corps animé (RetargetPoseFromMesh).
			"IKRig"
		});

		// Sessions en ligne (Null/LAN pour l'instant ; Steam/EOS plus tard).
		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"OnlineSubsystem",
			// Pose des mains et des pieds du singe sur l'écorce (SolveTwoBoneIK).
			"AnimationCore",
			"OnlineSubsystemUtils",
			// Identifiant en ligne des joueurs (sauvegarde : retrouver les affaires d'un invité).
			"CoreOnline",
			// Voix au micro (lot 6 des mutants) : niveau et extraits pour les voix volées.
			"AudioCaptureCore"
		});

		// Outils de construction des cartes par script (maillages créés à partir de triangles).
		if (Target.bBuildEditor)
		{
			PrivateDependencyModuleNames.AddRange(new string[] { "MeshDescription", "StaticMeshDescription", "UnrealEd", "BSPUtils" });
		}
	}
}
