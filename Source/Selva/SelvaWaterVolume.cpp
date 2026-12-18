#include "SelvaWaterVolume.h"
#include "SelvaWater.h"

#include "Components/BoxComponent.h"
#include "Components/PostProcessComponent.h"
#include "EngineUtils.h"
#include "SelvaCharacter.h"
#include "SelvaLog.h"
#include "SelvaSurvivalComponent.h"

ASelvaWaterVolume::ASelvaWaterVolume()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickInterval = 0.1f;

	Zone = CreateDefaultSubobject<UBoxComponent>(TEXT("Zone"));
	Zone->SetBoxExtent(HalfSize);
	Zone->SetCollisionProfileName(TEXT("Trigger"));
	Zone->SetCanEverAffectNavigation(false);
	Zone->ShapeColor = FColor(40, 140, 200);
	USceneComponent* OldRoot = RootComponent;
	RootComponent = Zone;
	if (OldRoot)
	{
		OldRoot->SetupAttachment(Zone);
	}

	// Le post-traitement ne vaut qu'à l'intérieur de la boîte parente (caméra sous la surface).
	Underwater = CreateDefaultSubobject<UPostProcessComponent>(TEXT("Underwater"));
	Underwater->SetupAttachment(Zone);
	Underwater->bUnbound = false;
	Underwater->BlendRadius = 5.f;
	Underwater->Priority = 10.f;

	bWaterVolume = true;
	FluidFriction = 0.4f;
	Priority = 4;
	bPhysicsOnContact = false;
	ApplyUnderwaterLook();
}

void ASelvaWaterVolume::ApplyUnderwaterLook()
{
	FPostProcessSettings& S = Underwater->Settings;
	S.bOverride_ColorGain = true;
	S.ColorGain = FVector4(UnderwaterTint.R, UnderwaterTint.G, UnderwaterTint.B, 1.f);
	S.bOverride_ColorSaturation = true;
	S.ColorSaturation = FVector4(0.7f, 0.7f, 0.7f, 1.f);
	S.bOverride_ColorContrast = true;
	S.ColorContrast = FVector4(0.8f, 0.8f, 0.8f, 1.f);
	S.bOverride_VignetteIntensity = true;
	S.VignetteIntensity = 0.9f;
	S.bOverride_BloomIntensity = true;
	S.BloomIntensity = 1.6f;
}

void ASelvaWaterVolume::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	Zone->SetBoxExtent(HalfSize);
	ApplyUnderwaterLook();
}

float ASelvaWaterVolume::GetSurfaceZ() const
{
	return Zone->GetComponentLocation().Z + Zone->GetScaledBoxExtent().Z;
}

float ASelvaWaterVolume::GetBreathLeft(const APawn* Pawn) const
{
	const FDiver* D = Divers.Find(Pawn);
	return D ? FMath::Max(0.f, BreathSeconds - D->Underwater) : BreathSeconds;
}

float ASelvaWaterVolume::FindBreathLeft(const APawn* Pawn, float* OutBreathMax)
{
	if (!Pawn || !Pawn->GetWorld())
	{
		return -1.f;
	}
	for (TActorIterator<ASelvaWaterVolume> It(Pawn->GetWorld()); It; ++It)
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

ASelvaWaterVolume* ASelvaWaterVolume::FindWaterAt(const UWorld* World, const FVector& Point)
{
	if (!World)
	{
		return nullptr;
	}
	for (TActorIterator<ASelvaWaterVolume> It(World); It; ++It)
	{
		const FVector Local = It->Zone->GetComponentTransform().InverseTransformPosition(Point);
		const FVector Ext = It->Zone->GetUnscaledBoxExtent();
		if (FMath::Abs(Local.X) <= Ext.X && FMath::Abs(Local.Y) <= Ext.Y && FMath::Abs(Local.Z) <= Ext.Z)
		{
			return *It;
		}
	}
	return nullptr;
}

void ASelvaWaterVolume::Tick(float DeltaSeconds)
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
		// Avec la nage (USelvaBreathComponent : tête sous la surface, tuba, bouteilles, tuyau des Noyés), l'air se compte là-bas :
		// pas de deuxième apnée ici.
		if (Character->FindComponentByClass<USelvaBreathComponent>())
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
