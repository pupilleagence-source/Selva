// Selva - mannequin d'entraînement (voir l'en-tête).

#include "SelvaTrainingDummy.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/DamageEvents.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Net/UnrealNetwork.h"
#include "TimerManager.h"
#include "UObject/ConstructorHelpers.h"
#include "Selva.h"
#include "SelvaShapes.h"

ASelvaTrainingDummy::ASelvaTrainingDummy()
{
	bReplicates = true;
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false; // seulement pendant le vacillement
	Tags.Add(TEXT("SelvaCible"));
	SetCanBeDamaged(true);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cylinder(SelvaShapes::CylinderPath);
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Sphere(SelvaShapes::SpherePath);

	// Racine au pied du poteau ; le sac et la tête vacillent autour du pied.
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	Post = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Post"));
	Post->SetupAttachment(RootComponent);
	Post->SetStaticMesh(Cylinder.Object);
	Post->SetRelativeLocation(FVector(0.f, 0.f, 85.f));
	Post->SetRelativeScale3D(FVector(0.08f, 0.08f, 1.7f));
	Post->SetCollisionProfileName(TEXT("BlockAll"));

	Body = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Body"));
	Body->SetupAttachment(RootComponent);
	Body->SetStaticMesh(Cylinder.Object);
	Body->SetRelativeLocation(FVector(0.f, 0.f, BodyHeight));
	Body->SetRelativeScale3D(FVector(0.45f, 0.35f, 0.75f));
	Body->SetCollisionProfileName(TEXT("BlockAll"));

	Head = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Head"));
	Head->SetupAttachment(RootComponent);
	Head->SetStaticMesh(Sphere.Object);
	Head->SetRelativeLocation(FVector(0.f, 0.f, HeadHeight));
	Head->SetRelativeScale3D(FVector(0.3f));
	Head->SetCollisionProfileName(TEXT("BlockAll"));
}

void ASelvaTrainingDummy::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ASelvaTrainingDummy, Hits);
	DOREPLIFETIME(ASelvaTrainingDummy, Health);
	DOREPLIFETIME(ASelvaTrainingDummy, TotalDamage);
	DOREPLIFETIME(ASelvaTrainingDummy, LastHitDirection);
}

void ASelvaTrainingDummy::BeginPlay()
{
	Super::BeginPlay();
	if (HasAuthority())
	{
		Health = MaxHealth;
	}
	SelvaShapes::ApplyColor(Post, FLinearColor(0.35f, 0.24f, 0.13f));
	SelvaShapes::ApplyColor(Body, FLinearColor(0.75f, 0.63f, 0.35f));
	SelvaShapes::ApplyColor(Head, FLinearColor(0.7f, 0.58f, 0.32f));
}

float ASelvaTrainingDummy::TakeDamage(float DamageAmount, const FDamageEvent& DamageEvent, AController* EventInstigator, AActor* DamageCauser)
{
	const float Amount = Super::TakeDamage(DamageAmount, DamageEvent, EventInstigator, DamageCauser);
	if (!HasAuthority() || Amount <= 0.f || IsDown())
	{
		return 0.f;
	}
	// Tête : dégâts doublés, comme le ferait une créature.
	float Applied = Amount;
	FName Part = TEXT("corps");
	if (DamageEvent.IsOfType(FPointDamageEvent::ClassID))
	{
		const FPointDamageEvent& Point = static_cast<const FPointDamageEvent&>(DamageEvent);
		if (Point.HitInfo.GetComponent() == Head)
		{
			Applied *= 2.f;
			Part = TEXT("tête");
		}
		LastHitDirection = Point.ShotDirection.GetSafeNormal2D();
	}
	else if (DamageCauser)
	{
		LastHitDirection = (GetActorLocation() - DamageCauser->GetActorLocation()).GetSafeNormal2D();
	}
	Health = FMath::Max(0.f, Health - Applied);
	TotalDamage += Applied;
	++Hits;
	UE_LOG(LogSelva, Log, TEXT("[Combat] Mannequin : -%.0f (%s) par %s, reste %.0f / %.0f, %d coups"),
		Applied, *Part.ToString(), *GetNameSafe(DamageCauser), Health, MaxHealth, Hits);
	if (IsDown())
	{
		GetWorldTimerManager().SetTimer(RespawnTimer, FTimerDelegate::CreateWeakLambda(this, [this]() { Health = MaxHealth; ForceNetUpdate(); OnRep_Hits(); }), RespawnDelay, false);
	}
	ForceNetUpdate();
	OnRep_Hits();
	return Applied;
}

void ASelvaTrainingDummy::ResetDummy()
{
	GetWorldTimerManager().ClearTimer(RespawnTimer);
	Health = MaxHealth;
	TotalDamage = 0.f;
	Hits = 0;
	ForceNetUpdate();
}

void ASelvaTrainingDummy::OnRep_Hits()
{
	WobbleTime = 0.f;
	SetActorTickEnabled(true);
}

void ASelvaTrainingDummy::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	// Couché quand il est à terre, sinon vacillement amorti dans le sens du coup.
	const FVector Axis = FVector::CrossProduct(FVector::UpVector, LastHitDirection.IsNearlyZero() ? FVector::ForwardVector : FVector(LastHitDirection)).GetSafeNormal();
	float Angle = 0.f;
	if (IsDown())
	{
		Angle = 80.f;
	}
	else if (WobbleTime >= 0.f)
	{
		WobbleTime += DeltaSeconds;
		Angle = 18.f * FMath::Exp(-WobbleTime * 4.f) * FMath::Sin(WobbleTime * 18.f);
		if (WobbleTime > 1.5f)
		{
			WobbleTime = -1.f;
			Angle = 0.f;
			SetActorTickEnabled(false);
		}
	}
	const FQuat Tilt(GetActorQuat().UnrotateVector(Axis), FMath::DegreesToRadians(Angle));
	Post->SetRelativeLocationAndRotation(Tilt.RotateVector(FVector(0.f, 0.f, 85.f)), Tilt);
	Body->SetRelativeLocationAndRotation(Tilt.RotateVector(FVector(0.f, 0.f, BodyHeight)), Tilt);
	Head->SetRelativeLocationAndRotation(Tilt.RotateVector(FVector(0.f, 0.f, HeadHeight)), Tilt);
}
