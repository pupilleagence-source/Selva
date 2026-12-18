// Selva - grottes : eau à traverser en apnée et embuscades (grotte G1).

#include "SelvaCaveExtras.h"

#include "Selva.h"
#include "SelvaCharacter.h"
#include "SelvaEnemyAIController.h"
#include "SelvaEnemyCharacter.h"
#include "SelvaSurvivalComponent.h"
#include "Components/BoxComponent.h"
#include "EngineUtils.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerState.h"

// ---------------------------------------------------------------------------------------------
// Eau de grotte
// ---------------------------------------------------------------------------------------------

ASelvaCaveWater::ASelvaCaveWater()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickInterval = 0.1f;

	Zone = CreateDefaultSubobject<UBoxComponent>(TEXT("Zone"));
	Zone->SetBoxExtent(HalfSize);
	Zone->SetCollisionProfileName(TEXT("Trigger"));
	Zone->SetCanEverAffectNavigation(false);
	Zone->ShapeColor = FColor(60, 120, 220);
	USceneComponent* OldRoot = RootComponent;
	RootComponent = Zone;
	if (OldRoot)
	{
		OldRoot->SetupAttachment(Zone);
	}

	bWaterVolume = true;
	FluidFriction = 0.4f;
	Priority = 5;
	bPhysicsOnContact = false;
}

void ASelvaCaveWater::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	Zone->SetBoxExtent(HalfSize);
}

float ASelvaCaveWater::GetSurfaceZ() const
{
	return Zone->GetComponentLocation().Z + Zone->GetScaledBoxExtent().Z;
}

float ASelvaCaveWater::GetBreathLeft(const APawn* Pawn) const
{
	const FDiver* D = Divers.Find(Pawn);
	return D ? FMath::Max(0.f, BreathSeconds - D->Underwater) : BreathSeconds;
}

float ASelvaCaveWater::FindBreathLeft(const APawn* Pawn, float* OutBreathMax)
{
	if (!Pawn || !Pawn->GetWorld())
	{
		return -1.f;
	}
	for (TActorIterator<ASelvaCaveWater> It(Pawn->GetWorld()); It; ++It)
	{
		if (It->Divers.Contains(Pawn))
		{
			if (OutBreathMax)
			{
				*OutBreathMax = It->BreathSeconds;
			}
			return It->GetBreathLeft(Pawn);
		}
	}
	return -1.f;
}

void ASelvaCaveWater::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const float SurfaceZ = GetSurfaceZ();
	const bool bServer = HasAuthority();

	TArray<AActor*> Inside;
	GetOverlappingActors(Inside, ASelvaCharacter::StaticClass());
	TSet<TWeakObjectPtr<APawn>> Seen;
	for (AActor* Actor : Inside)
	{
		ASelvaCharacter* Character = Cast<ASelvaCharacter>(Actor);
		// Serveur : tous les joueurs ; client : son propre pion seulement (affichage).
		if (!Character || (!bServer && !Character->IsLocallyControlled()))
		{
			continue;
		}
		Seen.Add(Character);
		FDiver& D = Divers.FindOrAdd(Character);
		const bool bHeadUnder = Character->GetPawnViewLocation().Z < SurfaceZ - 5.f;
		if (!bHeadUnder)
		{
			if (bServer && D.Underwater > 1.f)
			{
				UE_LOG(LogSelva, Log, TEXT("[Eau] %s reprend son souffle après %.1f s sous l'eau"), *Character->GetName(), D.Underwater);
			}
			D = FDiver();
			continue;
		}
		if (D.Underwater == 0.f && bServer)
		{
			UE_LOG(LogSelva, Log, TEXT("[Eau] %s plonge : %.0f s d'apnée"), *Character->GetName(), BreathSeconds);
		}
		D.Underwater += DeltaSeconds;
		if (!bServer)
		{
			continue;
		}
		if (!D.bWarned && D.Underwater > BreathSeconds - 3.f)
		{
			D.bWarned = true;
			Character->Client_ShowNotice(TEXT("Plus beaucoup d'air !"));
		}
		if (D.Underwater > BreathSeconds)
		{
			if (!D.bOutOfAir)
			{
				D.bOutOfAir = true;
				UE_LOG(LogSelva, Log, TEXT("[Eau] %s n'a plus d'air : il se noie"), *Character->GetName());
				Character->Client_ShowNotice(TEXT("Tu te noies !"));
			}
			// La vie part par paquets d'un point (pas de micro-dégâts à chaque image).
			D.DamageCarry += DrownDamagePerSecond * DeltaSeconds;
			if (D.DamageCarry >= 1.f)
			{
				if (USelvaSurvivalComponent* Survival = Character->GetSurvival())
				{
					Survival->ApplyDamage(FMath::FloorToFloat(D.DamageCarry));
				}
				D.DamageCarry -= FMath::FloorToFloat(D.DamageCarry);
			}
		}
	}
	for (auto It = Divers.CreateIterator(); It; ++It)
	{
		if (!It->Key.IsValid() || !Seen.Contains(It->Key))
		{
			It.RemoveCurrent();
		}
	}
}

// ---------------------------------------------------------------------------------------------
// Embuscade
// ---------------------------------------------------------------------------------------------

ASelvaCaveAmbush::ASelvaCaveAmbush()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = false; // tout se décide chez le serveur ; les mutants sont répliqués seuls

	Zone = CreateDefaultSubobject<UBoxComponent>(TEXT("Zone"));
	SetRootComponent(Zone);
	Zone->SetBoxExtent(HalfSize);
	Zone->SetCollisionProfileName(TEXT("Trigger"));
	Zone->SetCanEverAffectNavigation(false);
	Zone->ShapeColor = FColor(220, 40, 40);
}

void ASelvaCaveAmbush::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	Zone->SetBoxExtent(HalfSize);
}

void ASelvaCaveAmbush::NotifyActorBeginOverlap(AActor* OtherActor)
{
	Super::NotifyActorBeginOverlap(OtherActor);
	APawn* Pawn = Cast<APawn>(OtherActor);
	if (!bTriggered && HasAuthority() && Cast<ASelvaCharacter>(Pawn) && Pawn->IsPlayerControlled())
	{
		Trigger(Pawn);
	}
}

void ASelvaCaveAmbush::Trigger(APawn* By)
{
	if (bTriggered || !HasAuthority())
	{
		return;
	}
	bTriggered = true;
	int32 Players = 1;
	if (const AGameStateBase* GS = GetWorld()->GetGameState())
	{
		Players = FMath::Max(1, GS->PlayerArray.Num());
	}
	const int32 PerPoint = (bDoubleForGroup && Players >= 3) ? 2 : 1;
	int32 Count = 0;
	for (const FVector& Local : SpawnPoints)
	{
		TArray<ASelvaEnemyCharacter*> Spawned;
		Count += ASelvaEnemyCharacter::SpawnGroup(GetWorld(), GetActorTransform().TransformPosition(Local), PerPoint, Archetype, 0.f, 80.f, &Spawned);
		if (bAlertOnSpawn && By)
		{
			for (ASelvaEnemyCharacter* Enemy : Spawned)
			{
				if (ASelvaEnemyAIController* AI = Cast<ASelvaEnemyAIController>(Enemy ? Enemy->GetController() : nullptr))
				{
					AI->ShareSighting(By, By->GetActorLocation());
				}
			}
		}
	}
	UE_LOG(LogSelva, Log, TEXT("[Grotte] %s déclenchée par %s : %d mutants (%d joueurs)"), *Title, *GetNameSafe(By), Count, Players);
}
