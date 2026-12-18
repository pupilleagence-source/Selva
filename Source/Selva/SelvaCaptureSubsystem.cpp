// Selva - capture après la mort. Voir SelvaCaptureSubsystem.h.

#include "SelvaCaptureSubsystem.h"

#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Controller.h"
#include "NavigationSystem.h"
#include "Selva.h"
#include "SelvaCaptureCamp.h"
#include "SelvaCharacter.h"
#include "SelvaDownedComponent.h"
#include "SelvaSurvivalComponent.h"

// Règle du 4 décembre : à la mort en surface, réapparition au dernier abri (ou au départ), sac sur le
// lieu de la mort. Le camp de capture ne sert plus qu'aux séquences scénarisées : désactivé par défaut.
bool USelvaCaptureSubsystem::bEnabled = false;

USelvaCaptureSubsystem* USelvaCaptureSubsystem::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	return World ? World->GetSubsystem<USelvaCaptureSubsystem>() : nullptr;
}

bool USelvaCaptureSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	const UWorld* World = Cast<UWorld>(Outer);
	return World && (World->WorldType == EWorldType::Game || World->WorldType == EWorldType::PIE);
}

TStatId USelvaCaptureSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(USelvaCaptureSubsystem, STATGROUP_Tickables);
}

bool USelvaCaptureSubsystem::IsTickable() const
{
	return !IsTemplate() && GetWorld() && GetWorld()->GetNetMode() != NM_Client && Captives.Num() > 0;
}

bool USelvaCaptureSubsystem::FindCampSpot(const FVector& Near, FVector& OutLocation) const
{
	UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld());
	const float Yaw0 = FMath::FRandRange(0.f, 360.f);
	for (const float Dist : { 6000.f, 5000.f, 3500.f, 2000.f })
	{
		for (int32 Try = 0; Try < 8; ++Try)
		{
			const float Yaw = FMath::DegreesToRadians(Yaw0 + Try * 45.f);
			const FVector Guess = Near + FVector(FMath::Cos(Yaw), FMath::Sin(Yaw), 0.f) * Dist;
			FNavLocation OnNav;
			if (Nav && Nav->ProjectPointToNavigation(Guess, OnNav, FVector(600.f, 600.f, 3000.f)))
			{
				OutLocation = OnNav.Location;
				return true;
			}
			// Pas de navigation : le sol sous le point.
			FHitResult Hit;
			if (!Nav && GetWorld()->LineTraceSingleByChannel(Hit, Guess + FVector(0.f, 0.f, 3000.f), Guess - FVector(0.f, 0.f, 6000.f), ECC_Visibility))
			{
				OutLocation = Hit.ImpactPoint;
				return true;
			}
		}
	}
	return false;
}

ASelvaCaptureCamp* USelvaCaptureSubsystem::FindOrCreateCamp(const FVector& Near)
{
	ASelvaCaptureCamp* Best = nullptr;
	float BestDist = 40000.f; // un camp à moins de 400 m sert
	for (TActorIterator<ASelvaCaptureCamp> It(GetWorld()); It; ++It)
	{
		const float Dist = FVector::Dist2D(It->GetActorLocation(), Near);
		if (Dist < BestDist)
		{
			BestDist = Dist;
			Best = *It;
		}
	}
	if (Best)
	{
		return Best;
	}
	FVector Spot = Near;
	if (!FindCampSpot(Near, Spot))
	{
		UE_LOG(LogSelva, Warning, TEXT("[Capture] Pas de place pour un camp près de %s : camp posé sur place"), *Near.ToCompactString());
	}
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ASelvaCaptureCamp* Camp = GetWorld()->SpawnActor<ASelvaCaptureCamp>(Spot, FRotator(0.f, FMath::FRandRange(0.f, 360.f), 0.f), Params);
	UE_LOG(LogSelva, Log, TEXT("[Capture] Camp des Brûlés provisoire posé à %s (%.0f m du lieu de la mort)"),
		*Spot.ToCompactString(), FVector::Dist2D(Spot, Near) / 100.f);
	return Camp;
}

ESelvaWakeKind USelvaCaptureSubsystem::PrepareDeath(ASelvaCharacter* Dead, AController* Controller, bool bCave, FVector& OutBagSpot)
{
	OutBagSpot = Dead ? Dead->GetActorLocation() : FVector::ZeroVector;
	if (!Dead || !Controller)
	{
		return ESelvaWakeKind::Normal;
	}
	FPending& P = Pending.FindOrAdd(Controller);
	P = FPending();
	if (bCave)
	{
		P.Kind = ESelvaWakeKind::Vine;
		return P.Kind;
	}
	if (!bEnabled)
	{
		return P.Kind;
	}
	ASelvaCaptureCamp* Camp = FindOrCreateCamp(Dead->GetActorLocation());
	if (!Camp)
	{
		return P.Kind;
	}
	P.Kind = ESelvaWakeKind::Camp;
	P.Camp = Camp;
	// Une place par prisonnier : ceux déjà dans la cage, plus ceux qui y vont.
	int32 Used = 0;
	for (const FCaptive& C : Captives)
	{
		Used += C.Camp.Get() == Camp ? 1 : 0;
	}
	for (const TPair<TWeakObjectPtr<AController>, FPending>& Other : Pending)
	{
		Used += (Other.Key != Controller && Other.Value.Camp.Get() == Camp) ? 1 : 0;
	}
	P.Slot = Used;
	OutBagSpot = Camp->GetStashLocation();
	UE_LOG(LogSelva, Log, TEXT("[Capture] %s emmené au camp %s ; son sac y sera caché"), *Dead->GetName(), *Camp->GetName());
	return P.Kind;
}

bool USelvaCaptureSubsystem::GetWakeTransform(AController* Controller, FTransform& OutTransform) const
{
	const FPending* P = Pending.Find(Controller);
	if (!P || P->Kind != ESelvaWakeKind::Camp || !P->Camp.IsValid())
	{
		return false;
	}
	OutTransform = P->Camp->GetCageSpot(P->Slot);
	return true;
}

void USelvaCaptureSubsystem::WakeUp(AController* Controller, APawn* NewPawn)
{
	FPending P;
	if (!Pending.RemoveAndCopyValue(Controller, P) || !NewPawn)
	{
		return;
	}
	USelvaDownedComponent* Downed = NewPawn->FindComponentByClass<USelvaDownedComponent>();
	if (P.Kind == ESelvaWakeKind::Vine && Downed)
	{
		Downed->SetHanging();
		return;
	}
	if (P.Kind != ESelvaWakeKind::Camp || !Downed || !P.Camp.IsValid())
	{
		return;
	}
	// Presque sans vie, ligoté, porte refermée.
	if (const ASelvaCharacter* Character = Cast<ASelvaCharacter>(NewPawn))
	{
		if (USelvaSurvivalComponent* Survival = Character->GetSurvival())
		{
			Survival->ApplyDamage(Survival->GetHealth() * 0.85f);
		}
	}
	P.Camp->SetDoorOpen(false);
	Downed->SetBound(P.Camp.Get());
	FCaptive& C = Captives.AddDefaulted_GetRef();
	C.Pawn = NewPawn;
	C.Camp = P.Camp;
	C.StartTime = GetWorld()->GetTimeSeconds();
}

void USelvaCaptureSubsystem::Tick(float DeltaTime)
{
	const double Now = GetWorld()->GetTimeSeconds();
	for (int32 i = Captives.Num() - 1; i >= 0; --i)
	{
		const FCaptive& C = Captives[i];
		APawn* Pawn = C.Pawn.Get();
		ASelvaCaptureCamp* Camp = C.Camp.Get();
		if (!Pawn || !Camp)
		{
			Captives.RemoveAt(i); // mort à nouveau, ou camp détruit
			continue;
		}
		const USelvaDownedComponent* Downed = Pawn->FindComponentByClass<USelvaDownedComponent>();
		if (Downed && Downed->GetPlight() == ESelvaPlayerPlight::Standing && !Camp->IsInsideCamp(Pawn->GetActorLocation()))
		{
			Camp->OnEscaped(Pawn, float(Now - C.StartTime));
			Captives.RemoveAt(i);
		}
	}
}
