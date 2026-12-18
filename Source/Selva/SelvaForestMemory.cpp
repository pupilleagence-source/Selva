// Selva - mémoire de la forêt (lot 5). Voir SelvaForestMemory.h.

#include "SelvaForestMemory.h"

#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Kismet/GameplayStatics.h"
#include "Selva.h"

const TCHAR* USelvaForestMemory::SlotName = TEXT("SelvaForestMemory");

USelvaForestMemory* USelvaForestMemory::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	UGameInstance* GI = World ? World->GetGameInstance() : nullptr;
	return GI ? GI->GetSubsystem<USelvaForestMemory>() : nullptr;
}

void USelvaForestMemory::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Counters.Init(0.f, int32(ESelvaForestTactic::Count));
	SinceSeen.Init(0.f, int32(ESelvaForestTactic::Count));
	Load();
	// Baisse lente, comptée en temps de jeu (vérifiée toutes les 10 s).
	TickHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &USelvaForestMemory::TickDecay), 10.f);
}

void USelvaForestMemory::Deinitialize()
{
	FTSTicker::GetCoreTicker().RemoveTicker(TickHandle);
	Super::Deinitialize();
}

const TCHAR* USelvaForestMemory::TacticName(ESelvaForestTactic T)
{
	switch (T)
	{
	case ESelvaForestTactic::Fire: return TEXT("feu");
	case ESelvaForestTactic::Traps: return TEXT("pièges");
	case ESelvaForestTactic::Ranged: return TEXT("tir");
	case ESelvaForestTactic::HighGround: return TEXT("hauteur");
	case ESelvaForestTactic::Base: return TEXT("base");
	case ESelvaForestTactic::Voice: return TEXT("voix");
	default: return TEXT("?");
	}
}

bool USelvaForestMemory::ParseTactic(const FString& Name, ESelvaForestTactic& Out)
{
	static const TCHAR* Ascii[] = { TEXT("feu"), TEXT("pieges"), TEXT("tir"), TEXT("hauteur"), TEXT("base"), TEXT("voix") };
	static const TCHAR* English[] = { TEXT("fire"), TEXT("traps"), TEXT("ranged"), TEXT("high"), TEXT("base"), TEXT("voice") };
	for (int32 i = 0; i < int32(ESelvaForestTactic::Count); ++i)
	{
		if (Name == Ascii[i] || Name == English[i] || Name == TacticName(ESelvaForestTactic(i)))
		{
			Out = ESelvaForestTactic(i);
			return true;
		}
	}
	return false;
}

int32 USelvaForestMemory::LevelFor(float Counter)
{
	int32 Level = 0;
	for (const float T : Thresholds)
	{
		Level += Counter >= T ? 1 : 0;
	}
	return Level;
}

int32 USelvaForestMemory::GetResponseLevel(ESelvaForestTactic Tactic) const
{
	return LevelFor(GetCounter(Tactic));
}

float USelvaForestMemory::GetCounter(ESelvaForestTactic Tactic) const
{
	return Counters.IsValidIndex(int32(Tactic)) ? Counters[int32(Tactic)] : 0.f;
}

bool USelvaForestMemory::RecordWitnessed(ESelvaForestTactic Tactic, const AActor* Witness, const FVector& Where, const FString& Key, float Amount)
{
	const int32 Index = int32(Tactic);
	if (!Witness || !Counters.IsValidIndex(Index) || Amount <= 0.f)
	{
		return false; // pas de témoin : la forêt n'apprend rien
	}
	if (IsInSmoke(Where) || IsInSmoke(Witness->GetActorLocation()))
	{
		const double Now = FPlatformTime::Seconds();
		if (Now - LastSmokeLog > 5.0)
		{
			LastSmokeLog = Now;
			UE_LOG(LogSelva, Log, TEXT("[Mémoire] %s vu par %s, mais dans la fumée : rien appris"), TacticName(Tactic), *Witness->GetName());
		}
		return false;
	}
	if (!Key.IsEmpty())
	{
		const FString FullKey = FString::Printf(TEXT("%s:%s"), TacticName(Tactic), *Key);
		if (CountedKeys.Contains(FullKey))
		{
			SinceSeen[Index] = 0.f; // déjà compté, mais la tactique est toujours utilisée
			return false;
		}
		CountedKeys.Add(FullKey);
	}
	const int32 Before = LevelFor(Counters[Index]);
	Counters[Index] += Amount;
	SinceSeen[Index] = 0.f;
	const int32 After = LevelFor(Counters[Index]);
	UE_LOG(LogSelva, Log, TEXT("[Mémoire] %s vu par %s : compteur %.0f, réponse %d"), TacticName(Tactic), *Witness->GetName(), Counters[Index], After);
	if (After > Before)
	{
		UE_LOG(LogSelva, Log, TEXT("[Mémoire] La forêt a appris : %s, réponse %d débloquée"), TacticName(Tactic), After);
	}
	Save();
	return true;
}

void USelvaForestMemory::AddSmokeZone(const FVector& Center, float Radius, float Duration)
{
	Smokes.Add({ Center, Radius, Duration > 0.f ? FPlatformTime::Seconds() + Duration : 0.0 });
}

bool USelvaForestMemory::IsInSmoke(const FVector& Point) const
{
	const double Now = FPlatformTime::Seconds();
	for (const FSmoke& S : Smokes)
	{
		if ((S.ExpireTime == 0.0 || Now < S.ExpireTime) && FVector::DistSquared(S.Center, Point) <= FMath::Square(S.Radius))
		{
			return true;
		}
	}
	// Fumées posées dans le décor : tout acteur marqué « SelvaSmoke » (sa boîte englobante).
	if (const UWorld* World = GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr)
	{
		for (TActorIterator<AActor> It(const_cast<UWorld*>(World)); It; ++It)
		{
			if (It->ActorHasTag(TEXT("SelvaSmoke")) && It->GetComponentsBoundingBox(true).ExpandBy(50.f).IsInside(Point))
			{
				return true;
			}
		}
	}
	return false;
}

TArray<int32> USelvaForestMemory::GetLevelsSnapshot() const
{
	TArray<int32> Levels;
	for (const float C : Counters)
	{
		Levels.Add(LevelFor(C));
	}
	return Levels;
}

void USelvaForestMemory::OnGameLoaded(const TArray<int32>& SavedLevels)
{
	// Recharger n'efface rien, mais ne fait gagner au plus qu'une réponse par rapport à la partie chargée.
	for (int32 i = 0; i < Counters.Num() && i < SavedLevels.Num(); ++i)
	{
		const int32 Allowed = FMath::Clamp(SavedLevels[i] + 1, 0, 3);
		if (LevelFor(Counters[i]) > Allowed)
		{
			Counters[i] = Thresholds[Allowed - 1];
			UE_LOG(LogSelva, Log, TEXT("[Mémoire] Partie rechargée : %s ramené à la réponse %d"), TacticNameFor(i), Allowed);
		}
	}
	Save();
}

bool USelvaForestMemory::TickDecay(float DeltaTime)
{
	// Le temps ne compte qu'en jeu, sur l'hôte.
	const UWorld* World = GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr;
	if (!World || !World->HasBegunPlay() || World->GetNetMode() == NM_Client || World->IsPaused())
	{
		return true;
	}
	bool bChanged = false;
	for (int32 i = 0; i < Counters.Num(); ++i)
	{
		if (Counters[i] <= 0.f)
		{
			continue;
		}
		const float Before = SinceSeen[i];
		SinceSeen[i] += DeltaTime;
		// Une baisse d'un point à chaque tranche franchie après le délai de grâce.
		const int32 StepsBefore = FMath::FloorToInt(FMath::Max(0.f, Before - DecayGrace) / DecayInterval);
		const int32 StepsAfter = FMath::FloorToInt(FMath::Max(0.f, SinceSeen[i] - DecayGrace) / DecayInterval);
		if (StepsAfter > StepsBefore && SinceSeen[i] > DecayGrace)
		{
			Counters[i] = FMath::Max(0.f, Counters[i] - float(StepsAfter - StepsBefore));
			UE_LOG(LogSelva, Log, TEXT("[Mémoire] %s oublié peu à peu : compteur %.0f, réponse %d"), TacticNameFor(i), Counters[i], LevelFor(Counters[i]));
			bChanged = true;
		}
	}
	if (bChanged)
	{
		Save();
	}
	return true;
}

void USelvaForestMemory::Load()
{
	if (!UGameplayStatics::DoesSaveGameExist(SlotName, 0))
	{
		return;
	}
	const USelvaForestMemorySave* Data = Cast<USelvaForestMemorySave>(UGameplayStatics::LoadGameFromSlot(SlotName, 0));
	if (!Data)
	{
		return;
	}
	for (int32 i = 0; i < Counters.Num(); ++i)
	{
		Counters[i] = Data->Counters.IsValidIndex(i) ? Data->Counters[i] : 0.f;
		SinceSeen[i] = Data->SinceSeen.IsValidIndex(i) ? Data->SinceSeen[i] : 0.f;
	}
	CountedKeys = TSet<FString>(Data->CountedKeys);
	LogState();
}

void USelvaForestMemory::Save() const
{
	USelvaForestMemorySave* Data = Cast<USelvaForestMemorySave>(UGameplayStatics::CreateSaveGameObject(USelvaForestMemorySave::StaticClass()));
	if (!Data)
	{
		return;
	}
	Data->Counters = Counters;
	Data->SinceSeen = SinceSeen;
	Data->CountedKeys = CountedKeys.Array();
	// Garde les 500 derniers usages comptés au plus.
	if (Data->CountedKeys.Num() > 500)
	{
		Data->CountedKeys.RemoveAt(0, Data->CountedKeys.Num() - 500);
	}
	UGameplayStatics::SaveGameToSlot(Data, SlotName, 0);
}

void USelvaForestMemory::Reset()
{
	for (int32 i = 0; i < Counters.Num(); ++i)
	{
		Counters[i] = 0.f;
		SinceSeen[i] = 0.f;
	}
	CountedKeys.Reset();
	Save();
	UE_LOG(LogSelva, Log, TEXT("[Mémoire] Mémoire de la forêt effacée"));
}

void USelvaForestMemory::SetCounter(ESelvaForestTactic Tactic, float Value)
{
	if (Counters.IsValidIndex(int32(Tactic)))
	{
		Counters[int32(Tactic)] = FMath::Max(0.f, Value);
		SinceSeen[int32(Tactic)] = 0.f;
		Save();
		LogState();
	}
}

void USelvaForestMemory::LogState() const
{
	FString Text;
	for (int32 i = 0; i < Counters.Num(); ++i)
	{
		Text += FString::Printf(TEXT("%s%s %.0f (r%d)"), i ? TEXT(", ") : TEXT(""), TacticNameFor(i), Counters[i], LevelFor(Counters[i]));
	}
	UE_LOG(LogSelva, Log, TEXT("[Mémoire] %s"), *Text);
}
