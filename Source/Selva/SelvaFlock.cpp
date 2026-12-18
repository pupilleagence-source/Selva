// Selva - vols d'oiseaux et bancs de poissons (voir l'en-tête).

#include "SelvaFlock.h"

#include "Animation/AnimationAsset.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/DamageEvents.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Net/UnrealNetwork.h"
#include "Selva.h"
#include "SelvaItemDefinition.h"
#include "SelvaItemPickup.h"
#include "SelvaShapes.h"
#include "SelvaWildlifeSubsystem.h"

namespace
{
	constexpr float FishScatterSeconds = 4.f;
	constexpr float BirdFlightSpeed = 1200.f; // cm/s
}

ASelvaFlock::ASelvaFlock()
{
	PrimaryActorTick.bCanEverTick = true;
	bReplicates = true;
	SetReplicateMovement(false); // positions calculées de chaque côté à partir du temps du serveur
	SetNetCullDistanceSquared(FMath::Square(20000.f));
	SetNetUpdateFrequency(2.f);
	SetMinNetUpdateFrequency(0.5f);
	Tags.Add(TEXT("SelvaCible")); // flèches, lances, harpons, balles
	Center = FVector::ZeroVector;
	From = FVector::ZeroVector;

	Members = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Members"));
	SetRootComponent(Members);
	Members->SetMobility(EComponentMobility::Movable);
	Members->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	Members->SetCollisionObjectType(ECC_WorldDynamic);
	Members->SetCollisionResponseToAllChannels(ECR_Block);
	Members->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
	Members->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	Members->SetCanEverAffectNavigation(false);
	Members->SetCastShadow(false);
	Members->SetCachedMaxDrawDistance(20000.f); // 14 déc. : posés jusqu'à 140 m, dessinés au-delà (pop)
}

void ASelvaFlock::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ASelvaFlock, Kind);
	DOREPLIFETIME(ASelvaFlock, Count);
	DOREPLIFETIME(ASelvaFlock, Seed);
	DOREPLIFETIME(ASelvaFlock, AliveMask);
	DOREPLIFETIME(ASelvaFlock, Center);
	DOREPLIFETIME(ASelvaFlock, From);
	DOREPLIFETIME(ASelvaFlock, MoveStart);
	DOREPLIFETIME(ASelvaFlock, MoveDuration);
	DOREPLIFETIME(ASelvaFlock, ScatterStart);
}

ASelvaFlock* ASelvaFlock::SpawnFlock(UWorld* World, ESelvaFlockKind InKind, const FVector& InCenter, int32 InCount)
{
	if (!World || World->GetNetMode() == NM_Client)
	{
		return nullptr;
	}
	ASelvaFlock* Flock = World->SpawnActorDeferred<ASelvaFlock>(ASelvaFlock::StaticClass(), FTransform(InCenter), nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!Flock)
	{
		return nullptr;
	}
	const int32 Wanted = InCount > 0 ? InCount : (InKind == ESelvaFlockKind::Birds ? FMath::RandRange(6, 12) : FMath::RandRange(6, 14));
	Flock->Kind = InKind;
	Flock->Count = static_cast<uint8>(FMath::Clamp(Wanted, 1, 32));
	Flock->Seed = FMath::Rand();
	Flock->AliveMask = Flock->Count >= 32 ? 0xFFFFFFFFu : ((1u << Flock->Count) - 1u);
	Flock->Center = InCenter;
	Flock->From = InCenter;
	Flock->FinishSpawning(FTransform(InCenter));
	return Flock;
}

void ASelvaFlock::BeginPlay()
{
	Super::BeginPlay();
	if (HasAuthority())
	{
		if (USelvaWildlifeSubsystem* Wildlife = USelvaWildlifeSubsystem::Get(this))
		{
			Wildlife->RegisterFlock(this);
		}
		ThinkCooldown = FMath::FRandRange(0.f, ThinkInterval);
	}
	BuildVisual();
}

void ASelvaFlock::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (USelvaWildlifeSubsystem* Wildlife = USelvaWildlifeSubsystem::Get(this))
	{
		Wildlife->UnregisterFlock(this);
	}
	Super::EndPlay(EndPlayReason);
}

int32 ASelvaFlock::GetNumAlive() const
{
	int32 Alive = 0;
	for (int32 i = 0; i < Count; ++i)
	{
		Alive += IsMemberAlive(i) ? 1 : 0;
	}
	return Alive;
}

double ASelvaFlock::GetServerTime() const
{
	const UWorld* World = GetWorld();
	if (!World)
	{
		return 0.0;
	}
	const AGameStateBase* GameState = World->GetGameState();
	return GameState ? GameState->GetServerWorldTimeSeconds() : World->GetTimeSeconds();
}

bool ASelvaFlock::IsScared(double ServerTime) const
{
	return Kind == ESelvaFlockKind::Birds ? ServerTime < MoveStart + MoveDuration : ServerTime < ScatterStart + FishScatterSeconds;
}

FString ASelvaFlock::GetDisplayName() const
{
	return Kind == ESelvaFlockKind::Birds ? TEXT("vol d'oiseaux") : TEXT("banc de poissons");
}

bool ASelvaFlock::GetBirdsCenter(FVector& Out) const
{
	FVector Sum = FVector::ZeroVector;
	int32 N = 0;
	for (const USkeletalMeshComponent* Bird : BirdMeshes)
	{
		if (Bird && Bird->IsVisible())
		{
			Sum += Bird->GetComponentLocation();
			++N;
		}
	}
	if (N > 0)
	{
		Out = Sum / N;
		const USkeletalMeshComponent* B = BirdMeshes[0];
		UE_LOG(LogSelva, Log, TEXT("[Test] oiseau 0 : %s, inscrit %d, caché %d, rendu récent %d, rayon %.1f, échelle %s, maillage %s"),
			*B->GetComponentLocation().ToString(), B->IsRegistered() ? 1 : 0, B->bHiddenInGame ? 1 : 0, B->WasRecentlyRendered(0.5f) ? 1 : 0,
			B->Bounds.SphereRadius, *B->GetComponentScale().ToString(), B->GetSkeletalMeshAsset() ? *B->GetSkeletalMeshAsset()->GetName() : TEXT("aucun"));
	}
	return N > 0;
}

void ASelvaFlock::GetMemberParams(int32 Index, float& OutRadius, float& OutPhase, float& OutSpeed, float& OutDepth, FVector& OutOffset) const
{
	FRandomStream Stream(Seed * 31 + Index * 7919);
	if (Kind == ESelvaFlockKind::Birds)
	{
		OutRadius = Stream.FRandRange(80.f, 450.f);
		OutPhase = Stream.FRandRange(0.f, 2.f * PI);
		OutSpeed = Stream.FRandRange(2.f, 5.f);
		OutDepth = 0.f;
		const float Angle = Stream.FRandRange(0.f, 2.f * PI);
		OutOffset = FVector(FMath::Cos(Angle) * OutRadius, FMath::Sin(Angle) * OutRadius, 0.f);
	}
	else
	{
		OutRadius = Stream.FRandRange(80.f, 350.f);
		OutPhase = Stream.FRandRange(0.f, 2.f * PI);
		OutSpeed = Stream.FRandRange(0.3f, 0.8f) * (Stream.FRand() < 0.15f ? -1.f : 1.f);
		OutDepth = Stream.FRandRange(25.f, 80.f);
		OutOffset = FVector::ZeroVector;
	}
}

FVector ASelvaFlock::GetMemberLocation(int32 Index, double ServerTime) const
{
	float Radius, Phase, Speed, Depth;
	FVector Offset;
	GetMemberParams(Index, Radius, Phase, Speed, Depth, Offset);
	const float T = static_cast<float>(FMath::Fmod(ServerTime, 10000.0));
	if (Kind == ESelvaFlockKind::Birds)
	{
		if (ServerTime < MoveStart + MoveDuration && MoveDuration > 0.f)
		{
			// En vol : du point de départ au nouveau centre, en arc, le groupe s'étire puis se resserre.
			const float Alpha = FMath::Clamp(static_cast<float>((ServerTime - MoveStart) / MoveDuration), 0.f, 1.f);
			const float Smooth = FMath::SmoothStep(0.f, 1.f, Alpha);
			const FVector Base = FMath::Lerp(FVector(From), FVector(Center), Smooth);
			const float Spread = 1.f + 2.f * Alpha * (1.f - Alpha);
			// Arc à la mesure du trajet : un court changement de coin passe à 8-10 m de haut (on voit les corbeaux),
			// une fuite de 60-100 m monte jusqu'à 25 m.
			const float Arc = FMath::Clamp(0.22f * FVector::Dist2D(FVector(From), FVector(Center)), 600.f, 2500.f) * FMath::Sin(PI * Alpha);
			const FVector Flutter(0.f, 0.f, 30.f * FMath::Sin(T * Speed * 3.f + Phase));
			return Base + Offset * Spread + FVector(0.f, 0.f, Arc + 40.f) + Flutter;
		}
		// Au sol : picorent en sautillant.
		const float Hop = FMath::Abs(FMath::Sin(T * Speed + Phase)) * 10.f;
		return FVector(Center) + Offset + FVector(0.f, 0.f, 8.f + Hop);
	}
	// Poissons : ronde sous la surface ; dispersés, ils s'écartent et filent plus vite.
	float Scatter = 0.f;
	if (ServerTime < ScatterStart + FishScatterSeconds)
	{
		const float Age = static_cast<float>(ServerTime - ScatterStart);
		Scatter = FMath::Sin(PI * FMath::Clamp(Age / FishScatterSeconds, 0.f, 1.f));
	}
	const float Angle = Phase + T * Speed * (1.f + 2.f * Scatter);
	const float R = Radius * (1.f + 1.5f * Scatter);
	return FVector(Center) + FVector(FMath::Cos(Angle) * R, FMath::Sin(Angle) * R, -Depth - 20.f * FMath::Sin(T * 0.7f + Phase));
}

void ASelvaFlock::BuildVisual()
{
	if (bVisualBuilt || Count == 0 || !Members)
	{
		return;
	}
	bVisualBuilt = true;
	// 13 déc. (« les oiseaux sont des sphères rouges ») : des anis noirs (le corbeau animé de l'Animal Variety
	// Pack réduit à 38 cm), un modèle par oiseau ; les sphères restent, invisibles, pour les flèches.
	USkeletalMesh* Crow = Kind == ESelvaFlockKind::Birds && GetNetMode() != NM_DedicatedServer
		? LoadObject<USkeletalMesh>(nullptr, TEXT("/Game/AnimalVarietyPack/Crow/Meshes/SK_Crow.SK_Crow"), nullptr, LOAD_NoWarn | LOAD_Quiet) : nullptr;
	if (Crow)
	{
		const FBoxSphereBounds Bounds = Crow->GetBounds();
		// Le corbeau regarde vers +Y : sa longueur (bec à queue) est sur Y, X est l'envergure de la pose de référence.
		BirdScale = 42.f / FMath::Max(2.f * Bounds.BoxExtent.Y, 1.f);
		BirdFeetZ = (Bounds.Origin.Z - Bounds.BoxExtent.Z) * BirdScale;
		for (int32 i = 0; i < Count; ++i)
		{
			USkeletalMeshComponent* Bird = NewObject<USkeletalMeshComponent>(this);
			Bird->SetupAttachment(Members);
			Bird->SetUsingAbsoluteLocation(true);
			Bird->SetUsingAbsoluteRotation(true);
			Bird->SetUsingAbsoluteScale(true);
			Bird->SetSkeletalMesh(Crow);
			Bird->SetWorldScale3D(FVector(BirdScale));
			Bird->SetAnimationMode(EAnimationMode::AnimationSingleNode);
			Bird->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Bird->SetCastShadow(false);
			Bird->SetCachedMaxDrawDistance(20000.f);
			Bird->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::OnlyTickPoseWhenRendered;
			Bird->bEnableUpdateRateOptimizations = true;
			Bird->RegisterComponent();
			BirdMeshes.Add(Bird);
			BirdAnims.Add(nullptr);
		}
		Members->SetHiddenInGame(true);
		UE_LOG(LogSelva, Log, TEXT("[Faune] oiseaux : %d modèles, échelle %.3f, pieds %.1f cm, boîte %s"), BirdMeshes.Num(), BirdScale, BirdFeetZ, *Crow->GetBounds().BoxExtent.ToString());
	}
	// Poissons (et oiseaux sans le pack) : une sphère étirée par membre.
	Members->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, SelvaShapes::SpherePath));
	SelvaShapes::ApplyColor(Members, Kind == ESelvaFlockKind::Birds ? FLinearColor(0.6f, 0.08f, 0.05f) : FLinearColor(0.55f, 0.6f, 0.62f), 0.4f);
	Members->ClearInstances();
	const double Now = GetServerTime();
	for (int32 i = 0; i < Count; ++i)
	{
		Members->AddInstance(FTransform(FQuat::Identity, GetMemberLocation(i, Now), FVector(0.25f, 0.12f, 0.12f)), true);
	}
	UpdateInstances(Now);
}

void ASelvaFlock::UpdateInstances(double ServerTime)
{
	if (!Members || Members->GetInstanceCount() != Count)
	{
		return;
	}
	TArray<FTransform> Transforms;
	Transforms.Reserve(Count);
	FVector Mean = FVector::ZeroVector;
	int32 Alive = 0;
	const FVector Size = Kind == ESelvaFlockKind::Birds ? FVector(0.28f, 0.12f, 0.12f) : FVector(0.3f, 0.08f, 0.12f);
	for (int32 i = 0; i < Count; ++i)
	{
		const FVector Here = GetMemberLocation(i, ServerTime);
		if (!IsMemberAlive(i))
		{
			Transforms.Add(FTransform(FQuat::Identity, Here, FVector::ZeroVector)); // tombé : invisible et sans collision
			continue;
		}
		const FVector Ahead = GetMemberLocation(i, ServerTime + 0.1) - Here;
		const FRotator Facing = Ahead.SizeSquared() > 1.f ? Ahead.Rotation() : FRotator::ZeroRotator;
		Transforms.Add(FTransform(Facing, Here, Size));
		Mean += Here;
		++Alive;
	}
	if (Alive > 0)
	{
		// L'acteur suit le groupe (pertinence réseau et distance de détail) ; les instances sont
		// ensuite posées en coordonnées du monde.
		SetActorLocation(Mean / Alive, false, nullptr, ETeleportType::TeleportPhysics);
	}
	Members->BatchUpdateInstancesTransforms(0, Transforms, true, true, true);
}

void ASelvaFlock::UpdateBirdMeshes(double ServerTime)
{
	static const TCHAR* AnimPaths[] = {
		TEXT("/Game/AnimalVarietyPack/Crow/Animations/ANIM_Crow_Fly.ANIM_Crow_Fly"),
		TEXT("/Game/AnimalVarietyPack/Crow/Animations/ANIM_Crow_Glide.ANIM_Crow_Glide"),
		TEXT("/Game/AnimalVarietyPack/Crow/Animations/ANIM_Crow_TakeOff.ANIM_Crow_TakeOff"),
		TEXT("/Game/AnimalVarietyPack/Crow/Animations/ANIM_Crow_Landing.ANIM_Crow_Landing"),
		TEXT("/Game/AnimalVarietyPack/Crow/Animations/ANIM_Crow_EatSomething.ANIM_Crow_EatSomething"),
		TEXT("/Game/AnimalVarietyPack/Crow/Animations/ANIM_Crow_IdleLookAround.ANIM_Crow_IdleLookAround"),
		TEXT("/Game/AnimalVarietyPack/Crow/Animations/ANIM_Crow_Hop.ANIM_Crow_Hop"),
		TEXT("/Game/AnimalVarietyPack/Crow/Animations/ANIM_Crow_IdleScratchWing.ANIM_Crow_IdleScratchWing"),
	};
	enum { Fly, Glide, TakeOff, Landing, Eat, Look, Hop, Scratch, NumAnims };
	static UAnimationAsset* Anims[NumAnims] = {};
	static bool bLoaded = false;
	if (!bLoaded)
	{
		bLoaded = true;
		for (int32 a = 0; a < NumAnims; ++a)
		{
			Anims[a] = LoadObject<UAnimationAsset>(nullptr, AnimPaths[a], nullptr, LOAD_NoWarn | LOAD_Quiet);
			if (Anims[a])
			{
				Anims[a]->AddToRoot(); // gardées pour toute la partie (pointeurs statiques)
			}
		}
	}
	UWorld* World = GetWorld();
	const bool bFlying = Kind == ESelvaFlockKind::Birds && MoveDuration > 0.f && ServerTime < MoveStart + MoveDuration;
	const float Alpha = MoveDuration > 0.f ? FMath::Clamp(static_cast<float>((ServerTime - MoveStart) / MoveDuration), 0.f, 1.f) : 1.f;
	// Posés : le sol sous chacun, mesuré une fois par point de pose.
	if (!bFlying && !FVector(Center).Equals(BirdGroundCenter, 1.f))
	{
		BirdGroundCenter = Center;
		BirdGroundZ.SetNum(Count);
		FCollisionQueryParams Params(SCENE_QUERY_STAT(SelvaBirdGround), false, this);
		for (int32 i = 0; i < Count; ++i)
		{
			float Radius, Phase, Speed, Depth;
			FVector Offset;
			GetMemberParams(i, Radius, Phase, Speed, Depth, Offset);
			const FVector At = FVector(Center) + Offset;
			FHitResult Hit;
			BirdGroundZ[i] = World->LineTraceSingleByChannel(Hit, At + FVector(0.f, 0.f, 250.f), At - FVector(0.f, 0.f, 800.f), ECC_WorldStatic, Params)
				? Hit.ImpactPoint.Z : Center.Z;
		}
	}
	const float T = static_cast<float>(FMath::Fmod(ServerTime, 10000.0));
	for (int32 i = 0; i < BirdMeshes.Num(); ++i)
	{
		USkeletalMeshComponent* Bird = BirdMeshes[i];
		if (!Bird)
		{
			continue;
		}
		if (!IsMemberAlive(i))
		{
			Bird->SetVisibility(false);
			continue;
		}
		float Radius, Phase, Speed, Depth;
		FVector Offset;
		GetMemberParams(i, Radius, Phase, Speed, Depth, Offset);
		FVector Here = GetMemberLocation(i, ServerTime);
		FQuat Facing;
		int32 Want = Eat;
		bool bLoop = true;
		if (bFlying)
		{
			const FVector Ahead = GetMemberLocation(i, ServerTime + 0.1) - Here;
			FRotator Dir = Ahead.SizeSquared() > 1.f ? Ahead.Rotation() : FRotator::ZeroRotator;
			Dir.Pitch = FMath::Clamp(Dir.Pitch, -25.f, 25.f);
			Facing = Dir.Quaternion();
			if (Alpha < 0.12f)
			{
				Want = TakeOff;
				bLoop = false;
			}
			else if (Alpha > 0.88f)
			{
				Want = Landing;
				bLoop = false;
			}
			else
			{
				Want = (i % 3 == 0 && Alpha > 0.35f && Alpha < 0.7f) ? Glide : Fly;
			}
		}
		else
		{
			// Au sol : chacun picore, regarde autour, sautille ou se gratte l'aile, à son rythme.
			Here.Z = BirdGroundZ.IsValidIndex(i) ? BirdGroundZ[i] : Here.Z;
			const int32 Slot = FMath::FloorToInt((T + Phase * 3.f) / 4.5f);
			static const int32 Cycle[] = { Eat, Eat, Look, Hop, Eat, Scratch, Look };
			Want = Cycle[(Slot + i) % UE_ARRAY_COUNT(Cycle)];
			const float Yaw = FMath::RadiansToDegrees(Phase) + 70.f * (Slot % 4);
			Facing = FRotator(0.f, Yaw, 0.f).Quaternion();
		}
		Bird->SetVisibility(true);
		// Le maillage du pack regarde vers +Y : un quart de tour pour qu'il regarde où il va.
		Bird->SetWorldLocationAndRotation(Here - FVector(0.f, 0.f, BirdFeetZ), Facing * FRotator(0.f, -90.f, 0.f).Quaternion());
		UAnimationAsset* Anim = Anims[Want] ? Anims[Want] : Anims[Fly];
		if (Anim && BirdAnims.IsValidIndex(i) && BirdAnims[i] != Anim)
		{
			BirdAnims[i] = Anim;
			Bird->PlayAnimation(Anim, bLoop);
			Bird->SetPlayRate(FMath::FRandRange(0.9f, 1.1f));
		}
	}
}

void ASelvaFlock::SetSignificance(int32 Level)
{
	ThinkInterval = Level <= 0 ? 0.3f : (Level == 1 ? 0.6f : 1.5f);
	InstanceInterval = Level <= 0 ? 0.f : (Level == 1 ? 0.1f : 0.5f);
}

void ASelvaFlock::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!bVisualBuilt)
	{
		BuildVisual(); // client : Kind et Count arrivent avec la première réplication
	}
	if (!HasAuthority())
	{
		// Client : détail selon la distance à sa propre caméra.
		if (const APlayerController* PC = GetWorld()->GetFirstPlayerController())
		{
			FVector View;
			FRotator ViewRot;
			PC->GetPlayerViewPoint(View, ViewRot);
			const float Distance = FVector::Dist(View, GetActorLocation());
			SetSignificance(Distance < 4000.f ? 0 : (Distance < 10000.f ? 1 : 2));
		}
	}
	InstanceCooldown -= DeltaSeconds;
	if (InstanceCooldown <= 0.f)
	{
		InstanceCooldown = InstanceInterval;
		UpdateInstances(GetServerTime());
	}
	if (BirdMeshes.Num() > 0)
	{
		UpdateBirdMeshes(GetServerTime()); // chaque image : un vol à 10 images par seconde saccadait
	}
	if (HasAuthority())
	{
		ThinkCooldown -= DeltaSeconds;
		if (ThinkCooldown <= 0.f)
		{
			ThinkCooldown = ThinkInterval;
			Think();
		}
	}
}

void ASelvaFlock::Think()
{
	if (GetNumAlive() == 0)
	{
		if (GetLifeSpan() <= 0.f)
		{
			SetLifeSpan(3.f);
		}
		return;
	}
	const USelvaWildlifeSubsystem* Wildlife = USelvaWildlifeSubsystem::Get(this);
	if (!Wildlife)
	{
		return;
	}
	const double Now = GetServerTime();
	if (IsScared(Now))
	{
		return;
	}
	for (const FSelvaSurvivorInfo& S : Wildlife->GetSurvivors())
	{
		if (!S.Pawn.IsValid())
		{
			continue;
		}
		if (Kind == ESelvaFlockKind::Birds)
		{
			const float Reach = ScareRadius * (S.bSprinting ? 1.7f : 1.f) * (S.bCrouched ? 0.5f : 1.f);
			if (FVector::Dist2D(S.Location, Center) < Reach && FMath::Abs(S.Location.Z - Center.Z) < 1500.f)
			{
				ServerScare(S.Location);
				return;
			}
		}
		else if (FVector::Dist2D(S.Location, Center) < 500.f + (S.bSprinting ? 300.f : 0.f) && FMath::Abs(S.Location.Z - Center.Z) < 300.f)
		{
			ServerScare(S.Location);
			return;
		}
	}
	if (Kind == ESelvaFlockKind::Birds)
	{
		Wander(Now);
	}
}

void ASelvaFlock::Wander(double Now)
{
	// 13 déc. (« ciel vide, aucun oiseau ») : sans danger, le vol change de coin toutes les 40 à 90 s et se
	// pose à 25-60 m du survivant le plus proche : on le voit passer dans le ciel puis picorer pas trop loin.
	if (NextWander < 0.0)
	{
		NextWander = Now + FMath::FRandRange(15.f, 45.f);
		return;
	}
	if (Now < NextWander)
	{
		return;
	}
	NextWander = Now + FMath::FRandRange(40.f, 90.f);
	const USelvaWildlifeSubsystem* Wildlife = USelvaWildlifeSubsystem::Get(this);
	if (!Wildlife)
	{
		return;
	}
	const FSelvaSurvivorInfo* Near = nullptr;
	float Best = 20000.f;
	for (const FSelvaSurvivorInfo& S : Wildlife->GetSurvivors())
	{
		const float D = S.Pawn.IsValid() ? FVector::Dist2D(S.Location, Center) : TNumericLimits<float>::Max();
		if (D < Best)
		{
			Best = D;
			Near = &S;
		}
	}
	if (!Near)
	{
		return;
	}
	// 13 déc. (corbeaux à 43 m réduits à des points) : le vol passe de l'autre côté du survivant, donc au-dessus de
	// lui, et se pose à 15-30 m (il s'effraie à 12 m). Loin du survivant (plus de 80 m), il s'en rapproche d'abord.
	FVector Across = (Near->Location - FVector(Center)).GetSafeNormal2D();
	if (Across.IsNearlyZero())
	{
		Across = FRotator(0.f, FMath::FRandRange(0.f, 360.f), 0.f).Vector();
	}
	// Un seul vol à la fois tout près d'un survivant : les autres changent de coin à 35-70 m.
	bool bOtherClose = false;
	for (TActorIterator<ASelvaFlock> It(GetWorld()); It; ++It)
	{
		bOtherClose |= *It != this && It->GetKind() == ESelvaFlockKind::Birds && FVector::Dist2D(It->GetCenter(), Near->Location) < 3500.f;
	}
	const float MinLand = bOtherClose ? 3500.f : 1500.f;
	const float MaxLand = bOtherClose ? 7000.f : 3000.f;
	for (int32 Attempt = 0; Attempt < 6; ++Attempt)
	{
		const float Spread = Attempt < 3 && !bOtherClose ? 35.f : 180.f;
		const FVector Around = Near->Location + FRotator(0.f, FMath::FRandRange(-Spread, Spread), 0.f).RotateVector(Across) * FMath::FRandRange(MinLand, MaxLand);
		FVector Ground;
		if (Wildlife->TraceGround(Around, Ground) && !Wildlife->IsWaterAt(Ground) && FMath::Abs(Ground.Z - Near->Location.Z) < 1500.f)
		{
			From = Center;
			Center = Ground;
			MoveStart = static_cast<float>(Now);
			MoveDuration = FMath::Max(3.f, FVector::Dist(FVector(From), Ground) / BirdFlightSpeed);
			ForceNetUpdate();
			return;
		}
	}
}

void ASelvaFlock::ServerScare(const FVector& Danger)
{
	if (!HasAuthority())
	{
		return;
	}
	const double Now = GetServerTime();
	if (Kind == ESelvaFlockKind::Fish)
	{
		if (Now >= ScatterStart + FishScatterSeconds * 0.5f)
		{
			ScatterStart = static_cast<float>(Now);
			ForceNetUpdate();
		}
		return;
	}
	if (IsScared(Now))
	{
		return; // déjà en vol
	}
	// Envol à l'opposé du danger, vers un autre coin de sol à 60-100 m.
	const USelvaWildlifeSubsystem* Wildlife = USelvaWildlifeSubsystem::Get(this);
	FVector Away = (FVector(Center) - Danger).GetSafeNormal2D();
	if (Away.IsNearlyZero())
	{
		Away = FRotator(0.f, FMath::FRandRange(0.f, 360.f), 0.f).Vector();
	}
	FVector Target = FVector(Center) + FRotator(0.f, FMath::FRandRange(-50.f, 50.f), 0.f).RotateVector(Away) * FMath::FRandRange(6000.f, 10000.f);
	FVector Ground;
	if (Wildlife && Wildlife->TraceGround(Target, Ground) && !Wildlife->IsWaterAt(Ground))
	{
		Target = Ground;
	}
	From = Center;
	Center = Target;
	MoveStart = static_cast<float>(Now);
	MoveDuration = FMath::Max(3.f, FVector::Dist(FVector(From), Target) / BirdFlightSpeed);
	ForceNetUpdate();
	UE_LOG(LogSelva, Verbose, TEXT("[Faune] %s s'envole vers %.0f m plus loin"), *GetDisplayName(), FVector::Dist2D(FVector(From), Target) / 100.f);
}

bool ASelvaFlock::ServerKillMember(int32 Index, const FVector& Near)
{
	if (!HasAuthority())
	{
		return false;
	}
	const double Now = GetServerTime();
	if (!IsMemberAlive(Index))
	{
		// Le membre le plus proche du point touché.
		Index = INDEX_NONE;
		float Best = 250.f * 250.f;
		for (int32 i = 0; i < Count; ++i)
		{
			const float D = FVector::DistSquared(GetMemberLocation(i, Now), Near);
			if (IsMemberAlive(i) && D < Best)
			{
				Best = D;
				Index = i;
			}
		}
	}
	if (Index == INDEX_NONE)
	{
		return false;
	}
	const FVector Where = GetMemberLocation(Index, Now);
	AliveMask &= ~(1u << Index);
	ForceNetUpdate();
	// Viande à ramasser au sol (oiseau) ou à la surface (poisson).
	FVector Drop = Where;
	FVector Ground;
	const USelvaWildlifeSubsystem* Wildlife = USelvaWildlifeSubsystem::Get(this);
	if (Kind == ESelvaFlockKind::Birds && Wildlife && Wildlife->TraceGround(Where, Ground))
	{
		Drop = Ground + FVector(0.f, 0.f, 15.f);
	}
	else if (Kind == ESelvaFlockKind::Fish)
	{
		Drop = FVector(Where.X, Where.Y, Center.Z + 5.f);
	}
	ASelvaItemPickup::SpawnPickup(GetWorld(), Kind == ESelvaFlockKind::Birds ? SelvaItems::Ids::RawMeat : SelvaItems::Ids::RawFish, 1, Drop, FMath::FRandRange(0.f, 360.f));
	UE_LOG(LogSelva, Log, TEXT("[Faune] %s : un membre touché (%d restants)"), *GetDisplayName(), GetNumAlive());
	ServerScare(Near);
	UpdateInstances(Now);
	return true;
}

float ASelvaFlock::TakeDamage(float DamageAmount, const FDamageEvent& DamageEvent, AController* EventInstigator, AActor* DamageCauser)
{
	const float Applied = Super::TakeDamage(DamageAmount, DamageEvent, EventInstigator, DamageCauser);
	if (!HasAuthority() || DamageAmount <= 0.f)
	{
		return Applied;
	}
	int32 Index = INDEX_NONE;
	FVector Near = DamageCauser ? DamageCauser->GetActorLocation() : GetActorLocation();
	if (DamageEvent.IsOfType(FPointDamageEvent::ClassID))
	{
		const FPointDamageEvent& Point = static_cast<const FPointDamageEvent&>(DamageEvent);
		if (Point.HitInfo.GetComponent() == Members || Point.HitInfo.GetActor() == this)
		{
			Index = Point.HitInfo.Item;
		}
		Near = Point.HitInfo.ImpactPoint;
	}
	ServerKillMember(Index, Near);
	return DamageAmount;
}
