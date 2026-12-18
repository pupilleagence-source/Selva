// Selva - traîneau (voir l'en-tête).

#include "SelvaSled.h"

#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Net/UnrealNetwork.h"
#include "Selva.h"
#include "SelvaAnimal.h"
#include "SelvaPlayerState.h"
#include "SelvaShapes.h"
#include "SelvaSurvivalComponent.h"

namespace
{
	const FLinearColor SledWood(0.4f, 0.27f, 0.15f);
	const FLinearColor SledLog(0.35f, 0.22f, 0.12f);

	UStaticMeshComponent* AddSledPart(AActor* Owner, USceneComponent* Parent, const TCHAR* Shape, const FVector& Location, const FRotator& Rotation, const FVector& SizeCm, const FLinearColor& Color)
	{
		UStaticMeshComponent* Part = NewObject<UStaticMeshComponent>(Owner);
		Part->SetupAttachment(Parent);
		Part->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, Shape));
		Part->SetRelativeLocationAndRotation(Location, Rotation);
		Part->SetRelativeScale3D(SizeCm / 100.f);
		Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Part->SetCanEverAffectNavigation(false);
		Part->RegisterComponent();
		SelvaShapes::ApplyColor(Part, Color);
		return Part;
	}
}

ASelvaSled::ASelvaSled()
{
	bReplicates = true;
	SetReplicateMovement(true);
	SetNetUpdateFrequency(30.f);
	PrimaryActorTick.bCanEverTick = true;

	// Boîte de visée (E, F) : bloque la visibilité, laisse passer les joueurs (pas de blocage en tirant).
	Box = CreateDefaultSubobject<UBoxComponent>(TEXT("Box"));
	Box->InitBoxExtent(FVector(85.f, 38.f, 22.f));
	Box->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	Box->SetCollisionObjectType(ECC_WorldDynamic);
	Box->SetCollisionResponseToAllChannels(ECR_Ignore);
	Box->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	Box->SetCanEverAffectNavigation(false);
	RootComponent = Box;
}

void ASelvaSled::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ASelvaSled, LogCount);
	DOREPLIFETIME(ASelvaSled, Carcass);
	DOREPLIFETIME(ASelvaSled, Puller);
}

void ASelvaSled::BeginPlay()
{
	Super::BeginPlay();
	if (HasAuthority())
	{
		// Posé au ras du sol : la boîte repose sur le terrain.
		FHitResult Ground;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(SelvaSledGround), false, this);
		const FVector Here = GetActorLocation();
		if (GetWorld()->LineTraceSingleByChannel(Ground, Here + FVector(0.f, 0.f, 150.f), Here - FVector(0.f, 0.f, 400.f), ECC_WorldStatic, Params))
		{
			SetActorLocation(Ground.ImpactPoint + FVector(0.f, 0.f, Box->GetUnscaledBoxExtent().Z));
		}
	}
	BuildVisual();
}

void ASelvaSled::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (HasAuthority() && Carcass)
	{
		ServerUnloadCarcass();
	}
	Super::EndPlay(EndPlayReason);
}

void ASelvaSled::BuildVisual()
{
	if (bVisualBuilt || GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	bVisualBuilt = true;
	const float Base = -Box->GetUnscaledBoxExtent().Z;
	// Plateau de trois planches, deux patins relevés à l'avant, une traverse.
	for (int32 Plank = -1; Plank <= 1; ++Plank)
	{
		AddSledPart(this, Box, SelvaShapes::CubePath, FVector(0.f, Plank * 24.f, Base + 14.f), FRotator::ZeroRotator, FVector(160.f, 22.f, 4.f), SledWood);
	}
	for (const float Side : { -30.f, 30.f })
	{
		AddSledPart(this, Box, SelvaShapes::CylinderPath, FVector(-5.f, Side, Base + 5.f), FRotator(-90.f, 0.f, 0.f), FVector(6.f, 6.f, 160.f), SledWood);
		AddSledPart(this, Box, SelvaShapes::CylinderPath, FVector(84.f, Side, Base + 14.f), FRotator(-45.f, 0.f, 0.f), FVector(6.f, 6.f, 30.f), SledWood);
	}
	AddSledPart(this, Box, SelvaShapes::CylinderPath, FVector(78.f, 0.f, Base + 20.f), FRotator(0.f, 0.f, 90.f), FVector(5.f, 5.f, 70.f), SledWood);
	RopeMesh = AddSledPart(this, Box, SelvaShapes::CylinderPath, FVector::ZeroVector, FRotator::ZeroRotator, FVector(1.5f, 1.5f, 100.f), FLinearColor(0.45f, 0.38f, 0.2f));
	RopeMesh->SetVisibility(false);
	RefreshLoadVisual();
}

void ASelvaSled::OnRep_Load()
{
	RefreshLoadVisual();
}

void ASelvaSled::RefreshLoadVisual()
{
	if (!bVisualBuilt)
	{
		return;
	}
	// Bûches couchées en long, deux rangées de quatre.
	const float Base = -Box->GetUnscaledBoxExtent().Z;
	while (LogMeshes.Num() < LogCount)
	{
		const int32 Index = LogMeshes.Num();
		const float Y = ((Index % 4) - 1.5f) * 17.f;
		const float Z = Base + 28.f + (Index / 4) * 16.f;
		LogMeshes.Add(AddSledPart(this, Box, SelvaShapes::CylinderPath, FVector(-4.f, Y, Z), FRotator(-90.f, 0.f, 0.f), FVector(16.f, 16.f, 140.f), SledLog));
	}
	while (LogMeshes.Num() > LogCount)
	{
		if (UStaticMeshComponent* Last = LogMeshes.Pop())
		{
			Last->DestroyComponent();
		}
	}
}

void ASelvaSled::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (HasAuthority())
	{
		ServerFollow(DeltaSeconds);
	}
	UpdateRopeVisual();
}

void ASelvaSled::UpdateRopeVisual()
{
	if (!RopeMesh)
	{
		return;
	}
	const APawn* By = Puller;
	RopeMesh->SetVisibility(By != nullptr);
	if (!By)
	{
		return;
	}
	// Corde de l'avant du traîneau à la hanche de celui qui tire.
	const FVector From = GetActorTransform().TransformPosition(FVector(80.f, 0.f, 0.f));
	const FVector To = By->GetActorLocation() - FVector(0.f, 0.f, 10.f);
	const FVector Span = To - From;
	RopeMesh->SetWorldLocationAndRotation((From + To) * 0.5f, FRotationMatrix::MakeFromZ(Span.GetSafeNormal()).Rotator());
	RopeMesh->SetWorldScale3D(FVector(0.015f, 0.015f, Span.Size() / 100.f));
}

void ASelvaSled::ServerFollow(float DeltaSeconds)
{
	if (!Puller)
	{
		return;
	}
	const USelvaSurvivalComponent* Survival = Puller->FindComponentByClass<USelvaSurvivalComponent>();
	const ASelvaPlayerState* PS = Puller->GetPlayerState<ASelvaPlayerState>();
	if (!IsValid(Puller) || Puller->IsActorBeingDestroyed() || (Survival && Survival->IsDead()))
	{
		ServerRelease();
		return;
	}
	if (PS && PS->IsInCave())
	{
		ServerRelease(TEXT("Le traîneau ne passe pas dans la grotte : laissé à l'entrée"));
		return;
	}
	// Le traîneau traîne au bout de sa corde, dans l'axe de celui qui tire.
	const FVector PullerLoc = Puller->GetActorLocation();
	FVector Away = GetActorLocation() - PullerLoc;
	Away.Z = 0.f;
	if (Away.SizeSquared() < 1.f)
	{
		Away = -Puller->GetActorForwardVector();
	}
	const float Distance = Away.Size();
	FVector Target = GetActorLocation();
	if (Distance > RopeLength)
	{
		Target = PullerLoc + Away / Distance * RopeLength;
	}
	// Collé au sol.
	FHitResult Ground;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(SelvaSledFollow), false, this);
	Params.AddIgnoredActor(Puller);
	if (Carcass)
	{
		Params.AddIgnoredActor(Carcass);
	}
	const float HalfHeight = Box->GetUnscaledBoxExtent().Z;
	if (GetWorld()->LineTraceSingleByChannel(Ground, FVector(Target.X, Target.Y, PullerLoc.Z + 150.f), FVector(Target.X, Target.Y, PullerLoc.Z - 600.f), ECC_WorldStatic, Params))
	{
		Target.Z = Ground.ImpactPoint.Z + HalfHeight;
		// Pente : le plateau suit le sol (tangage), le nez tourné vers celui qui tire.
		const FVector Forward = (PullerLoc - Target).GetSafeNormal2D();
		const FVector Flat = FVector::VectorPlaneProject(Forward, Ground.ImpactNormal).GetSafeNormal();
		const FRotator Wanted = FRotationMatrix::MakeFromXZ(Flat.IsNearlyZero() ? Forward : Flat, Ground.ImpactNormal).Rotator();
		SetActorLocationAndRotation(Target, FMath::RInterpTo(GetActorRotation(), Wanted, DeltaSeconds, 6.f));
	}
	else
	{
		SetActorLocation(Target);
	}
}

void ASelvaSled::SetPuller(APawn* NewPuller)
{
	Puller = NewPuller;
	ForceNetUpdate();
}

FString ASelvaSled::ServerTogglePull(APawn* By)
{
	if (!HasAuthority() || !By)
	{
		return FString();
	}
	if (Puller == By)
	{
		ServerRelease();
		return TEXT("Traîneau lâché");
	}
	if (Puller)
	{
		return TEXT("Quelqu'un tire déjà ce traîneau");
	}
	const ASelvaPlayerState* PS = By->GetPlayerState<ASelvaPlayerState>();
	if (PS && PS->IsInCave())
	{
		return TEXT("Le traîneau ne passe pas dans la grotte");
	}
	// Un seul traîneau à la fois par joueur.
	for (TActorIterator<ASelvaSled> It(GetWorld()); It; ++It)
	{
		if (*It != this && It->GetPuller() == By)
		{
			It->ServerRelease();
		}
	}
	SetPuller(By);
	UE_LOG(LogSelva, Log, TEXT("[Équipement] %s tire %s (%d bûches%s)"), *By->GetName(), *GetName(), LogCount, Carcass ? TEXT(", un gibier") : TEXT(""));
	return TEXT("Tu tires le traîneau (F : le lâcher)");
}

void ASelvaSled::ServerRelease(const TCHAR* Reason)
{
	if (!Puller)
	{
		return;
	}
	if (Reason)
	{
		UE_LOG(LogSelva, Log, TEXT("[Équipement] %s : %s"), *GetName(), Reason);
	}
	SetPuller(nullptr);
}

void ASelvaSled::ServerSetLogs(int32 Count)
{
	LogCount = FMath::Clamp(Count, 0, MaxLogs);
	ForceNetUpdate();
	OnRep_Load();
}

FString ASelvaSled::ServerUse(APawn* By)
{
	ASelvaPlayerState* PS = By ? By->GetPlayerState<ASelvaPlayerState>() : nullptr;
	if (!HasAuthority() || !PS)
	{
		return FString();
	}
	// Bûches dans les bras : en charger une.
	if (PS->GetLogCount() > 0)
	{
		if (Carcass)
		{
			return TEXT("Le traîneau porte déjà un gibier");
		}
		if (LogCount >= MaxLogs)
		{
			return TEXT("Traîneau plein (8 bûches)");
		}
		if (PS->TrySpendLogs(1))
		{
			ServerSetLogs(LogCount + 1);
			return FString::Printf(TEXT("Bûche chargée (%d / %d)"), LogCount, MaxLogs);
		}
		return FString();
	}
	// Gibier à bord : le décharger à côté.
	if (Carcass)
	{
		ServerUnloadCarcass();
		return TEXT("Gibier déchargé");
	}
	// Mains libres : reprendre une bûche.
	if (LogCount > 0)
	{
		if (PS->AddLogs(1) > 0)
		{
			ServerSetLogs(LogCount - 1);
			return FString::Printf(TEXT("Bûche reprise (%d sur le traîneau)"), LogCount);
		}
		return TEXT("Les bras sont pleins");
	}
	// Traîneau vide : charger la carcasse entière la plus proche (4 m).
	ASelvaAnimal* Best = nullptr;
	float BestDist = 400.f;
	for (TActorIterator<ASelvaAnimal> It(GetWorld()); It; ++It)
	{
		const float Dist = FVector::Dist(It->GetActorLocation(), GetActorLocation());
		if (It->IsDead() && !It->IsSkinned() && !It->GetAttachParentActor() && Dist < BestDist)
		{
			Best = *It;
			BestDist = Dist;
		}
	}
	if (Best && ServerLoadCarcass(Best))
	{
		return FString::Printf(TEXT("%s chargé sur le traîneau"), *Best->GetDisplayName());
	}
	return TEXT("Traîneau vide : apporte des bûches ou un gibier");
}

bool ASelvaSled::ServerLoadCarcass(ASelvaAnimal* Animal)
{
	if (!HasAuthority() || !IsValid(Animal) || !Animal->IsDead() || Animal->IsSkinned() || Carcass || LogCount > 0)
	{
		return false;
	}
	Animal->WakeReplication(); // la carcasse dormait pour le réseau : les clients doivent la voir bouger
	Animal->SetActorEnableCollision(false);
	if (UCharacterMovementComponent* Move = Animal->GetCharacterMovement())
	{
		Move->DisableMovement();
	}
	Animal->AttachToActor(this, FAttachmentTransformRules::KeepWorldTransform);
	Animal->SetActorRelativeLocation(FVector(0.f, 0.f, Animal->GetSimpleCollisionHalfHeight() + 10.f));
	Animal->SetActorRelativeRotation(FRotator::ZeroRotator);
	Carcass = Animal;
	ForceNetUpdate();
	UE_LOG(LogSelva, Log, TEXT("[Équipement] %s chargé sur %s"), *Animal->GetName(), *GetName());
	return true;
}

void ASelvaSled::ServerUnloadCarcass()
{
	ASelvaAnimal* Animal = Carcass;
	Carcass = nullptr;
	ForceNetUpdate();
	if (!IsValid(Animal))
	{
		return;
	}
	Animal->DetachFromActor(FDetachmentTransformRules::KeepWorldTransform);
	Animal->WakeReplication(); // se rendort une fois posée
	Animal->SetActorLocation(GetActorLocation() + GetActorRightVector() * 120.f + FVector(0.f, 0.f, 60.f));
	Animal->SetActorEnableCollision(true);
	if (UCharacterMovementComponent* Move = Animal->GetCharacterMovement())
	{
		Move->SetMovementMode(MOVE_Falling); // retombe au sol
	}
}

FString ASelvaSled::GetAimText(const APawn* Viewer) const
{
	FString Text = TEXT("Traîneau");
	if (Carcass)
	{
		Text += FString::Printf(TEXT("  (%s)"), *Carcass->GetDisplayName());
	}
	else
	{
		Text += FString::Printf(TEXT("  %d / %d bûches"), LogCount, MaxLogs);
	}
	const ASelvaPlayerState* PS = Viewer ? Viewer->GetPlayerState<ASelvaPlayerState>() : nullptr;
	if (Puller == Viewer)
	{
		Text += TEXT("   F : lâcher");
	}
	else if (!Puller)
	{
		Text += TEXT("   F : tirer");
	}
	if (PS && PS->GetLogCount() > 0)
	{
		Text += TEXT("   E : charger une bûche");
	}
	else if (Carcass)
	{
		Text += TEXT("   E : décharger le gibier");
	}
	else if (LogCount > 0)
	{
		Text += TEXT("   E : reprendre une bûche");
	}
	else
	{
		Text += TEXT("   E : charger un gibier tout proche");
	}
	return Text;
}
