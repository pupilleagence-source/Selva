// Selva - menu d'ordres aux compagnons IA (voir l'en-tête).

#include "SelvaCompanionCommandComponent.h"

#include "CanvasItem.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "EngineUtils.h"
#include "GameFramework/HUD.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"
#include "Selva.h"
#include "SelvaBuildSite.h"
#include "SelvaCharacter.h"
#include "SelvaCompanionSubsystem.h"
#include "SelvaPlayerState.h"
#include "SelvaSurvivalComponent.h"

namespace
{
	const ASelvaPlayerState* CompanionState(const APawn* Pawn)
	{
		const ASelvaPlayerState* PS = Pawn ? Pawn->GetPlayerState<ASelvaPlayerState>() : nullptr;
		return PS && PS->IsCompanion() ? PS : nullptr;
	}

	/** Ligne du menu pour une touche (1 à 7, AZERTY sans Maj, pavé numérique) ; INDEX_NONE sinon. */
	int32 RowForKey(const FKey& Key)
	{
		static const FKey Digits[] = { EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four, EKeys::Five, EKeys::Six, EKeys::Seven };
		static const FKey Azerty[] = { EKeys::Ampersand, EKeys::E_AccentAigu, EKeys::Quote, EKeys::Apostrophe, EKeys::LeftParantheses, EKeys::Hyphen, EKeys::E_AccentGrave };
		static const FKey Pad[] = { EKeys::NumPadOne, EKeys::NumPadTwo, EKeys::NumPadThree, EKeys::NumPadFour, EKeys::NumPadFive, EKeys::NumPadSix, EKeys::NumPadSeven };
		for (int32 Index = 0; Index < 7; ++Index)
		{
			if (Key == Digits[Index] || Key == Azerty[Index] || Key == Pad[Index])
			{
				return Index;
			}
		}
		return INDEX_NONE;
	}
}

USelvaCompanionCommandComponent::USelvaCompanionCommandComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true); // pour Server_GiveOrder
}

// ---------------------------------------------------------------------------------------
// Joueur local
// ---------------------------------------------------------------------------------------

void USelvaCompanionCommandComponent::GatherCompanions(TArray<ASelvaCharacter*>& Out) const
{
	Out.Reset();
	const APlayerController* PC = Cast<APlayerController>(GetOwner());
	const APawn* Me = PC ? PC->GetPawn() : nullptr;
	if (!Me)
	{
		return;
	}
	for (TActorIterator<ASelvaCharacter> It(GetWorld()); It; ++It)
	{
		const ASelvaPlayerState* PS = CompanionState(*It);
		if (*It != Me && PS && It->GetSurvival() && !It->GetSurvival()->IsDead())
		{
			Out.Add(*It);
		}
	}
	const FVector MyLoc = Me->GetActorLocation();
	Out.Sort([MyLoc](const ASelvaCharacter& A, const ASelvaCharacter& B)
	{
		return FVector::DistSquared(A.GetActorLocation(), MyLoc) < FVector::DistSquared(B.GetActorLocation(), MyLoc);
	});
}

bool USelvaCompanionCommandComponent::TraceAim(FVector& OutPoint, AActor*& OutActor) const
{
	const APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (!PC || !PC->GetPawn())
	{
		return false;
	}
	FVector ViewLoc;
	FRotator ViewRot;
	PC->GetPlayerViewPoint(ViewLoc, ViewRot);
	FHitResult Hit;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(SelvaCompanionAim), false, PC->GetPawn());
	if (GetWorld()->LineTraceSingleByChannel(Hit, ViewLoc, ViewLoc + ViewRot.Vector() * 5000.f, ECC_Visibility, Params))
	{
		OutPoint = Hit.ImpactPoint;
		OutActor = Hit.GetActor();
		return true;
	}
	OutPoint = FVector::ZeroVector;
	OutActor = nullptr;
	return false;
}

ASelvaCharacter* USelvaCompanionCommandComponent::FindAimedCompanion() const
{
	const APlayerController* PC = Cast<APlayerController>(GetOwner());
	FVector Point;
	AActor* Actor = nullptr;
	TraceAim(Point, Actor);
	if (ASelvaCharacter* Direct = Cast<ASelvaCharacter>(Actor); Direct && CompanionState(Direct))
	{
		return Direct;
	}
	// Sinon le compagnon le plus près de l'axe du regard (cône de 10°, 40 m).
	FVector ViewLoc;
	FRotator ViewRot;
	PC->GetPlayerViewPoint(ViewLoc, ViewRot);
	TArray<ASelvaCharacter*> All;
	GatherCompanions(All);
	ASelvaCharacter* Best = nullptr;
	float BestDot = FMath::Cos(FMath::DegreesToRadians(10.f));
	for (ASelvaCharacter* Candidate : All)
	{
		const FVector To = Candidate->GetActorLocation() - ViewLoc;
		const float Dot = FVector::DotProduct(To.GetSafeNormal(), ViewRot.Vector());
		if (To.Size() < 4000.f && Dot > BestDot)
		{
			BestDot = Dot;
			Best = Candidate;
		}
	}
	return Best ? Best : (All.IsEmpty() ? nullptr : All[0]);
}

ASelvaCharacter* USelvaCompanionCommandComponent::GetSelected() const
{
	ASelvaCharacter* Character = Selected.Get();
	return Character && CompanionState(Character) ? Character : nullptr;
}

void USelvaCompanionCommandComponent::OpenMenu()
{
	TArray<ASelvaCharacter*> All;
	GatherCompanions(All);
	if (All.IsEmpty())
	{
		if (ASelvaCharacter* Me = Cast<ASelvaCharacter>(Cast<APlayerController>(GetOwner())->GetPawn()))
		{
			Me->Client_ShowNotice(TEXT("Aucun compagnon dans l'équipe"));
		}
		return;
	}
	Selected = FindAimedCompanion();
	bMenuOpen = true;
}

void USelvaCompanionCommandComponent::CloseMenu()
{
	bMenuOpen = false;
}

bool USelvaCompanionCommandComponent::HandleKey(const FKey& Key)
{
	const APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (!PC || !PC->IsLocalController() || !PC->GetPawn())
	{
		bMenuOpen = false;
		return false;
	}
	if (!bMenuOpen)
	{
		if (Key == EKeys::O)
		{
			OpenMenu();
			return true;
		}
		return false;
	}
	if (Key == EKeys::O || Key == EKeys::Escape)
	{
		CloseMenu();
		return true;
	}
	if (Key == EKeys::N || Key == EKeys::MouseScrollDown || Key == EKeys::MouseScrollUp)
	{
		// Compagnon suivant, puis « Tous », puis le premier.
		TArray<ASelvaCharacter*> All;
		GatherCompanions(All);
		const int32 Current = All.IndexOfByKey(GetSelected());
		const int32 Step = Key == EKeys::MouseScrollUp ? -1 : 1;
		const int32 Count = All.Num() + 1; // dernière place : Tous
		const int32 Next = ((Current == INDEX_NONE ? All.Num() : Current) + Step + Count) % Count;
		Selected = All.IsValidIndex(Next) ? All[Next] : nullptr;
		return true;
	}
	if (const int32 Row = RowForKey(Key); Row != INDEX_NONE)
	{
		ChooseOrder(Row);
		return true;
	}
	// Les autres touches (déplacement, souris) passent : on peut marcher menu ouvert.
	return false;
}

void USelvaCompanionCommandComponent::ChooseOrder(int32 Index)
{
	if (Index < 0 || Index >= static_cast<int32>(ESelvaCompanionOrder::Count))
	{
		return;
	}
	const ESelvaCompanionOrder Order = static_cast<ESelvaCompanionOrder>(Index);
	FVector Point = FVector::ZeroVector;
	AActor* Aimed = nullptr;
	TraceAim(Point, Aimed);
	AActor* Target = nullptr;
	if (Order == ESelvaCompanionOrder::Build)
	{
		Target = Cast<ASelvaBuildSite>(Aimed); // plan visé ; sinon le serveur prend le plus proche
	}
	if (Order != ESelvaCompanionOrder::MoveTo && Order != ESelvaCompanionOrder::Gather)
	{
		Point = FVector::ZeroVector;
	}
	Server_GiveOrder(GetSelected(), static_cast<uint8>(Order), Point, Target);
	bMenuOpen = false;
}

// ---------------------------------------------------------------------------------------
// Serveur
// ---------------------------------------------------------------------------------------

void USelvaCompanionCommandComponent::Server_GiveOrder_Implementation(ASelvaCharacter* Companion, uint8 Order, FVector_NetQuantize Point, AActor* Target)
{
	APlayerController* PC = Cast<APlayerController>(GetOwner());
	USelvaCompanionSubsystem* Subsystem = USelvaCompanionSubsystem::Get(this);
	if (!PC || !Subsystem)
	{
		return;
	}
	FString Message;
	const bool bOk = Subsystem->IssueOrder(PC, Companion, Order, Point, Target, Message);
	if (ASelvaCharacter* Me = Cast<ASelvaCharacter>(PC->GetPawn()))
	{
		Me->Client_ShowNotice(bOk ? Message : TEXT("Ordre refusé : ") + Message);
	}
}

// ---------------------------------------------------------------------------------------
// Dessin
// ---------------------------------------------------------------------------------------

void USelvaCompanionCommandComponent::DrawOverlay(AHUD* HUD, UCanvas* Canvas, float UIScale) const
{
	const APlayerController* PC = Cast<APlayerController>(GetOwner());
	const APawn* Me = PC ? PC->GetPawn() : nullptr;
	if (!Canvas || !Me)
	{
		return;
	}
	UFont* Font = GEngine->GetMediumFont();
	auto Text = [&](const FString& String, float X, float Y, const FLinearColor& Color, float Scale, bool bCentered = false)
	{
		FCanvasTextItem Item(FVector2D(X, Y), FText::FromString(String), Font, Color);
		Item.Scale = FVector2D(Scale, Scale);
		Item.bCentreX = bCentered;
		Item.EnableShadow(FLinearColor(0.f, 0.f, 0.f, 0.8f));
		Canvas->DrawItem(Item);
	};

	// Noms au-dessus des compagnons (40 m), avec l'ordre et ce qu'ils font.
	TArray<ASelvaCharacter*> All;
	GatherCompanions(All);
	const ASelvaCharacter* Chosen = GetSelected();
	for (const ASelvaCharacter* Companion : All)
	{
		if (FVector::Dist(Companion->GetActorLocation(), Me->GetActorLocation()) > 4000.f)
		{
			continue;
		}
		const FVector Screen = Canvas->Project(Companion->GetActorLocation() + FVector(0.f, 0.f, 115.f));
		if (Screen.Z <= 0.f || Screen.X < 0.f || Screen.X > Canvas->ClipX || Screen.Y < 0.f || Screen.Y > Canvas->ClipY)
		{
			continue;
		}
		const ASelvaPlayerState* PS = CompanionState(Companion);
		const bool bHighlight = bMenuOpen && (Chosen == Companion || !Chosen);
		const FLinearColor Color = bHighlight ? FLinearColor(1.f, 0.85f, 0.3f) : PS->GetCharacterColor(); // couleur du personnage (carte, HUD)
		Text(PS->GetSurvivorId().ToString(), Screen.X, Screen.Y - 22.f * UIScale, Color, UIScale * 0.7f, true);
		Text(FString::Printf(TEXT("%s · %s"), *SelvaCompanions::OrderName(static_cast<ESelvaCompanionOrder>(PS->CompanionOrder)),
			*SelvaCompanions::ActivityName(static_cast<ESelvaCompanionActivity>(PS->CompanionActivity))),
			Screen.X, Screen.Y - 4.f * UIScale, FLinearColor(0.85f, 0.85f, 0.85f, 0.85f), UIScale * 0.5f, true);
	}

	if (!bMenuOpen)
	{
		return;
	}
	// Menu d'ordres : carnet sur la gauche, le jeu reste visible.
	const float Pad = 14.f * UIScale;
	const float RowH = 26.f * UIScale;
	const float PanelW = 330.f * UIScale;
	const float PanelH = Pad * 2.f + 40.f * UIScale + 7 * RowH + 34.f * UIScale;
	const float X = 40.f * UIScale;
	const float Y = (Canvas->ClipY - PanelH) * 0.5f;
	FCanvasTileItem Back(FVector2D(X, Y), FVector2D(PanelW, PanelH), FLinearColor(0.08f, 0.06f, 0.04f, 0.78f));
	Back.BlendMode = SE_BLEND_Translucent;
	Canvas->DrawItem(Back);
	FString Title = TEXT("Ordres : tous les compagnons");
	if (Chosen)
	{
		const ASelvaPlayerState* PS = CompanionState(Chosen);
		const USelvaSurvivorProfile* Profile = USelvaSurvivorProfile::GetBuiltIn(PS->GetSurvivorId());
		Title = FString::Printf(TEXT("Ordres : %s%s"), *PS->GetSurvivorId().ToString(), Profile ? *(TEXT(" (") + Profile->Role.ToString() + TEXT(")")) : TEXT(""));
	}
	Text(Title, X + Pad, Y + Pad, FLinearColor(1.f, 0.85f, 0.3f), UIScale * 0.75f);
	const uint8 Current = Chosen ? CompanionState(Chosen)->CompanionOrder : 255;
	static const TCHAR* Hints[] = { TEXT(""), TEXT(""), TEXT("au point visé"), TEXT("autour du point visé"), TEXT("plan visé ou le plus proche"), TEXT(""), TEXT("aide au plan, suit sinon") };
	for (int32 Index = 0; Index < 7; ++Index)
	{
		const float RowY = Y + Pad + 40.f * UIScale + Index * RowH;
		const bool bCurrent = Current == Index;
		Text(FString::Printf(TEXT("%d  %s"), Index + 1, *SelvaCompanions::OrderName(static_cast<ESelvaCompanionOrder>(Index))),
			X + Pad, RowY, bCurrent ? FLinearColor(0.5f, 1.f, 0.5f) : FLinearColor(0.92f, 0.9f, 0.85f), UIScale * 0.65f);
		if (Hints[Index][0])
		{
			Text(Hints[Index], X + Pad + 175.f * UIScale, RowY + 3.f * UIScale, FLinearColor(0.6f, 0.58f, 0.52f), UIScale * 0.48f);
		}
	}
	Text(TEXT("N ou molette : compagnon suivant / tous     O : fermer"), X + Pad, Y + PanelH - 26.f * UIScale, FLinearColor(0.6f, 0.58f, 0.52f), UIScale * 0.5f);
}
