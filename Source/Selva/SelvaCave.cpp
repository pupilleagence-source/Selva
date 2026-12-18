// Selva - grottes (voir l'en-tête).

#include "SelvaCave.h"

#include "Components/BoxComponent.h"
#include "Components/SphereComponent.h"
#include "GameFramework/Pawn.h"
#include "Selva.h"
#include "SelvaPlayerState.h"

namespace
{
	ASelvaPlayerState* PlayerStateOf(AActor* Actor)
	{
		const APawn* Pawn = Cast<APawn>(Actor);
		return Pawn && Pawn->HasAuthority() ? Pawn->GetPlayerState<ASelvaPlayerState>() : nullptr;
	}
}

ASelvaCaveZone::ASelvaCaveZone()
{
	Box = CreateDefaultSubobject<UBoxComponent>(TEXT("Box"));
	RootComponent = Box;
	Box->SetBoxExtent(FVector(1000.f, 1000.f, 400.f));
	Box->SetCollisionProfileName(TEXT("Trigger"));
	Box->ShapeColor = FColor(120, 80, 40);
}

void ASelvaCaveZone::NotifyActorBeginOverlap(AActor* OtherActor)
{
	Super::NotifyActorBeginOverlap(OtherActor);
	if (ASelvaPlayerState* PS = PlayerStateOf(OtherActor))
	{
		++PS->CaveZoneCount;
	}
}

void ASelvaCaveZone::NotifyActorEndOverlap(AActor* OtherActor)
{
	Super::NotifyActorEndOverlap(OtherActor);
	if (ASelvaPlayerState* PS = PlayerStateOf(OtherActor))
	{
		PS->CaveZoneCount = FMath::Max(0, PS->CaveZoneCount - 1);
	}
}

ASelvaCaveCheckpoint::ASelvaCaveCheckpoint()
{
	Sphere = CreateDefaultSubobject<USphereComponent>(TEXT("Sphere"));
	RootComponent = Sphere;
	Sphere->SetSphereRadius(250.f);
	Sphere->SetCollisionProfileName(TEXT("Trigger"));
	Sphere->ShapeColor = FColor(80, 200, 255);
}

void ASelvaCaveCheckpoint::NotifyActorBeginOverlap(AActor* OtherActor)
{
	Super::NotifyActorBeginOverlap(OtherActor);
	if (ASelvaPlayerState* PS = PlayerStateOf(OtherActor))
	{
		// Réapparition debout au centre, tournée comme le point de passage.
		PS->CaveCheckpoint = FTransform(FRotator(0.f, GetActorRotation().Yaw, 0.f), GetActorLocation() + FVector(0.f, 0.f, 100.f));
		PS->bHasCaveCheckpoint = true;
		UE_LOG(LogSelva, Log, TEXT("%s : point de passage %s"), *GetNameSafe(PS), *GetName());
	}
}
