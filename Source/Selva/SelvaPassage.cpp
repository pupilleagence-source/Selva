#include "SelvaPassage.h"

#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/TextRenderComponent.h"
#include "GameFramework/Character.h"
#include "GameFramework/Controller.h"
#include "Selva.h"

ASelvaPassage::ASelvaPassage()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = false; // chaque côté a sa copie (acteur de la carte) ; seul le serveur déplace les joueurs

	Zone = CreateDefaultSubobject<UBoxComponent>(TEXT("Zone"));
	RootComponent = Zone;
	Zone->SetBoxExtent(FVector(HalfDepth, HalfWidth, HalfHeight));
	Zone->SetCollisionProfileName(TEXT("Trigger"));
	Zone->SetGenerateOverlapEvents(true);

	Label = CreateDefaultSubobject<UTextRenderComponent>(TEXT("Label"));
	Label->SetupAttachment(Zone);
	Label->SetHorizontalAlignment(EHTA_Center);
	Label->SetWorldSize(22.f);
	Label->SetTextRenderColor(FColor(220, 220, 220));
	Label->SetHiddenInGame(true);
}

void ASelvaPassage::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	Zone->SetBoxExtent(FVector(HalfDepth, HalfWidth, HalfHeight));
	Label->SetRelativeLocation(FVector(HalfDepth + 2.f, 0.f, HalfHeight + 30.f));
	Label->SetText(FText::FromString(LabelText));
	Label->SetHiddenInGame(LabelText.IsEmpty());
}

void ASelvaPassage::BeginPlay()
{
	Super::BeginPlay();
	if (HasAuthority())
	{
		Zone->OnComponentBeginOverlap.AddDynamic(this, &ASelvaPassage::OnZoneBegin);
	}
}

void ASelvaPassage::OnZoneBegin(UPrimitiveComponent* OverlappedComp, AActor* Other, UPrimitiveComponent* OtherComp,
	int32 BodyIndex, bool bFromSweep, const FHitResult& Sweep)
{
	ACharacter* C = Cast<ACharacter>(Other);
	if (!C || !C->IsPlayerControlled() || OtherComp != C->GetCapsuleComponent())
	{
		return;
	}
	const double Now = GetWorld()->GetTimeSeconds();
	if (const double* Last = LastUse.Find(C); Last && Now - *Last < 1.5)
	{
		return;
	}
	LastUse.Add(C, Now);
	const float Half = C->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	const FVector Dest(TargetX, TargetY, TargetZ + Half + 2.f);
	const FRotator Rot(0.f, TargetYaw, 0.f);
	if (C->TeleportTo(Dest, Rot, false, true))
	{
		if (AController* PC = C->GetController())
		{
			PC->ClientSetRotation(Rot);
		}
		UE_LOG(LogSelva, Log, TEXT("[Passage] %s -> (%.0f, %.0f, %.0f)"), *GetName(), Dest.X, Dest.Y, Dest.Z);
	}
}
