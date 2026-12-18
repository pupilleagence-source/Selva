// Selva - expérience, niveaux et compétences (voir l'en-tête).

#include "SelvaSkillsComponent.h"

#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Controller.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Net/UnrealNetwork.h"
#include "TimerManager.h"
#include "Selva.h"
#include "SelvaCharacter.h"
#include "SelvaEnemyCharacter.h"
#include "SelvaHUD.h"
#include "SelvaInventoryComponent.h"
#include "SelvaPlayerState.h"
#include "SelvaSaveGame.h"
#include "SelvaSaveSubsystem.h"
#include "SelvaSurvivalComponent.h"

namespace SelvaSkillsTuning
{
	// Effet par rang.
	static constexpr float SpeedPerRank = 0.03f;
	static constexpr float DamageTakenPerRank = 0.05f;
	static constexpr float MeleePerRank = 0.08f;
	static constexpr float StaminaPerRank = 0.10f;
	static constexpr float CarryPerRank = 3.f;
	static constexpr float HealthPerRank = 10.f;
	static constexpr float RegenPerRank = 0.10f;
	static constexpr float LuckPerRank = 0.06f;
	// Ordre de dépense automatique des compagnons IA.
	static const ESelvaSkill BotOrder[] = { ESelvaSkill::Health, ESelvaSkill::Strength, ESelvaSkill::Robustness,
		ESelvaSkill::Physique, ESelvaSkill::Speed, ESelvaSkill::Luck };
	/** Tests : chance forcée (< 0 : tirage normal). */
	static float ForcedLuck = -1.f;
}

USelvaSkillsComponent::USelvaSkillsComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
	Ranks.Init(0, NumSkills);
}

void USelvaSkillsComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(USelvaSkillsComponent, Xp);
	DOREPLIFETIME(USelvaSkillsComponent, Ranks);
}

bool USelvaSkillsComponent::HasAuth() const
{
	return GetOwner() && GetOwner()->HasAuthority();
}

USelvaSkillsComponent* USelvaSkillsComponent::Get(const AActor* Actor)
{
	if (!Actor)
	{
		return nullptr;
	}
	if (const ASelvaPlayerState* PS = Cast<ASelvaPlayerState>(Actor))
	{
		return PS->GetSkills();
	}
	if (const APawn* Pawn = Cast<APawn>(Actor))
	{
		const ASelvaPlayerState* PS = Pawn->GetPlayerState<ASelvaPlayerState>();
		return PS ? PS->GetSkills() : nullptr;
	}
	if (const AController* Controller = Cast<AController>(Actor))
	{
		const ASelvaPlayerState* PS = Controller->GetPlayerState<ASelvaPlayerState>();
		return PS ? PS->GetSkills() : nullptr;
	}
	// Projectile, piège... : son instigateur, sinon son propriétaire.
	if (const APawn* Instigator = Actor->GetInstigator(); Instigator && Instigator != Actor)
	{
		return Get(Instigator);
	}
	const AActor* Owner = Actor->GetOwner();
	return Owner && Owner != Actor ? Get(Owner) : nullptr;
}

// ---------------------------------------------------------------------------------------
// Niveaux
// ---------------------------------------------------------------------------------------

int32 USelvaSkillsComponent::XpForLevel(int32 Level)
{
	// Somme des paliers 1..Level-1 : 100 + 150 + 200... (suite arithmétique).
	const int64 N = FMath::Max(Level - 1, 0);
	return static_cast<int32>(N * XpPerLevelBase + XpPerLevelStep * N * (N - 1) / 2);
}

int32 USelvaSkillsComponent::LevelForXp(int32 InXp)
{
	int32 Level = 1;
	while (Level < MaxLevel && InXp >= XpForLevel(Level + 1))
	{
		++Level;
	}
	return Level;
}

int32 USelvaSkillsComponent::GetRank(ESelvaSkill Skill) const
{
	const int32 Index = static_cast<int32>(Skill);
	return Ranks.IsValidIndex(Index) ? Ranks[Index] : 0;
}

int32 USelvaSkillsComponent::GetSpentPoints() const
{
	int32 Spent = 0;
	for (const uint8 Rank : Ranks)
	{
		Spent += Rank;
	}
	return Spent;
}

int32 USelvaSkillsComponent::GetUnspentPoints() const
{
	return FMath::Max(0, GetLevel() - 1 - GetSpentPoints());
}

float USelvaSkillsComponent::GetLevelProgress(int32* OutInLevel, int32* OutNeeded) const
{
	const int32 Level = GetLevel();
	const int32 Start = XpForLevel(Level);
	const int32 Needed = Level >= MaxLevel ? 0 : XpForLevel(Level + 1) - Start;
	const int32 InLevel = Xp - Start;
	if (OutInLevel) *OutInLevel = InLevel;
	if (OutNeeded) *OutNeeded = Needed;
	return Needed > 0 ? FMath::Clamp(static_cast<float>(InLevel) / Needed, 0.f, 1.f) : 1.f;
}

FString USelvaSkillsComponent::GetSkillName(ESelvaSkill Skill)
{
	switch (Skill)
	{
	case ESelvaSkill::Speed: return TEXT("Vitesse");
	case ESelvaSkill::Robustness: return TEXT("Robustesse");
	case ESelvaSkill::Strength: return TEXT("Force");
	case ESelvaSkill::Physique: return TEXT("Physique");
	case ESelvaSkill::Health: return TEXT("Santé");
	case ESelvaSkill::Luck: return TEXT("Chance");
	default: return TEXT("?");
	}
}

FString USelvaSkillsComponent::GetSkillEffect(ESelvaSkill Skill)
{
	switch (Skill)
	{
	case ESelvaSkill::Speed: return TEXT("+3 % de vitesse de déplacement par rang");
	case ESelvaSkill::Robustness: return TEXT("-5 % de dégâts subis par rang");
	case ESelvaSkill::Strength: return TEXT("+8 % de dégâts de mêlée et de coupe par rang");
	case ESelvaSkill::Physique: return TEXT("+10 % d'endurance et +3 kg portés par rang");
	case ESelvaSkill::Health: return TEXT("+10 PV max et +10 % de régénération par rang");
	case ESelvaSkill::Luck: return TEXT("+6 % de butin en plus et de munition gardée par rang");
	default: return FString();
	}
}

FString USelvaSkillsComponent::GetSkillTotal(ESelvaSkill Skill, int32 Rank)
{
	using namespace SelvaSkillsTuning;
	if (Rank <= 0)
	{
		return TEXT("aucun effet");
	}
	switch (Skill)
	{
	case ESelvaSkill::Speed: return FString::Printf(TEXT("+%d %% de vitesse"), FMath::RoundToInt(Rank * SpeedPerRank * 100.f));
	case ESelvaSkill::Robustness: return FString::Printf(TEXT("-%d %% de dégâts subis"), FMath::RoundToInt(Rank * DamageTakenPerRank * 100.f));
	case ESelvaSkill::Strength: return FString::Printf(TEXT("+%d %% en mêlée et à la coupe"), FMath::RoundToInt(Rank * MeleePerRank * 100.f));
	case ESelvaSkill::Physique: return FString::Printf(TEXT("+%d %% d'endurance, +%d kg"), FMath::RoundToInt(Rank * StaminaPerRank * 100.f), FMath::RoundToInt(Rank * CarryPerRank));
	case ESelvaSkill::Health: return FString::Printf(TEXT("+%d PV, régénération +%d %%"), FMath::RoundToInt(Rank * HealthPerRank), FMath::RoundToInt(Rank * RegenPerRank * 100.f));
	case ESelvaSkill::Luck: return FString::Printf(TEXT("%d %% de chance"), FMath::RoundToInt(Rank * LuckPerRank * 100.f));
	default: return FString();
	}
}

// ---------------------------------------------------------------------------------------
// Effets
// ---------------------------------------------------------------------------------------

float USelvaSkillsComponent::GetSpeedFactor() const { return 1.f + GetRank(ESelvaSkill::Speed) * SelvaSkillsTuning::SpeedPerRank; }
float USelvaSkillsComponent::GetDamageTakenFactor() const { return FMath::Max(0.f, 1.f - GetRank(ESelvaSkill::Robustness) * SelvaSkillsTuning::DamageTakenPerRank); }
float USelvaSkillsComponent::GetMeleeFactor() const { return 1.f + GetRank(ESelvaSkill::Strength) * SelvaSkillsTuning::MeleePerRank; }
float USelvaSkillsComponent::GetStaminaFactor() const { return 1.f + GetRank(ESelvaSkill::Physique) * SelvaSkillsTuning::StaminaPerRank; }
float USelvaSkillsComponent::GetCarryBonus() const { return GetRank(ESelvaSkill::Physique) * SelvaSkillsTuning::CarryPerRank; }
float USelvaSkillsComponent::GetHealthBonus() const { return GetRank(ESelvaSkill::Health) * SelvaSkillsTuning::HealthPerRank; }
float USelvaSkillsComponent::GetRegenFactor() const { return 1.f + GetRank(ESelvaSkill::Health) * SelvaSkillsTuning::RegenPerRank; }

float USelvaSkillsComponent::GetLuckChance() const
{
	return SelvaSkillsTuning::ForcedLuck >= 0.f ? SelvaSkillsTuning::ForcedLuck : GetRank(ESelvaSkill::Luck) * SelvaSkillsTuning::LuckPerRank;
}

bool USelvaSkillsComponent::RollLuck() const
{
	const float Chance = GetLuckChance();
	return Chance > 0.f && FMath::FRand() < Chance;
}

bool USelvaSkillsComponent::RollLuckFor(const AActor* Who)
{
	const USelvaSkillsComponent* Skills = Get(Who);
	return Skills && Skills->RollLuck();
}

// ---------------------------------------------------------------------------------------
// Serveur
// ---------------------------------------------------------------------------------------

void USelvaSkillsComponent::Changed()
{
	if (Ranks.Num() != NumSkills)
	{
		Ranks.SetNumZeroed(NumSkills);
	}
	GetOwner()->ForceNetUpdate();
	OnSkillsChanged.Broadcast();
}

void USelvaSkillsComponent::AddXp(int32 Amount, const FString& Reason)
{
	if (!HasAuth() || Amount <= 0)
	{
		return;
	}
	const int32 Before = GetLevel();
	Xp = static_cast<int32>(FMath::Min<int64>(static_cast<int64>(Xp) + Amount, MAX_int32));
	const int32 After = GetLevel();
	UE_LOG(LogSelva, Log, TEXT("[Compétences] %s : +%d XP (%s), total %d, niveau %d"), *GetNameSafe(GetOwner()), Amount, *Reason, Xp, After);
	const ASelvaPlayerState* PS = Cast<ASelvaPlayerState>(GetOwner());
	if (PS && PS->IsABot())
	{
		AutoSpend();
	}
	else if (After > Before)
	{
		Client_Notice(FString::Printf(TEXT("Niveau %d : %d point%s de compétence (K)"), After, GetUnspentPoints(), GetUnspentPoints() > 1 ? TEXT("s") : TEXT("")), true);
	}
	Changed();
}

void USelvaSkillsComponent::GrantXp(const AActor* Credit, int32 Amount, const FString& Reason)
{
	if (!Credit || !Credit->HasAuthority())
	{
		return;
	}
	if (USelvaSkillsComponent* Skills = Get(Credit))
	{
		Skills->AddXp(Amount, Reason);
	}
}

FString USelvaSkillsComponent::SpendPoint(ESelvaSkill Skill)
{
	const int32 Index = static_cast<int32>(Skill);
	if (!HasAuth() || !Ranks.IsValidIndex(Index))
	{
		return TEXT("Compétence inconnue");
	}
	if (Ranks[Index] >= MaxRank)
	{
		return FString::Printf(TEXT("%s est déjà au maximum"), *GetSkillName(Skill));
	}
	if (GetUnspentPoints() <= 0)
	{
		return TEXT("Aucun point à dépenser");
	}
	++Ranks[Index];
	UE_LOG(LogSelva, Log, TEXT("[Compétences] %s : %s rang %d"), *GetNameSafe(GetOwner()), *GetSkillName(Skill), Ranks[Index]);
	Changed();
	return FString();
}

void USelvaSkillsComponent::Server_SpendPoint_Implementation(ESelvaSkill Skill)
{
	const FString Error = SpendPoint(Skill);
	if (!Error.IsEmpty())
	{
		Client_Notice(Error, false);
	}
}

void USelvaSkillsComponent::AutoSpend()
{
	// Compagnon IA : un point à la fois, dans l'ordre Santé, Force, Robustesse, Physique, Vitesse, Chance.
	while (GetUnspentPoints() > 0)
	{
		bool bSpent = false;
		for (int32 Pass = 0; Pass < MaxRank && !bSpent; ++Pass)
		{
			for (const ESelvaSkill Skill : SelvaSkillsTuning::BotOrder)
			{
				if (GetRank(Skill) <= Pass)
				{
					bSpent = SpendPoint(Skill).IsEmpty();
					break;
				}
			}
		}
		if (!bSpent)
		{
			break;
		}
	}
}

void USelvaSkillsComponent::RestoreFromSave(int32 InXp, const TArray<int32>& InRanks)
{
	if (!HasAuth())
	{
		return;
	}
	Xp = FMath::Max(0, InXp);
	Ranks.Init(0, NumSkills);
	for (int32 i = 0; i < NumSkills && i < InRanks.Num(); ++i)
	{
		Ranks[i] = static_cast<uint8>(FMath::Clamp(InRanks[i], 0, MaxRank));
	}
	// Fiche abîmée : pas plus de rangs que de points gagnés.
	while (GetSpentPoints() > GetLevel() - 1)
	{
		for (int32 i = NumSkills - 1; i >= 0; --i)
		{
			if (Ranks[i] > 0)
			{
				--Ranks[i];
				break;
			}
		}
	}
	Changed();
}

void USelvaSkillsComponent::ResetAll()
{
	if (!HasAuth())
	{
		return;
	}
	Xp = 0;
	Ranks.Init(0, NumSkills);
	Changed();
}

void USelvaSkillsComponent::OnRep_Skills()
{
	OnSkillsChanged.Broadcast();
}

void USelvaSkillsComponent::Client_Notice_Implementation(const FString& Text, bool bLevelUp)
{
	const APlayerController* PC = Cast<APlayerController>(GetOwner() ? GetOwner()->GetOwner() : nullptr);
	if (ASelvaHUD* HUD = PC ? Cast<ASelvaHUD>(PC->GetHUD()) : nullptr)
	{
		HUD->PushNotice(Text, bLevelUp ? FLinearColor(0.75f, 0.55f, 0.12f) : FLinearColor(0.75f, 0.2f, 0.15f), bLevelUp ? 6.f : 3.f);
	}
}

// ---------------------------------------------------------------------------------------
// Commandes de test : Selva skills | xp N | skill nom | skillreset | skilltest
// ---------------------------------------------------------------------------------------

namespace
{
	bool ParseSkillName(const FString& In, ESelvaSkill& Out)
	{
		const FString Name = In.ToLower();
		static const TCHAR* Names[][2] = {
			{ TEXT("vitesse"), TEXT("speed") }, { TEXT("robustesse"), TEXT("robustness") }, { TEXT("force"), TEXT("strength") },
			{ TEXT("physique"), TEXT("physique") }, { TEXT("sante"), TEXT("health") }, { TEXT("chance"), TEXT("luck") },
		};
		for (int32 i = 0; i < USelvaSkillsComponent::NumSkills; ++i)
		{
			if (Name == Names[i][0] || Name == Names[i][1] || Name == FString::FromInt(i + 1) || (Name == TEXT("santé") && i == 4))
			{
				Out = static_cast<ESelvaSkill>(i);
				return true;
			}
		}
		return false;
	}

	struct FSkillTest
	{
		int32 Passed = 0;
		int32 Failed = 0;
		TWeakObjectPtr<APawn> Pawn;
		float H0 = 0.f;
		float SpeedBefore = 0.f;
		float WeightBefore = 0.f;
		int32 XpBefore = 0;
		bool bPlaceXp = false;
		void Check(bool bOk, const FString& What)
		{
			(bOk ? Passed : Failed)++;
			UE_LOG(LogSelva, Log, TEXT("[Test] skilltest %s : %s"), bOk ? TEXT("OK") : TEXT("ECHEC"), *What);
		}
	};
	FSkillTest GSkillTest;

	void RunSkillTestStep(int32 Step);

	void ScheduleSkillStep(UWorld* World, int32 Step, float Delay)
	{
		FTimerHandle Handle;
		World->GetTimerManager().SetTimer(Handle, FTimerDelegate::CreateLambda([Step]() { RunSkillTestStep(Step); }), Delay, false);
	}

	void RunSkillTestStep(int32 Step)
	{
		FSkillTest& T = GSkillTest;
		ASelvaCharacter* Pawn = Cast<ASelvaCharacter>(T.Pawn.Get());
		ASelvaPlayerState* PS = Pawn ? Pawn->GetPlayerState<ASelvaPlayerState>() : nullptr;
		USelvaSkillsComponent* Skills = PS ? PS->GetSkills() : nullptr;
		USelvaSurvivalComponent* Survival = Pawn ? Pawn->GetSurvival() : nullptr;
		USelvaInventoryComponent* Inventory = Pawn ? Pawn->GetInventory() : nullptr;
		UWorld* World = Pawn ? Pawn->GetWorld() : nullptr;
		if (!Skills || !Survival || !Inventory || !World)
		{
			UE_LOG(LogSelva, Warning, TEXT("[Test] skilltest : joueur perdu"));
			return;
		}
		using S = ESelvaSkill;
		switch (Step)
		{
		case 0:
		{
			Skills->ResetAll();
			Survival->ResetStats();
			T.Check(Skills->GetLevel() == 1 && Skills->GetUnspentPoints() == 0, TEXT("départ : niveau 1, 0 point"));
			T.Check(USelvaSkillsComponent::XpForLevel(2) == 100 && USelvaSkillsComponent::XpForLevel(3) == 250 && USelvaSkillsComponent::XpForLevel(4) == 450,
				FString::Printf(TEXT("paliers 100 / 250 / 450 (niveau 31 : %d XP)"), USelvaSkillsComponent::XpForLevel(USelvaSkillsComponent::MaxLevel)));
			Skills->AddXp(99, TEXT("test"));
			T.Check(Skills->GetLevel() == 1, TEXT("99 XP : toujours niveau 1"));
			Skills->AddXp(1, TEXT("test"));
			T.Check(Skills->GetLevel() == 2 && Skills->GetUnspentPoints() == 1, TEXT("100 XP : niveau 2, 1 point"));
			T.Check(Skills->SpendPoint(S::Luck).IsEmpty() && !Skills->SpendPoint(S::Luck).IsEmpty(), TEXT("1 point dépensé, le 2e refusé"));
			Skills->AddXp(1000000, TEXT("test"));
			T.Check(Skills->GetLevel() == USelvaSkillsComponent::MaxLevel && Skills->GetUnspentPoints() == USelvaSkillsComponent::MaxLevel - 2,
				FString::Printf(TEXT("niveau max %d, %d points"), Skills->GetLevel(), Skills->GetUnspentPoints()));
			Skills->ResetAll();
			Skills->AddXp(USelvaSkillsComponent::XpForLevel(12), TEXT("test")); // 11 points

			T.SpeedBefore = Pawn->GetCharacterMovement()->MaxWalkSpeed;
			T.WeightBefore = Inventory->GetMaxWeight();
			Skills->SpendPoint(S::Speed);
			Skills->SpendPoint(S::Health);
			Skills->SpendPoint(S::Health);
			Skills->SpendPoint(S::Physique);
			Skills->SpendPoint(S::Strength);
			Skills->SpendPoint(S::Robustness);
			Skills->SpendPoint(S::Robustness);
			for (int32 i = 0; i < 4; ++i)
			{
				Skills->SpendPoint(S::Luck);
			}
			T.Check(Skills->GetUnspentPoints() == 0 && Skills->GetSpentPoints() == 11, TEXT("11 points répartis"));
			T.Check(FMath::IsNearlyEqual(Skills->GetMeleeFactor(), 1.08f), TEXT("Force 1 : mêlée x1,08"));
			T.Check(FMath::IsNearlyEqual(Skills->GetLuckChance(), 0.24f), TEXT("Chance 4 : 24 %"));
			int32 Lucky = 0;
			for (int32 i = 0; i < 4000; ++i)
			{
				Lucky += Skills->RollLuck() ? 1 : 0;
			}
			T.Check(FMath::Abs(Lucky / 4000.f - 0.24f) < 0.03f, FString::Printf(TEXT("tirages de chance : %.1f %%"), Lucky / 40.f));
			T.Check(FMath::IsNearlyEqual(Inventory->GetMaxWeight(), T.WeightBefore + 3.f), FString::Printf(TEXT("Physique 1 : %.0f -> %.0f kg"), T.WeightBefore, Inventory->GetMaxWeight()));
			ScheduleSkillStep(World, 1, 0.6f);
			break;
		}
		case 1:
		{
			const float Ratio = T.SpeedBefore > 0.f ? Pawn->GetCharacterMovement()->MaxWalkSpeed / T.SpeedBefore : 0.f;
			T.Check(FMath::IsNearlyEqual(Ratio, 1.03f, 0.005f), FString::Printf(TEXT("Vitesse 1 : marche x%.3f"), Ratio));
			T.Check(FMath::IsNearlyEqual(Survival->GetMaxHealth(), 120.f) && FMath::IsNearlyEqual(Survival->GetHealth(), 120.f, 0.5f),
				FString::Printf(TEXT("Santé 2 : vie %.0f / %.0f"), Survival->GetHealth(), Survival->GetMaxHealth()));
			T.Check(FMath::IsNearlyEqual(Survival->GetMaxStamina(), 110.f), FString::Printf(TEXT("Physique 1 : endurance max %.0f"), Survival->GetMaxStamina()));
			// Robustesse 2 : -10 %.
			const float Before = Survival->GetHealth();
			UGameplayStatics::ApplyDamage(Pawn, 20.f, nullptr, nullptr, UDamageType::StaticClass());
			T.Check(FMath::IsNearlyEqual(Before - Survival->GetHealth(), 18.f, 0.2f), FString::Printf(TEXT("Robustesse 2 : 20 dégâts -> %.1f"), Before - Survival->GetHealth()));
			T.Check(Survival->IsRegenDelayed() && Survival->GetCurrentRegenRate() == 0.f, TEXT("juste après un coup : pas de régénération"));
			// Régénération, besoins pleins : 120 PV / 60 s x 1,2 (Santé 2) = 2,4 PV/s.
			Survival->RestoreFromSave(50.f, 100.f, 100.f, 100.f, 100.f);
			Survival->ClearDamageDelay();
			T.H0 = Survival->GetHealth();
			ScheduleSkillStep(World, 2, 3.f);
			break;
		}
		case 2:
		{
			const float Rate = (Survival->GetHealth() - T.H0) / 3.f;
			T.Check(FMath::IsNearlyEqual(Rate, 2.4f, 0.35f), FString::Printf(TEXT("besoins pleins : %.2f PV/s (attendu 2,4, barre pleine en ~%.0f s)"), Rate, Rate > 0.f ? Survival->GetMaxHealth() / Rate : 0.f));
			// Faim 30 % (part 0,43), soif pleine, sommeil 10 % (0) : x0,476.
			Survival->RestoreFromSave(50.f, 30.f, 100.f, 100.f, 10.f);
			Survival->ClearDamageDelay();
			T.Check(FMath::IsNearlyEqual(Survival->GetNeedsRegenFactor(), (0.15f / 0.35f + 1.f) / 3.f, 0.01f), FString::Printf(TEXT("faim 30, sommeil 10 : part %.2f"), Survival->GetNeedsRegenFactor()));
			T.H0 = Survival->GetHealth();
			ScheduleSkillStep(World, 3, 3.f);
			break;
		}
		case 3:
		{
			const float Rate = (Survival->GetHealth() - T.H0) / 3.f;
			const float Expected = 2.4f * (0.15f / 0.35f + 1.f) / 3.f;
			T.Check(FMath::IsNearlyEqual(Rate, Expected, 0.2f), FString::Printf(TEXT("besoins en partie : %.2f PV/s (attendu %.2f)"), Rate, Expected));
			// Les trois besoins bas (sans être à 0) : plus de régénération.
			Survival->RestoreFromSave(50.f, 10.f, 10.f, 100.f, 5.f);
			Survival->ClearDamageDelay();
			T.H0 = Survival->GetHealth();
			ScheduleSkillStep(World, 4, 2.f);
			break;
		}
		case 4:
		{
			T.Check(FMath::IsNearlyEqual(Survival->GetHealth(), T.H0, 0.05f), FString::Printf(TEXT("trois besoins bas : vie figée (%.2f -> %.2f)"), T.H0, Survival->GetHealth()));
			// Délai après un coup (vérifié à l'étape suivante), puis dormir.
			Survival->RestoreFromSave(50.f, 100.f, 100.f, 100.f, 20.f);
			UGameplayStatics::ApplyDamage(Pawn, 1.f, nullptr, nullptr, UDamageType::StaticClass());
			T.H0 = Survival->GetHealth();
			Survival->Sleep();
			T.Check(FMath::IsNearlyEqual(Survival->GetRest(), Survival->MaxRest), TEXT("dormir : sommeil plein"));
			// Expérience gagnée en tuant un ennemi.
			T.XpBefore = Skills->GetXp();
			TArray<ASelvaEnemyCharacter*> Spawned;
			ASelvaEnemyCharacter::SpawnGroup(World, Pawn->GetActorLocation(), 1, nullptr, 400.f, 600.f, &Spawned);
			if (Spawned.Num() > 0 && Spawned[0])
			{
				UGameplayStatics::ApplyDamage(Spawned[0], 100000.f, Pawn->GetController(), Pawn, UDamageType::StaticClass());
			}
			else
			{
				T.Check(false, TEXT("ennemi de test non apparu"));
			}
			ScheduleSkillStep(World, 5, 2.f);
			break;
		}
		case 5:
		{
			T.Check(FMath::IsNearlyEqual(Survival->GetHealth(), T.H0, 0.05f), FString::Printf(TEXT("2 s après un coup : vie figée (%.2f)"), Survival->GetHealth()));
			T.Check(Skills->GetXp() > T.XpBefore, FString::Printf(TEXT("ennemi tué : +%d XP"), Skills->GetXp() - T.XpBefore));
			// Chance forcée : munition gardée.
			SelvaSkillsTuning::ForcedLuck = 1.f;
			T.Check(USelvaSkillsComponent::RollLuckFor(Pawn), TEXT("chance forcée : tirage gagné depuis le pion"));
			SelvaSkillsTuning::ForcedLuck = -1.f;
			// Sauvegarde : capture, remise à zéro, restauration.
			if (USelvaSaveSubsystem* SaveSystem = USelvaSaveSubsystem::Get(Pawn))
			{
				Survival->RestoreFromSave(Survival->GetHealth(), 80.f, 70.f, 60.f, 42.f);
				const FSelvaSavedPlayer Record = SaveSystem->CapturePlayer(Pawn->GetController());
				const int32 SavedXp = Skills->GetXp();
				const int32 SavedHealthRank = Skills->GetRank(S::Health);
				T.Check(Record.Xp == SavedXp && Record.SkillRanks.Num() == USelvaSkillsComponent::NumSkills && FMath::IsNearlyEqual(Record.Rest, 42.f, 0.5f),
					FString::Printf(TEXT("fiche : %d XP, %d rangs, sommeil %.0f"), Record.Xp, Record.SkillRanks.Num(), Record.Rest));
				Skills->ResetAll();
				Survival->ResetStats();
				SaveSystem->ApplyPlayer(Pawn->GetController(), Record);
				T.Check(Skills->GetXp() == SavedXp && Skills->GetRank(S::Health) == SavedHealthRank && Skills->GetRank(S::Luck) == 4,
					FString::Printf(TEXT("rechargé : %d XP, Santé %d, Chance %d"), Skills->GetXp(), Skills->GetRank(S::Health), Skills->GetRank(S::Luck)));
				T.Check(FMath::IsNearlyEqual(Survival->GetRest(), 42.f, 0.5f) && FMath::IsNearlyEqual(Survival->GetMaxHealth(), 120.f),
					FString::Printf(TEXT("rechargé : sommeil %.0f, vie max %.0f"), Survival->GetRest(), Survival->GetMaxHealth()));
			}
			else
			{
				T.Check(false, TEXT("pas de système de sauvegarde"));
			}
			UE_LOG(LogSelva, Log, TEXT("[Test] skilltest terminé : %d OK, %d ECHEC"), T.Passed, T.Failed);
			break;
		}
		default:
			break;
		}
	}
}

bool USelvaSkillsComponent::HandleDebugCommand(APawn* Caller, const TArray<FString>& Parts)
{
	if (Parts.IsEmpty() || !Caller || !Caller->HasAuthority())
	{
		return false;
	}
	const FString& Verb = Parts[0];
	// « needs vie faim soif sommeil » : règle la survie (captures, essais de la régénération).
	if (Verb == TEXT("needs") && Parts.Num() >= 5)
	{
		if (USelvaSurvivalComponent* Survival = Caller->FindComponentByClass<USelvaSurvivalComponent>())
		{
			Survival->RestoreFromSave(FCString::Atof(*Parts[1]), FCString::Atof(*Parts[2]), FCString::Atof(*Parts[3]), Survival->GetStamina(), FCString::Atof(*Parts[4]));
			Survival->ClearDamageDelay();
			UE_LOG(LogSelva, Log, TEXT("[Survie] vie %.0f / %.0f, faim %.0f, soif %.0f, sommeil %.0f, régénération %.2f PV/s"), Survival->GetHealth(), Survival->GetMaxHealth(),
				Survival->GetHunger(), Survival->GetThirst(), Survival->GetRest(), Survival->GetCurrentRegenRate());
		}
		return true;
	}
	if (Verb != TEXT("skills") && Verb != TEXT("xp") && Verb != TEXT("skill") && Verb != TEXT("skillreset") && Verb != TEXT("skilltest"))
	{
		return false;
	}
	USelvaSkillsComponent* Skills = Get(Caller);
	if (!Skills)
	{
		UE_LOG(LogSelva, Warning, TEXT("[Compétences] pas de compétences pour %s"), *GetNameSafe(Caller));
		return true;
	}
	if (Verb == TEXT("skilltest"))
	{
#if !UE_BUILD_SHIPPING
		GSkillTest = FSkillTest();
		GSkillTest.Pawn = Caller;
		RunSkillTestStep(0);
#endif
		return true;
	}
	if (Verb == TEXT("xp"))
	{
		Skills->AddXp(Parts.Num() > 1 ? FCString::Atoi(*Parts[1]) : 100, TEXT("commande"));
	}
	else if (Verb == TEXT("skill") && Parts.Num() > 1)
	{
		ESelvaSkill Skill;
		const FString Error = ParseSkillName(Parts[1], Skill) ? Skills->SpendPoint(Skill) : TEXT("compétence inconnue");
		if (!Error.IsEmpty())
		{
			UE_LOG(LogSelva, Log, TEXT("[Compétences] refusé : %s"), *Error);
		}
	}
	else if (Verb == TEXT("skillreset"))
	{
		Skills->ResetAll();
	}
	FString Line;
	for (int32 i = 0; i < NumSkills; ++i)
	{
		Line += FString::Printf(TEXT(" %s %d"), *GetSkillName(static_cast<ESelvaSkill>(i)), Skills->GetRank(static_cast<ESelvaSkill>(i)));
	}
	UE_LOG(LogSelva, Log, TEXT("[Compétences] niveau %d, %d XP, %d point(s) libre(s) :%s"), Skills->GetLevel(), Skills->GetXp(), Skills->GetUnspentPoints(), *Line);
	return true;
}
