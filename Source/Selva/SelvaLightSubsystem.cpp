// Selva - lumières et feux vus par l'IA (lot 2).

#include "SelvaLightSubsystem.h"

#include "Selva.h" // LogSelva (ne pas dépendre de l'ordre de la compilation unity)

#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "Net/UnrealNetwork.h"
#include "SelvaBuildSite.h"
#include "SelvaCampfireComponent.h"
#include "SelvaStructureRecipe.h"

// ---------------------------------------------------------------------------------------
// Source de lumière
// ---------------------------------------------------------------------------------------

USelvaLightSourceComponent::USelvaLightSourceComponent()
{
	SetIsReplicatedByDefault(true);
}

void USelvaLightSourceComponent::BeginPlay()
{
	Super::BeginPlay();
	if (USelvaLightSubsystem* Lights = USelvaLightSubsystem::Get(this))
	{
		Lights->Register(this);
	}
}

void USelvaLightSourceComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (USelvaLightSubsystem* Lights = USelvaLightSubsystem::Get(this))
	{
		Lights->Unregister(this);
	}
	Super::EndPlay(EndPlayReason);
}

void USelvaLightSourceComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(USelvaLightSourceComponent, bLit);
}

void USelvaLightSourceComponent::SetLit(bool bInLit)
{
	if (GetOwner() && (GetOwner()->HasAuthority() || GetNetMode() == NM_Standalone))
	{
		bLit = bInLit;
	}
}

void USelvaLightSourceComponent::GetBeam(FVector& OutOrigin, FVector& OutDirection) const
{
	const APawn* Holder = Cast<APawn>(GetOwner());
	if (bFollowOwnerView && Holder)
	{
		// La lampe suit le regard du joueur (rotation de contrôle, connue de l'hôte).
		FRotator ViewRotation;
		Holder->GetActorEyesViewPoint(OutOrigin, ViewRotation);
		OutDirection = ViewRotation.Vector();
		return;
	}
	OutOrigin = GetComponentLocation();
	OutDirection = GetForwardVector();
}

// ---------------------------------------------------------------------------------------
// Sous-système
// ---------------------------------------------------------------------------------------

USelvaLightSubsystem* USelvaLightSubsystem::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	return World ? World->GetSubsystem<USelvaLightSubsystem>() : nullptr;
}

void USelvaLightSubsystem::Register(USelvaLightSourceComponent* Source)
{
	Sources.AddUnique(Source);
}

void USelvaLightSubsystem::Unregister(USelvaLightSourceComponent* Source)
{
	Sources.Remove(Source);
}

void USelvaLightSubsystem::RefreshCampfires() const
{
	const UWorld* World = GetWorld();
	const double Now = World ? World->GetTimeSeconds() : 0.0;
	if (!World || (Now - LastCampfireRefresh < 1.0 && Now >= LastCampfireRefresh))
	{
		return;
	}
	LastCampfireRefresh = Now;
	CampfireLocations.Reset();
	for (TActorIterator<ASelvaBuildSite> It(World); It; ++It)
	{
		// Un feu de camp éteint (bois épuisé, étouffé) ne protège plus personne.
		const USelvaCampfireComponent* Campfire = It->FindComponentByClass<USelvaCampfireComponent>();
		if (It->GetActiveFunction() == ESelvaStructureFunction::Fire && (!Campfire || Campfire->IsLit()))
		{
			CampfireLocations.Add(It->GetActorLocation());
		}
	}
}

bool USelvaLightSubsystem::ExtinguishFire(const FVector& Near, float MaxDistance, const AActor* By)
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return false;
	}
	for (int32 I = 0; I < TestFires.Num(); ++I)
	{
		if (FVector::Dist2D(TestFires[I].Location, Near) <= MaxDistance)
		{
			UE_LOG(LogSelva, Log, TEXT("[Mémoire] %s étouffe un feu en %s"), *GetNameSafe(By), *TestFires[I].Location.ToCompactString());
			TestFires.RemoveAt(I);
			return true;
		}
	}
	for (TActorIterator<ASelvaBuildSite> It(World); It; ++It)
	{
		USelvaCampfireComponent* Campfire = It->FindComponentByClass<USelvaCampfireComponent>();
		if (Campfire && Campfire->IsLit() && FVector::Dist2D(It->GetActorLocation(), Near) <= MaxDistance)
		{
			Campfire->ServerSmother();
			LastCampfireRefresh = -1000.0;
			UE_LOG(LogSelva, Log, TEXT("[Mémoire] %s étouffe le feu de %s"), *GetNameSafe(By), *It->GetName());
			return true;
		}
	}
	return false;
}

void USelvaLightSubsystem::GetLights(TArray<FSelvaLightInfo>& Out) const
{
	Out.Reset();
	for (const TWeakObjectPtr<USelvaLightSourceComponent>& Weak : Sources)
	{
		const USelvaLightSourceComponent* Source = Weak.Get();
		if (!Source || !Source->IsLit())
		{
			continue;
		}
		FSelvaLightInfo& Info = Out.AddDefaulted_GetRef();
		Info.Kind = Source->Kind;
		Source->GetBeam(Info.Location, Info.BeamDirection);
		if (Source->Kind != ESelvaLightKind::Flashlight)
		{
			Info.Location = Source->GetComponentLocation();
		}
		Info.GlowRadius = Source->GlowRadius;
		Info.BeamRange = Source->BeamRange;
		Info.BeamHalfAngle = Source->BeamHalfAngle;
		Info.AttractRange = Source->AttractRange;
		Info.Owner = Source->GetOwner();
	}
	RefreshCampfires();
	for (const FVector& Fire : CampfireLocations)
	{
		FSelvaLightInfo& Info = Out.AddDefaulted_GetRef();
		Info.Kind = ESelvaLightKind::Campfire;
		Info.Location = Fire;
		Info.GlowRadius = CampfireRefugeRadius;
		Info.AttractRange = 0.f; // le feu repousse, il n'attire pas
	}
	const double Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	for (const FTestFire& Fire : TestFires)
	{
		if (Fire.ExpireTime > 0.0 && Now >= Fire.ExpireTime)
		{
			continue; // feu de test éteint
		}
		FSelvaLightInfo& Info = Out.AddDefaulted_GetRef();
		Info.Kind = ESelvaLightKind::Campfire;
		Info.Location = Fire.Location;
		Info.GlowRadius = Fire.Radius;
		Info.AttractRange = 0.f;
	}
}

bool USelvaLightSubsystem::HasLineOfSight(const FVector& From, const FVector& To, const AActor* IgnoreA, const AActor* IgnoreB) const
{
	FCollisionQueryParams Params(SCENE_QUERY_STAT(SelvaLightLOS), false);
	if (IgnoreA)
	{
		Params.AddIgnoredActor(IgnoreA);
	}
	if (IgnoreB)
	{
		Params.AddIgnoredActor(IgnoreB);
	}
	// Seul le décor masque la lumière (troncs, rochers, murs) : les pions ne font pas d'ombre ici.
	FHitResult Hit;
	return !GetWorld()->LineTraceSingleByChannel(Hit, From, To, ECC_WorldStatic, Params);
}

bool USelvaLightSubsystem::IsLit(const FVector& Point) const
{
	TArray<FSelvaLightInfo> Lights;
	GetLights(Lights);
	for (const FSelvaLightInfo& L : Lights)
	{
		if (FVector::DistSquared(L.Location, Point) <= FMath::Square(L.GlowRadius))
		{
			return true;
		}
		if (L.BeamRange > 0.f)
		{
			const FVector To = Point - L.Location;
			const float Dist = To.Size();
			if (Dist <= L.BeamRange && Dist > KINDA_SMALL_NUMBER
				&& FVector::DotProduct(To / Dist, L.BeamDirection) >= FMath::Cos(FMath::DegreesToRadians(L.BeamHalfAngle))
				&& HasLineOfSight(L.Location, Point, L.Owner.Get(), nullptr))
			{
				return true;
			}
		}
	}
	return false;
}

bool USelvaLightSubsystem::IsInBeam(const AActor* Actor, AActor** OutBeamOwner) const
{
	if (!Actor)
	{
		return false;
	}
	TArray<FSelvaLightInfo> Lights;
	GetLights(Lights);
	// On vise le torse et la tête : un faisceau sur les jambes compte aussi.
	const FVector Center = Actor->GetActorLocation();
	const FVector Points[] = { Center, Center + FVector(0.f, 0.f, 60.f), Center - FVector(0.f, 0.f, 50.f) };
	for (const FSelvaLightInfo& L : Lights)
	{
		if (L.BeamRange <= 0.f || L.Owner.Get() == Actor)
		{
			continue;
		}
		const float CosHalf = FMath::Cos(FMath::DegreesToRadians(L.BeamHalfAngle));
		for (const FVector& P : Points)
		{
			const FVector To = P - L.Location;
			const float Dist = To.Size();
			if (Dist > L.BeamRange || Dist < KINDA_SMALL_NUMBER || FVector::DotProduct(To / Dist, L.BeamDirection) < CosHalf)
			{
				continue;
			}
			if (HasLineOfSight(L.Location, P, L.Owner.Get(), Actor))
			{
				if (OutBeamOwner)
				{
					*OutBeamOwner = L.Owner.Get();
				}
				return true;
			}
		}
	}
	return false;
}

bool USelvaLightSubsystem::FindFireRefuge(const FVector& Point, float Margin, FVector& OutFireLocation, float& OutRadius) const
{
	TArray<FSelvaLightInfo> Lights;
	GetLights(Lights);
	for (const FSelvaLightInfo& L : Lights)
	{
		if (L.Kind == ESelvaLightKind::Campfire && FVector::Dist2D(L.Location, Point) <= L.GlowRadius + Margin)
		{
			OutFireLocation = L.Location;
			OutRadius = L.GlowRadius;
			return true;
		}
	}
	return false;
}

bool USelvaLightSubsystem::FindNearestFire(const FVector& Point, float MaxDistance, FVector& OutFireLocation, float& OutRadius) const
{
	TArray<FSelvaLightInfo> Lights;
	GetLights(Lights);
	float Best = MaxDistance;
	bool bFound = false;
	for (const FSelvaLightInfo& L : Lights)
	{
		if (L.Kind != ESelvaLightKind::Campfire)
		{
			continue;
		}
		const float Dist = FVector::Dist2D(L.Location, Point);
		if (Dist <= Best)
		{
			Best = Dist;
			OutFireLocation = L.Location;
			OutRadius = L.GlowRadius;
			bFound = true;
		}
	}
	return bFound;
}

void USelvaLightSubsystem::GetAttractingLights(const FVector& ViewPoint, float RangeMultiplier, const AActor* Viewer, TArray<FSelvaLightInfo>& Out) const
{
	Out.Reset();
	TArray<FSelvaLightInfo> Lights;
	GetLights(Lights);
	for (const FSelvaLightInfo& L : Lights)
	{
		if (L.AttractRange <= 0.f || !L.Owner.IsValid())
		{
			continue;
		}
		const float Range = L.AttractRange * RangeMultiplier;
		if (FVector::DistSquared(L.Location, ViewPoint) > FMath::Square(Range))
		{
			continue;
		}
		// Une lampe se voit de loin : la lueur elle-même doit être visible (pas derrière un rocher).
		if (HasLineOfSight(ViewPoint, L.Location, Viewer, L.Owner.Get()))
		{
			Out.Add(L);
		}
	}
}

bool USelvaLightSubsystem::IsHoldingTorch(const AActor* Actor) const
{
	for (const TWeakObjectPtr<USelvaLightSourceComponent>& Weak : Sources)
	{
		const USelvaLightSourceComponent* Source = Weak.Get();
		if (Source && Source->GetOwner() == Actor && Source->IsLit() && Source->Kind == ESelvaLightKind::Torch)
		{
			return true;
		}
	}
	return false;
}

void USelvaLightSubsystem::AddTestFire(const FVector& Location, float Radius, float Lifetime)
{
	const double Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	TestFires.Add({ Location, Radius, Lifetime > 0.f ? Now + Lifetime : 0.0 });
	UE_LOG(LogSelva, Log, TEXT("[Lumière] Feu de test %d (%.0f cm%s) à %s"), TestFires.Num(), Radius,
		Lifetime > 0.f ? *FString::Printf(TEXT(", %.0f s"), Lifetime) : TEXT(""), *Location.ToCompactString());
}
