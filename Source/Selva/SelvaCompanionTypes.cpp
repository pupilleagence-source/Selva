// Selva - compagnons IA : types communs.

#include "SelvaCompanionTypes.h"

#include "SelvaItemDefinition.h"
#include "UObject/Package.h"

namespace
{
	USelvaSurvivorProfile* MakeProfile(FName Id, const TCHAR* Role, const FLinearColor& Tint)
	{
		USelvaSurvivorProfile* P = NewObject<USelvaSurvivorProfile>(GetTransientPackage(), FName(*FString::Printf(TEXT("Survivant_%s"), *Id.ToString())));
		P->AddToRoot(); // fiche en code : vit toute la partie
		P->SurvivorId = Id;
		P->DisplayName = FText::FromName(Id);
		P->Role = FText::FromString(Role);
		P->Tint = Tint;
		return P;
	}
}

const TArray<FName>& USelvaSurvivorProfile::GetRoster()
{
	static const TArray<FName> Roster = { TEXT("Elio"), TEXT("Allan"), TEXT("Leny"), TEXT("Ronnie") };
	return Roster;
}

USelvaSurvivorProfile* USelvaSurvivorProfile::GetBuiltIn(FName SurvivorId)
{
	static TMap<FName, USelvaSurvivorProfile*> Cache;
	if (USelvaSurvivorProfile** Found = Cache.Find(SurvivorId))
	{
		return *Found;
	}
	USelvaSurvivorProfile* P = nullptr;
	if (SurvivorId == TEXT("Elio"))
	{
		// Commando : engage tôt, tient bien, soigne correctement (secourisme de terrain).
		P = MakeProfile(SurvivorId, TEXT("commando"), FLinearColor(0.55f, 0.75f, 0.35f));
		P->EngageRange = 1700.f;
		P->FleeHealthPct = 0.2f;
		P->HealAmount = 15.f;
		P->PreferredWeapon = SelvaItems::Ids::Spear;
	}
	else if (SurvivorId == TEXT("Allan"))
	{
		// Journaliste caméraman : prudent, ramasse vite (il a l'œil pour ce qui traîne).
		P = MakeProfile(SurvivorId, TEXT("journaliste caméraman"), FLinearColor(0.45f, 0.65f, 1.f));
		P->EngageRange = 900.f;
		P->FleeHealthPct = 0.35f;
		P->ResumeHealthPct = 0.65f;
		P->PickupTime = 0.35f;
	}
	else if (SurvivorId == TEXT("Leny"))
	{
		// Légionnaire : le plus combatif, ne recule qu'au dernier moment.
		P = MakeProfile(SurvivorId, TEXT("légionnaire"), FLinearColor(1.f, 0.45f, 0.3f));
		P->EngageRange = 2200.f;
		P->FleeHealthPct = 0.12f;
		P->ResumeHealthPct = 0.35f;
		P->PreferredWeapon = SelvaItems::Ids::Club;
	}
	else if (SurvivorId == TEXT("Ronnie"))
	{
		// Scientifique : soigne mieux et plus souvent, se bat peu.
		P = MakeProfile(SurvivorId, TEXT("scientifique"), FLinearColor(0.95f, 0.9f, 0.6f));
		P->EngageRange = 1000.f;
		P->FleeHealthPct = 0.3f;
		P->HealAmount = 30.f;
		P->HealCooldown = 20.f;
		P->HealBelowPct = 0.6f;
	}
	Cache.Add(SurvivorId, P);
	return P;
}

namespace SelvaCompanions
{
	FString OrderName(ESelvaCompanionOrder Order)
	{
		switch (Order)
		{
		case ESelvaCompanionOrder::Follow: return TEXT("Suivre");
		case ESelvaCompanionOrder::Wait: return TEXT("Attendre ici");
		case ESelvaCompanionOrder::MoveTo: return TEXT("Aller là");
		case ESelvaCompanionOrder::Gather: return TEXT("Ramasser");
		case ESelvaCompanionOrder::Build: return TEXT("Aider à construire");
		case ESelvaCompanionOrder::Defend: return TEXT("Défendre / attaquer");
		case ESelvaCompanionOrder::Free: return TEXT("Libre");
		default: return TEXT("?");
		}
	}

	FString ActivityName(ESelvaCompanionActivity Activity)
	{
		switch (Activity)
		{
		case ESelvaCompanionActivity::Idle: return TEXT("au repos");
		case ESelvaCompanionActivity::Following: return TEXT("suit");
		case ESelvaCompanionActivity::Waiting: return TEXT("attend");
		case ESelvaCompanionActivity::Moving: return TEXT("se déplace");
		case ESelvaCompanionActivity::Gathering: return TEXT("ramasse");
		case ESelvaCompanionActivity::Delivering: return TEXT("rapporte");
		case ESelvaCompanionActivity::Chopping: return TEXT("coupe du bois");
		case ESelvaCompanionActivity::Fighting: return TEXT("se bat");
		case ESelvaCompanionActivity::Fleeing: return TEXT("fuit");
		case ESelvaCompanionActivity::Reviving: return TEXT("relève un allié");
		case ESelvaCompanionActivity::Healing: return TEXT("soigne");
		case ESelvaCompanionActivity::Downed: return TEXT("à terre");
		case ESelvaCompanionActivity::Dead: return TEXT("mort");
		default: return TEXT("?");
		}
	}

	bool ParseOrder(const FString& Text, ESelvaCompanionOrder& Out)
	{
		const FString T = Text.ToLower();
		if (T == TEXT("follow") || T == TEXT("suivre")) { Out = ESelvaCompanionOrder::Follow; return true; }
		if (T == TEXT("wait") || T == TEXT("attendre")) { Out = ESelvaCompanionOrder::Wait; return true; }
		if (T == TEXT("moveto") || T == TEXT("aller")) { Out = ESelvaCompanionOrder::MoveTo; return true; }
		if (T == TEXT("gather") || T == TEXT("ramasser")) { Out = ESelvaCompanionOrder::Gather; return true; }
		if (T == TEXT("build") || T == TEXT("construire")) { Out = ESelvaCompanionOrder::Build; return true; }
		if (T == TEXT("defend") || T == TEXT("attack") || T == TEXT("defendre")) { Out = ESelvaCompanionOrder::Defend; return true; }
		if (T == TEXT("free") || T == TEXT("libre")) { Out = ESelvaCompanionOrder::Free; return true; }
		return false;
	}

	FName ParseSurvivor(const FString& Text)
	{
		for (const FName& Id : USelvaSurvivorProfile::GetRoster())
		{
			if (Id.ToString().Equals(Text, ESearchCase::IgnoreCase))
			{
				return Id;
			}
		}
		return NAME_None;
	}
}
