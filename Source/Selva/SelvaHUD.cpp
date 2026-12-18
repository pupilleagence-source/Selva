// Selva - HUD en jeu : jauges, réticule et invites, notifications, vignette, boussole, écran de mort.

#include "SelvaHUD.h"
#include "SelvaSwimComponent.h"
#include "SelvaCaveExtras.h"

#include "SelvaWaterVolume.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "SelvaFoliageCut.h"
#include "SelvaClimbComponent.h"

#include "CanvasItem.h"
#include "Engine/Canvas.h"
#include "Engine/Texture2D.h"
#include "SelvaPlayerLightComponent.h"
#include "Engine/Engine.h"
#include "EngineUtils.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerController.h"
#include "SelvaAnimal.h"
#include "SelvaArrow.h"
#include "SelvaBuildCatalog.h"
#include "SelvaBuildSite.h"
#include "SelvaCampfireComponent.h"
#include "SelvaCharacter.h"
#include "SelvaCombatComponent.h"
#include "SelvaCraftingComponent.h"
#include "SelvaEquipmentComponent.h"
#include "SelvaGameState.h"
#include "SelvaGpsComponent.h"
#include "CanvasItem.h"
#include "CanvasTypes.h"
#include "Engine/CanvasRenderTarget2D.h"
#include "SelvaInventoryComponent.h"
#include "SelvaItemDefinition.h"
#include "SelvaItemPickup.h"
#include "SelvaMapData.h"
#include "SelvaMapSettings.h"
#include "SelvaPlayerController.h"
#include "SelvaCompanionCommandComponent.h"
#include "EngineUtils.h"
#include "SelvaPlayerState.h"
#include "SelvaStructureRecipe.h"
#include "SelvaStructureState.h"
#include "SelvaSkillsComponent.h"
#include "SelvaSurvivalComponent.h"
#include "SelvaDownedComponent.h"
#include "SelvaTree.h"
#include "SelvaUIDraw.h"
#include "SelvaWater.h"

using namespace SelvaUI;

// Palette de l'interface (valeurs d'écran).
namespace SelvaColors
{
	static const FLinearColor Text = Hex(TEXT("#ede6d6"));
	static const FLinearColor Muted = Hex(TEXT("#a59d8a"));
	static const FLinearColor Dim = Hex(TEXT("#6f6a5e"));
	static const FLinearColor PanelBg = Hex(TEXT("#12150f"), 0.86f);
	static const FLinearColor PanelLine = Hex(TEXT("#46503b"));
	static const FLinearColor Accent = Hex(TEXT("#d9a441"));
	static const FLinearColor Good = Hex(TEXT("#8fcb6b"));
	static const FLinearColor Bad = Hex(TEXT("#e0614f"));
	static const FLinearColor Warn = Hex(TEXT("#e8a33d"));
	static const FLinearColor Stats[6] = {
		Hex(TEXT("#d9534a")), // vie
		Hex(TEXT("#d98b3a")), // faim
		Hex(TEXT("#4fa3d9")), // soif
		Hex(TEXT("#e5d36a")), // endurance
		Hex(TEXT("#c8bfa8")), // charge
		Hex(TEXT("#9b8fe0")), // sommeil
	};
}

void ASelvaHUD::BeginPlay()
{
	Super::BeginPlay();
	VignetteTexture = MakeRadialTexture(/*bInverted*/ true);
	GlowTexture = MakeRadialTexture(/*bInverted*/ false);
}

// ---------------------------------------------------------------------------------------
// Briques communes
// ---------------------------------------------------------------------------------------

void ASelvaHUD::AddHit(const FVector2D& Pos, const FVector2D& Size, ESelvaUIHit Type, int32 Index)
{
	FSelvaUIHit Hit;
	Hit.Type = Type;
	Hit.Index = Index;
	UIHitAreas.Add(TPair<FBox2D, FSelvaUIHit>(FBox2D(Pos, Pos + Size), Hit));
}

FSelvaUIHit ASelvaHUD::HitTestUI(const FVector2D& Point) const
{
	// Le dernier dessiné est au-dessus : on parcourt à l'envers.
	for (int32 i = UIHitAreas.Num() - 1; i >= 0; --i)
	{
		if (UIHitAreas[i].Key.IsInside(Point))
		{
			return UIHitAreas[i].Value;
		}
	}
	return FSelvaUIHit();
}

void ASelvaHUD::DrawPanel(const FVector2D& Pos, const FVector2D& Size, float Alpha)
{
	RoundRect(Canvas, Pos - FVector2D(1.f, 1.f) * S, Size + FVector2D(2.f, 2.f) * S, 9.f * S, WithAlpha(SelvaColors::PanelLine, 0.9f * Alpha));
	RoundRect(Canvas, Pos, Size, 8.f * S, WithAlpha(SelvaColors::PanelBg, Alpha));
}

float ASelvaHUD::DrawKeyCap(const FString& Key, const FVector2D& Pos, float Alpha)
{
	const FSlateFontInfo KeyFont = Font(10.f * S, true);
	const FVector2D Size = Measure(Key, KeyFont);
	const float H = 22.f * S;
	const float W = FMath::Max(H, Size.X + 12.f * S);
	RoundRect(Canvas, Pos, FVector2D(W, H), 4.f * S, Hex(TEXT("#ede6d6"), 0.92f * Alpha));
	RoundRect(Canvas, Pos + FVector2D(0.f, H - 3.f * S), FVector2D(W, 3.f * S), 2.f * S, Hex(TEXT("#8c8572"), 0.9f * Alpha));
	Text(Canvas, Key, Pos + FVector2D(W * 0.5f, H * 0.47f), KeyFont, Hex(TEXT("#1a1c16"), Alpha), FVector2D(0.5f, 0.5f));
	return W;
}

float ASelvaHUD::DrawPromptLine(const FString& Line, const FVector2D& Center, float Alpha, bool bMeasureOnly)
{
	// « E : ramasser   C maintenu : annuler » : segments séparés par trois espaces, la touche avant « : ».
	TArray<FString> Segments;
	Line.ParseIntoArray(Segments, TEXT("   "), true);
	const FSlateFontInfo TextFont = Font(12.f * S);
	struct FPart { FString Key; FString Label; };
	TArray<FPart> Parts;
	for (FString Segment : Segments)
	{
		Segment.TrimStartAndEndInline();
		FPart Part;
		int32 Colon = Segment.Find(TEXT(" : "));
		const FString Before = Colon > 0 ? Segment.Left(Colon) : FString();
		// Touche courte (« E », « Clic gauche », « C maintenu ») et pas une phrase.
		if (Colon > 0 && Before.Len() <= 14 && !Before.Contains(TEXT(",")))
		{
			Part.Key = Before;
			Part.Label = Segment.Mid(Colon + 3);
		}
		else
		{
			Part.Label = Segment;
		}
		Parts.Add(Part);
	}
	auto KeyText = [](const FString& Key)
	{
		FString K = Key;
		K.ReplaceInline(TEXT(" maintenu"), TEXT(""));
		return Upper(K);
	};
	const float Gap = 8.f * S, Between = 22.f * S;
	float Total = 0.f;
	for (int32 i = 0; i < Parts.Num(); ++i)
	{
		if (!Parts[i].Key.IsEmpty())
		{
			const FVector2D KeySize = Measure(KeyText(Parts[i].Key), Font(10.f * S, true));
			Total += FMath::Max(22.f * S, KeySize.X + 12.f * S) + Gap;
			if (Parts[i].Key.Contains(TEXT("maintenu")))
			{
				Total += Measure(TEXT("(maintenir)"), Font(10.f * S)).X + Gap;
			}
		}
		Total += Measure(Parts[i].Label, TextFont).X + (i + 1 < Parts.Num() ? Between : 0.f);
	}
	if (bMeasureOnly)
	{
		return Total;
	}
	float X = Center.X - Total * 0.5f;
	const float Y = Center.Y;
	for (int32 i = 0; i < Parts.Num(); ++i)
	{
		if (!Parts[i].Key.IsEmpty())
		{
			X += DrawKeyCap(KeyText(Parts[i].Key), FVector2D(X, Y - 11.f * S), Alpha) + Gap;
			if (Parts[i].Key.Contains(TEXT("maintenu")))
			{
				Text(Canvas, TEXT("(maintenir)"), FVector2D(X, Y), Font(10.f * S), WithAlpha(SelvaColors::Muted, Alpha), FVector2D(0.f, 0.5f), true);
				X += Measure(TEXT("(maintenir)"), Font(10.f * S)).X + Gap;
			}
		}
		Text(Canvas, Parts[i].Label, FVector2D(X, Y), TextFont, WithAlpha(SelvaColors::Text, Alpha), FVector2D(0.f, 0.5f), true);
		X += Measure(Parts[i].Label, TextFont).X + Between;
	}
	return Total;
}

void ASelvaHUD::DrawStatIcon(int32 Stat, const FVector2D& C, float Size, const FLinearColor& Color)
{
	const float U = Size * 0.5f;
	switch (Stat)
	{
	case 0: // vie : croix
		FillRect(Canvas, C - FVector2D(U * 0.28f, U * 0.8f), FVector2D(U * 0.56f, U * 1.6f), Color);
		FillRect(Canvas, C - FVector2D(U * 0.8f, U * 0.28f), FVector2D(U * 1.6f, U * 0.56f), Color);
		break;
	case 1: // faim : fruit avec sa tige
		Circle(Canvas, C + FVector2D(0.f, U * 0.15f), U * 0.72f, Color, 16);
		Line(Canvas, C + FVector2D(0.f, -U * 0.45f), C + FVector2D(U * 0.25f, -U * 0.95f), U * 0.22f, Color);
		break;
	case 2: // soif : goutte
		Circle(Canvas, C + FVector2D(0.f, U * 0.3f), U * 0.6f, Color, 16);
		ConvexPoly(Canvas, { C + FVector2D(0.f, -U * 0.95f), C + FVector2D(U * 0.57f, U * 0.12f), C + FVector2D(-U * 0.57f, U * 0.12f) }, Color);
		break;
	case 3: // endurance : éclair
		ConvexPoly(Canvas, { C + FVector2D(U * 0.25f, -U), C + FVector2D(-U * 0.55f, U * 0.15f), C + FVector2D(-U * 0.05f, U * 0.15f) }, Color);
		ConvexPoly(Canvas, { C + FVector2D(0.05f * U, -U * 0.15f), C + FVector2D(U * 0.55f, -U * 0.15f), C + FVector2D(-U * 0.25f, U) }, Color);
		break;
	case 5: // sommeil : croissant de lune
		Ring(Canvas, C + FVector2D(U * 0.1f, 0.f), U * 0.62f, U * 0.42f, Color, 190.f, 200.f, 16);
		break;
	default: // charge : sac
		RoundRect(Canvas, C - FVector2D(U * 0.7f, U * 0.45f), FVector2D(U * 1.4f, U * 1.3f), U * 0.3f, Color);
		Ring(Canvas, C - FVector2D(0.f, U * 0.45f), U * 0.42f, U * 0.18f, Color, -90.f, 180.f, 12);
		break;
	}
}

ESelvaItemCategory ASelvaHUD::GetUICategory(const USelvaItemDefinition* Def)
{
	if (!Def)
	{
		return ESelvaItemCategory::Resource;
	}
	if (Def->Category == ESelvaItemCategory::Resource)
	{
		if (Def->WeaponKind != ESelvaWeaponKind::None)
		{
			return ESelvaItemCategory::Weapon;
		}
		if (Def->bStarterGear || Def->bActivatable || Def->bUnique)
		{
			return ESelvaItemCategory::Tool;
		}
	}
	return Def->Category;
}

void ASelvaHUD::DrawItemIcon(const FSelvaItemStack& Stack, const FVector2D& C, float Size, float Alpha)
{
	const USelvaItemDefinition* Def = SelvaItems::Find(Stack.ItemId);
	FLinearColor Color = Def ? Def->WorldColor : FLinearColor(0.6f, 0.6f, 0.6f);
	// Couleur du monde éclaircie pour rester lisible sur fond sombre.
	Color = FLinearColor::LerpUsingHSV(Color, FLinearColor(0.95f, 0.92f, 0.85f), 0.25f);
	Color.A = Alpha;
	const float U = Size * 0.5f;
	const ESelvaItemCategory Category = GetUICategory(Def);
	const FLinearColor Shade = FLinearColor(0.f, 0.f, 0.f, 0.35f * Alpha);
	const FLinearColor Dark = WithAlpha(Hex(TEXT("#1a1c16")), Alpha);
	// Quelques objets du kit ont leur propre dessin.
	if (Stack.ItemId == SelvaItems::Ids::Gps)
	{
		RoundRect(Canvas, C - FVector2D(U * 0.5f, U * 0.8f), FVector2D(U * 1.f, U * 1.6f), U * 0.18f, Color);
		RoundRect(Canvas, C - FVector2D(U * 0.36f, U * 0.62f), FVector2D(U * 0.72f, U * 0.7f), U * 0.08f, Dark);
		Circle(Canvas, C + FVector2D(0.f, U * 0.45f), U * 0.14f, Dark, 10);
		FillRect(Canvas, C + FVector2D(U * 0.25f, -U * 1.05f), FVector2D(U * 0.12f, U * 0.3f), Color);
		return;
	}
	if (Stack.ItemId == SelvaItems::Ids::Lighter)
	{
		RoundRect(Canvas, C - FVector2D(U * 0.32f, U * 0.15f), FVector2D(U * 0.64f, U * 0.95f), U * 0.12f, Color);
		FillRect(Canvas, C - FVector2D(U * 0.2f, U * 0.35f), FVector2D(U * 0.4f, U * 0.2f), WithAlpha(Hex(TEXT("#b8b8b0")), Alpha));
		Circle(Canvas, C + FVector2D(0.f, -U * 0.6f), U * 0.2f, WithAlpha(Hex(TEXT("#f2a43a")), Alpha), 12);
		ConvexPoly(Canvas, { C + FVector2D(0.f, -U * 1.f), C + FVector2D(U * 0.18f, -U * 0.62f), C + FVector2D(-U * 0.18f, -U * 0.62f) }, WithAlpha(Hex(TEXT("#f2a43a")), Alpha));
		return;
	}
	if (Stack.ItemId == SelvaItems::Ids::Rope || Stack.ItemId == SelvaItems::Ids::Vine)
	{
		Ring(Canvas, C, U * 0.62f, U * 0.18f, Color, 0.f, 360.f, 24);
		Ring(Canvas, C, U * 0.34f, U * 0.14f, Color, 0.f, 360.f, 18);
		Line(Canvas, C + FVector2D(U * 0.55f, U * 0.3f), C + FVector2D(U * 0.9f, U * 0.8f), U * 0.14f, Color);
		return;
	}
	switch (Category)
	{
	case ESelvaItemCategory::Food:
		Circle(Canvas, C + FVector2D(0.f, U * 0.1f), U * 0.62f, Color, 18);
		Circle(Canvas, C + FVector2D(U * 0.18f, -U * 0.08f), U * 0.18f, WithAlpha(FLinearColor::White, 0.35f * Alpha), 10);
		Line(Canvas, C + FVector2D(0.f, -U * 0.45f), C + FVector2D(U * 0.2f, -U * 0.8f), U * 0.14f, WithAlpha(Hex(TEXT("#6b4f2a")), Alpha));
		break;
	case ESelvaItemCategory::Drink:
		Circle(Canvas, C + FVector2D(0.f, U * 0.25f), U * 0.5f, Color, 16);
		ConvexPoly(Canvas, { C + FVector2D(0.f, -U * 0.8f), C + FVector2D(U * 0.47f, U * 0.1f), C + FVector2D(-U * 0.47f, U * 0.1f) }, Color);
		break;
	case ESelvaItemCategory::Medicine:
		RoundRect(Canvas, C - FVector2D(U * 0.7f, U * 0.7f), FVector2D(U * 1.4f, U * 1.4f), U * 0.25f, WithAlpha(FLinearColor(0.92f, 0.92f, 0.9f), Alpha));
		FillRect(Canvas, C - FVector2D(U * 0.14f, U * 0.48f), FVector2D(U * 0.28f, U * 0.96f), WithAlpha(SelvaColors::Bad, Alpha));
		FillRect(Canvas, C - FVector2D(U * 0.48f, U * 0.14f), FVector2D(U * 0.96f, U * 0.28f), WithAlpha(SelvaColors::Bad, Alpha));
		break;
	case ESelvaItemCategory::Ammo:
		for (int32 i = -1; i <= 1; ++i)
		{
			const FVector2D O(i * U * 0.32f, 0.f);
			Line(Canvas, C + O + FVector2D(-U * 0.25f, U * 0.75f), C + O + FVector2D(U * 0.25f, -U * 0.6f), U * 0.12f, Color);
			ConvexPoly(Canvas, { C + O + FVector2D(U * 0.33f, -U * 0.85f), C + O + FVector2D(U * 0.36f, -U * 0.45f), C + O + FVector2D(U * 0.1f, -U * 0.55f) }, Color);
		}
		break;
	case ESelvaItemCategory::Weapon:
		Line(Canvas, C + FVector2D(-U * 0.75f, U * 0.75f), C + FVector2D(U * 0.2f, -U * 0.2f), U * 0.2f, WithAlpha(Hex(TEXT("#7a5a36")), Alpha));
		ConvexPoly(Canvas, { C + FVector2D(U * 0.05f, -U * 0.35f), C + FVector2D(U * 0.85f, -U * 0.85f), C + FVector2D(U * 0.35f, -U * 0.05f) }, Color);
		break;
	case ESelvaItemCategory::Tool:
		Line(Canvas, C + FVector2D(-U * 0.6f, U * 0.75f), C + FVector2D(U * 0.35f, -U * 0.4f), U * 0.2f, WithAlpha(Hex(TEXT("#7a5a36")), Alpha));
		RoundRect(Canvas, C + FVector2D(U * 0.05f, -U * 0.85f), FVector2D(U * 0.8f, U * 0.45f), U * 0.12f, Color);
		break;
	case ESelvaItemCategory::Battery:
		RoundRect(Canvas, C - FVector2D(U * 0.4f, U * 0.65f), FVector2D(U * 0.8f, U * 1.4f), U * 0.12f, Color);
		FillRect(Canvas, C - FVector2D(U * 0.18f, U * 0.82f), FVector2D(U * 0.36f, U * 0.2f), Color);
		break;
	case ESelvaItemCategory::Collectible:
		ConvexPoly(Canvas, { C + FVector2D(0.f, -U * 0.8f), C + FVector2D(U * 0.65f, 0.f), C + FVector2D(0.f, U * 0.8f), C + FVector2D(-U * 0.65f, 0.f) }, Color);
		break;
	default: // ressource : trois morceaux empilés
		RoundRect(Canvas, C + FVector2D(-U * 0.75f, U * 0.1f), FVector2D(U * 0.7f, U * 0.55f), U * 0.2f, Color);
		RoundRect(Canvas, C + FVector2D(U * 0.05f, U * 0.1f), FVector2D(U * 0.7f, U * 0.55f), U * 0.2f, Color);
		RoundRect(Canvas, C + FVector2D(-U * 0.35f, -U * 0.5f), FVector2D(U * 0.7f, U * 0.55f), U * 0.2f, Color);
		FillRect(Canvas, C + FVector2D(-U * 0.75f, U * 0.55f), FVector2D(U * 1.5f, U * 0.1f), Shade);
		break;
	}
}

void ASelvaHUD::DrawMarkerGlyph(ESelvaMarkerIcon Icon, const FVector2D& C, float Size, const FLinearColor& Color)
{
	const float U = Size * 0.5f;
	const FLinearColor Dark(0.05f, 0.06f, 0.04f, Color.A * 0.9f);
	switch (Icon)
	{
	case ESelvaMarkerIcon::Camp: // tente
		ConvexPoly(Canvas, { C + FVector2D(0.f, -U), C + FVector2D(U, U * 0.8f), C + FVector2D(-U, U * 0.8f) }, Color);
		ConvexPoly(Canvas, { C + FVector2D(0.f, -U * 0.1f), C + FVector2D(U * 0.35f, U * 0.8f), C + FVector2D(-U * 0.35f, U * 0.8f) }, Dark);
		break;
	case ESelvaMarkerIcon::Danger: // triangle « ! »
		ConvexPoly(Canvas, { C + FVector2D(0.f, -U), C + FVector2D(U, U * 0.8f), C + FVector2D(-U, U * 0.8f) }, Color);
		FillRect(Canvas, C + FVector2D(-U * 0.1f, -U * 0.35f), FVector2D(U * 0.2f, U * 0.65f), Dark);
		FillRect(Canvas, C + FVector2D(-U * 0.1f, U * 0.42f), FVector2D(U * 0.2f, U * 0.18f), Dark);
		break;
	case ESelvaMarkerIcon::Loot: // coffre
		RoundRect(Canvas, C - FVector2D(U * 0.9f, U * 0.6f), FVector2D(U * 1.8f, U * 1.3f), U * 0.2f, Color);
		FillRect(Canvas, C + FVector2D(-U * 0.9f, -U * 0.12f), FVector2D(U * 1.8f, U * 0.14f), Dark);
		FillRect(Canvas, C + FVector2D(-U * 0.15f, -U * 0.2f), FVector2D(U * 0.3f, U * 0.35f), Dark);
		break;
	case ESelvaMarkerIcon::Water: // goutte
		Circle(Canvas, C + FVector2D(0.f, U * 0.3f), U * 0.65f, Color, 16);
		ConvexPoly(Canvas, { C + FVector2D(0.f, -U), C + FVector2D(U * 0.62f, U * 0.1f), C + FVector2D(-U * 0.62f, U * 0.1f) }, Color);
		break;
	default: // épingle
		Circle(Canvas, C + FVector2D(0.f, -U * 0.25f), U * 0.62f, Color, 16);
		ConvexPoly(Canvas, { C + FVector2D(-U * 0.5f, 0.f), C + FVector2D(U * 0.5f, 0.f), C + FVector2D(0.f, U) }, Color);
		Circle(Canvas, C + FVector2D(0.f, -U * 0.25f), U * 0.24f, Dark, 10);
		break;
	}
}

void ASelvaHUD::PushNotice(const FString& InText, const FLinearColor& Color, float Duration)
{
	FNotice& Notice = Notices.AddDefaulted_GetRef();
	Notice.Text = InText;
	Notice.Color = Color;
	Notice.Start = Now;
	Notice.Duration = Duration;
	while (Notices.Num() > 7)
	{
		Notices.RemoveAt(0);
	}
}

void ASelvaHUD::PushPickup(FName ItemId, const FString& Name, int32 Delta)
{
	// Deux ramassages du même objet rapprochés : une seule ligne, le total grandit.
	for (FNotice& Notice : Notices)
	{
		if (Notice.MergeKey == ItemId && Now - Notice.Start < Notice.Duration - 0.6f)
		{
			Notice.Amount += Delta;
			Notice.Text = FString::Printf(TEXT("+%d  %s"), Notice.Amount, *Name);
			Notice.Start = Now;
			return;
		}
	}
	PushNotice(FString::Printf(TEXT("+%d  %s"), Delta, *Name), SelvaColors::Text, 3.5f);
	Notices.Last().MergeKey = ItemId;
	Notices.Last().Amount = Delta;
}

// ---------------------------------------------------------------------------------------
// Image
// ---------------------------------------------------------------------------------------

void ASelvaHUD::DrawHUD()
{
	Super::DrawHUD();
	if (!Canvas)
	{
		return;
	}
	S = FMath::Clamp(Canvas->ClipY / 1080.f, 0.5f, 3.f);
	const float WorldNow = GetWorld()->GetRealTimeSeconds();
	DeltaTime = LastDrawTime < 0.f ? 0.f : FMath::Clamp(WorldNow - LastDrawTime, 0.f, 0.25f);
	LastDrawTime = WorldNow;
	Now = WorldNow;

	UIHitAreas.Reset();
	BookTabRects.Reset();
	BookRowRects.Reset();
	CraftRowRects.Reset();
	SkillRowRects.Reset();
	CraftButtonRect = FBox2D(ForceInit);
	SaveMenuRowRects.Reset();
	DrawnMarkers.Reset();
	MapViewRect = FBox2D(ForceInit);

	APlayerController* PC = GetOwningPlayerController();
	ASelvaPlayerController* SelvaPC = Cast<ASelvaPlayerController>(PC);
	ASelvaPlayerState* PS = PC ? PC->GetPlayerState<ASelvaPlayerState>() : nullptr;
	ASelvaCharacter* Character = PC ? Cast<ASelvaCharacter>(PC->GetPawn()) : nullptr;

	TrackChanges(Character, PS);

	if (SelvaPC && SelvaPC->IsSaveMenuOpen())
	{
		DrawSaveMenu(SelvaPC);
		return; // menu pause ouvert : rien d'autre à l'écran
	}
	const USelvaSurvivalComponent* Survival = Character ? Character->GetSurvival() : nullptr;
	if ((Survival && Survival->IsDead()) || (PS && PS->RespawnServerTime > 0.f))
	{
		DrawVignette(Survival);
		DrawDeathScreen(PS);
		return;
	}
	if (SelvaPC && SelvaPC->IsMapOpen())
	{
		DrawMap(Character, PS);
		DrawNotices();
		return;
	}
	if (SelvaPC && SelvaPC->IsSkillsOpen())
	{
		DrawSkills(PS);
		DrawNotices();
		return;
	}
	if (Character && ((SelvaPC && SelvaPC->IsBagOpen()) || Character->IsCraftMenuOpen()))
	{
		DrawBag(Character, Character->IsCraftMenuOpen());
		DrawNotices();
		return;
	}
	if (Character && Character->IsBookOpen())
	{
		DrawBook(Character);
		return;
	}
	DrawHeldGps(Character);
	DrawPlayingHUD(Character, PS);
	DrawPlight(Character);
	// Compagnons IA : noms au-dessus d'eux, menu d'ordres (O).
	if (SelvaPC && SelvaPC->GetCompanionCommand())
	{
		SelvaPC->GetCompanionCommand()->DrawOverlay(this, Canvas, S * 1.4f);
	}
}

void ASelvaHUD::TrackChanges(const ASelvaCharacter* Character, const ASelvaPlayerState* PS)
{
	if (Character != TrackedPawn.Get())
	{
		TrackedPawn = Character;
		SpawnTime = Now;
		bCountsValid = false;
		for (FStatTrack& Track : StatTracks)
		{
			Track = FStatTrack();
		}
	}
	const USelvaSurvivalComponent* Survival = Character ? Character->GetSurvival() : nullptr;
	const USelvaInventoryComponent* Inventory = Character ? Character->GetInventory() : nullptr;
	if (Survival)
	{
		const float Values[4] = { Survival->GetHealthPct(), Survival->GetHungerPct(), Survival->GetThirstPct(), Survival->GetStaminaPct() };
		for (int32 i = 0; i < 4; ++i)
		{
			FStatTrack& Track = StatTracks[i];
			const float Delta = Track.Value < 0.f ? 0.f : Values[i] - Track.Value;
			// La faim, la soif et la vie bougent un peu tout le temps (usure, régénération) : seuls les
			// vrais changements (repas, coup, soin) font apparaître la jauge. L'endurance se montre dès
			// qu'elle n'est pas pleine.
			const bool bChanged = i == 3 ? Values[i] < 0.985f : (Delta < -0.004f || Delta > 0.009f);
			if (bChanged)
			{
				Track.LastChange = Now;
			}
			if (i == 0 && Delta < -0.001f && !Survival->IsDead())
			{
				DamageFlash = FMath::Min(1.f, DamageFlash + 0.35f + (-Delta) * 6.f);
			}
			Track.Value = Values[i];
		}
		// Sommeil : seuls les vrais changements (dormir) montrent la jauge.
		const float RestNow = Survival->GetRestPct();
		if (StatTracks[5].Value >= 0.f && RestNow - StatTracks[5].Value > 0.009f)
		{
			StatTracks[5].LastChange = Now;
		}
		StatTracks[5].Value = RestNow;
	}
	if (Inventory)
	{
		const float Load = Inventory->GetMaxWeight() > 0.f ? Inventory->GetCurrentWeight() / Inventory->GetMaxWeight() : 0.f;
		if (StatTracks[4].Value >= 0.f && !FMath::IsNearlyEqual(Load, StatTracks[4].Value, 0.0005f))
		{
			StatTracks[4].LastChange = Now;
		}
		StatTracks[4].Value = Load;

		// Notifications de ramassage : ce qui a augmenté depuis l'image précédente.
		TMap<FName, int32> Counts;
		for (const FSelvaItemStack& Stack : Inventory->GetSlots())
		{
			Counts.FindOrAdd(Stack.ItemId) += Stack.Count;
		}
		const int32 Logs = PS ? PS->GetLogCount() : 0;
		const int32 Rocks = PS ? PS->GetRockCount() : 0;
		if (bCountsValid)
		{
			for (const TPair<FName, int32>& Pair : Counts)
			{
				const int32 Before = LastCounts.FindRef(Pair.Key);
				if (Pair.Value > Before)
				{
					const USelvaItemDefinition* Def = SelvaItems::Find(Pair.Key);
					PushPickup(Pair.Key, Def ? Def->DisplayName.ToString() : Pair.Key.ToString(), Pair.Value - Before);
				}
			}
			if (Logs > LastLogs && LastLogs >= 0)
			{
				PushPickup(SelvaItems::Ids::Log, TEXT("Bûche"), Logs - LastLogs);
			}
			if (Rocks > LastRocks && LastRocks >= 0)
			{
				PushPickup(SelvaItems::Ids::Stone, TEXT("Roche"), Rocks - LastRocks);
			}
		}
		LastCounts = MoveTemp(Counts);
		LastLogs = Logs;
		LastRocks = Rocks;
		bCountsValid = true;
	}
	DamageFlash = FMath::Max(0.f, DamageFlash - DeltaTime * 1.1f);

	// Lieux découverts (par n'importe quel joueur du groupe).
	if (const ASelvaGameState* GS = ASelvaGameState::Get(this))
	{
		const int32 Count = GS->DiscoveredPlaces.Num();
		if (LastDiscoveredCount >= 0 && Count > LastDiscoveredCount)
		{
			for (int32 i = LastDiscoveredCount; i < Count; ++i)
			{
				if (const FSelvaMapPoi* Poi = FSelvaMapData::Get().FindPoi(GS->DiscoveredPlaces[i]))
				{
					PushNotice(FString::Printf(TEXT("Nouveau lieu sur la carte : %s"), *Poi->Label), SelvaColors::Accent, 5.f);
				}
			}
		}
		LastDiscoveredCount = Count;
	}
}

void ASelvaHUD::DrawPlayingHUD(ASelvaCharacter* Character, ASelvaPlayerState* PS)
{
	const float W = Canvas->ClipX;
	const float H = Canvas->ClipY;
	const float Margin = 30.f * S;
	const USelvaSurvivalComponent* Survival = Character ? Character->GetSurvival() : nullptr;

	DrawVignette(Survival);

	// En haut à gauche : personnage et rôle, plans en cours.
	if (PS)
	{
		const FLinearColor Color = PS->GetCharacterColor();
		Circle(Canvas, FVector2D(Margin + 5.f * S, Margin + 10.f * S), 5.f * S, Color, 14);
		Text(Canvas, PS->GetCharacterName(), FVector2D(Margin + 16.f * S, Margin + 10.f * S), Font(13.f * S, true), SelvaColors::Text, FVector2D(0.f, 0.5f), true);
		const float NameW = Measure(PS->GetCharacterName(), Font(13.f * S, true)).X;
		Text(Canvas, PS->bIsHost ? TEXT("hôte") : TEXT("invité"), FVector2D(Margin + 24.f * S + NameW, Margin + 11.f * S), Font(10.f * S),
			SelvaColors::Muted, FVector2D(0.f, 0.5f), true);
	}
	{
		TMap<ESelvaResource, int32> Missing;
		int32 Plans = 0;
		bool bStepAside = false;
		const APawn* Pawn = Character;
		for (TActorIterator<ASelvaBuildSite> It(GetWorld()); It; ++It)
		{
			const ASelvaBuildSite* Site = *It;
			if (Site->IsPreview() || !Site->GetRecipe())
			{
				continue;
			}
			if (Pawn && Site->IsWaitingForClearance() && Site->IsInsideFootprint(Pawn->GetActorLocation(), 60.f))
			{
				bStepAside = true;
			}
			if (Site->IsComplete())
			{
				continue;
			}
			++Plans;
			for (const FSelvaResourceAmount& Cost : Site->GetRecipe()->GetTotalCost())
			{
				Missing.FindOrAdd(Cost.Resource) += FMath::Max(0, Cost.Count - Site->GetDelivered(Cost.Resource));
			}
		}
		if (Plans > 0)
		{
			FString Line = FString::Printf(TEXT("Plans en cours (%d) :"), Plans);
			for (const TPair<ESelvaResource, int32>& Entry : Missing)
			{
				Line += FString::Printf(TEXT("  %s ×%d"), *SelvaResources::GetDisplayName(Entry.Key), Entry.Value);
			}
			Text(Canvas, Line, FVector2D(Margin, Margin + 32.f * S), Font(10.f * S), SelvaColors::Warn, FVector2D::ZeroVector, true);
		}
		if (bStepAside)
		{
			Text(Canvas, TEXT("Écartez-vous de la construction"), FVector2D(W * 0.5f, H * 0.3f), Font(15.f * S, true), SelvaColors::Warn, FVector2D(0.5f, 0.5f), true);
		}
	}

	// En haut à droite : jour et heure ; « Jour N » en grand quelques secondes à l'aube.
	if (const ASelvaGameState* GS = ASelvaGameState::Get(this))
	{
		const FString Clock = GS->GetClockText();
		const FLinearColor ClockColor = GS->IsNight() ? Hex(TEXT("#9fb0e0")) : SelvaColors::Text;
		Text(Canvas, Clock, FVector2D(W - Margin, Margin + 10.f * S), Font(13.f * S, true), ClockColor, FVector2D(1.f, 0.5f), true);
		const double SinceDawnHours = FMath::Fmod(GS->GetTotalGameHours() - GS->DawnHour + 24.0, 24.0);
		const double SinceDawnSeconds = SinceDawnHours / 24.0 * GS->GetCycleSeconds();
		if (GS->CurrentDay > 1 && SinceDawnSeconds < 5.0)
		{
			const float Alpha = FMath::Clamp(static_cast<float>(FMath::Min(SinceDawnSeconds, 5.0 - SinceDawnSeconds)), 0.f, 1.f);
			Text(Canvas, FString::Printf(TEXT("Jour %d"), GS->CurrentDay), FVector2D(W * 0.5f, H * 0.24f), Font(40.f * S, true),
				WithAlpha(Hex(TEXT("#f3e4c4")), Alpha), FVector2D(0.5f, 0.5f), true);
		}
	}

	DrawCompass(Character);
	DrawReticleAndPrompt(Character, PS);
	if (Survival)
	{
		DrawSurvival(Survival, Character->GetInventory(), PS);
	}

	// Bas, au centre : objet en main, équipement, torche (au-dessus de la barre d'aide).
	{
		TArray<FString> Lines;
		if (const USelvaCombatComponent* Combat = Character ? Character->GetCombat() : nullptr)
		{
			// À la nage, l'arme est rangée (sauf le fusil-harpon) : pas d'étiquette.
			const USelvaSwimComponent* SwimHeld = USelvaSwimComponent::Get(Character);
			const USelvaItemDefinition* Weapon = SwimHeld && SwimHeld->IsWeaponStowed() ? nullptr : Combat->GetWeapon();
			if (Weapon)
			{
				FString Held = Weapon->DisplayName.ToString();
				if (Combat->IsBowEquipped())
				{
					Held += FString::Printf(TEXT("   flèches %d"), Combat->GetArrowCount());
				}
				// Usure de l'arme en main (en %).
				const int32 MaxDur = Combat->GetMaxDurability(Combat->GetEquippedId());
				if (MaxDur > 0)
				{
					Held += FString::Printf(TEXT("   état %d %%"), FMath::RoundToInt(100.f * Combat->GetDurability(Combat->GetEquippedId()) / MaxDur));
				}
				Lines.Add(Held);
			}
			if (Combat->IsLighterOn())
			{
				Lines.Add(TEXT("Briquet allumé"));
			}
		}
		if (const USelvaCraftingComponent* Crafting = Character ? Character->GetCrafting() : nullptr; Crafting && Crafting->IsTorchLit())
		{
			Lines.Add(FString::Printf(TEXT("Torche : %d s"), FMath::CeilToInt(Crafting->GetTorchRemaining())));
		}
		if (const USelvaEquipmentComponent* Equipment = Character ? Character->GetEquipment() : nullptr)
		{
			Equipment->GetStatusLines(Lines);
		}
		float Y = H - Margin - 6.f * S;
		for (int32 i = Lines.Num() - 1; i >= 0; --i)
		{
			Text(Canvas, Lines[i], FVector2D(W * 0.5f, Y), Font(11.f * S), i == 0 ? SelvaColors::Text : SelvaColors::Muted, FVector2D(0.5f, 1.f), true);
			Y -= 20.f * S;
		}
	}

	// Mode construction : ce qui est posé et comment.
	if (Character && Character->IsInBuildMode())
	{
		const bool bValid = Character->IsBuildPlacementValid();
		const USelvaStructureRecipe* Recipe = Character->GetSelectedRecipe();
		FString Name = Recipe ? Recipe->DisplayName.ToString() : TEXT("?");
		if (Recipe)
		{
			TArray<FString> Costs;
			for (const FSelvaResourceAmount& Cost : Recipe->GetTotalCost())
			{
				Costs.Add(FString::Printf(TEXT("%d %s"), Cost.Count, *SelvaResources::GetDisplayName(Cost.Resource).ToLower()));
			}
			Name += TEXT("  (") + FString::Join(Costs, TEXT(", ")) + TEXT(")");
		}
		Text(Canvas, Name, FVector2D(W * 0.5f, H * 0.70f), Font(14.f * S, true), bValid ? SelvaColors::Good : SelvaColors::Bad, FVector2D(0.5f, 0.5f), true);
		DrawPromptLine(bValid ? TEXT("Clic gauche : poser le plan   R : tourner   F : structure suivante   Clic droit : quitter")
			: Character->GetBuildPlacementReason() + TEXT("   R : tourner   Clic droit : quitter"), FVector2D(W * 0.5f, H * 0.70f + 32.f * S));
	}

	// Inspection d'un objet.
	if (const USelvaInventoryComponent* Inventory = Character ? Character->GetInventory() : nullptr; Inventory && Inventory->IsInspecting())
	{
		DrawPromptLine(TEXT("Souris : tourner   I : ranger"), FVector2D(W * 0.5f, H * 0.82f));
	}

	// Document en plein écran (croquis du bunker) : feuille centrée sur fond sombre.
	if (const USelvaInventoryComponent* Inventory = Character ? Character->GetInventory() : nullptr; Inventory && Inventory->IsReading())
	{
		FCanvasTileItem Dim(FVector2D::ZeroVector, FVector2D(W, H), FLinearColor(0.f, 0.f, 0.f, 0.82f));
		Dim.BlendMode = SE_BLEND_Translucent;
		Canvas->DrawItem(Dim);
		if (UTexture2D* Page = Inventory->GetReadTexture())
		{
			const float Aspect = Page->GetSurfaceHeight() > 0.f ? Page->GetSurfaceWidth() / Page->GetSurfaceHeight() : 1.f;
			float PageH = H * 0.86f;
			float PageW = PageH * Aspect;
			if (PageW > W * 0.92f)
			{
				PageW = W * 0.92f;
				PageH = PageW / Aspect;
			}
			FCanvasTileItem Sheet(FVector2D((W - PageW) * 0.5f, (H - PageH) * 0.5f - 14.f * S), Page->GetResource(), FVector2D(PageW, PageH), FLinearColor::White);
			Sheet.BlendMode = SE_BLEND_Opaque;
			Canvas->DrawItem(Sheet);
		}
		DrawPromptLine(TEXT("Q ou Échap : replier la feuille"), FVector2D(W * 0.5f, H * 0.955f));
	}

	DrawNotices();

	// Aide des touches.
	if (bShowHelp)
	{
		DrawHelp();
	}
	else
	{
		const float Alpha = 0.55f;
		const float KeyW = DrawKeyCap(TEXT("F1"), FVector2D(W - Margin - 70.f * S, H - Margin - 22.f * S), Alpha);
		Text(Canvas, TEXT("aide"), FVector2D(W - Margin - 70.f * S + KeyW + 8.f * S, H - Margin - 11.f * S), Font(11.f * S), WithAlpha(SelvaColors::Text, Alpha), FVector2D(0.f, 0.5f), true);
	}
}

// ---------------------------------------------------------------------------------------
// Jauges
// ---------------------------------------------------------------------------------------

void ASelvaHUD::DrawSurvival(const USelvaSurvivalComponent* Survival, const USelvaInventoryComponent* Inventory, const ASelvaPlayerState* PS)
{
	const float H = Canvas->ClipY;
	const float Margin = 30.f * S;
	const bool bSpawn = Now - SpawnTime < 6.f;
	float* Shown = ShownAlpha;

	// --- Barres de vie et d'endurance (toujours là), niveau et expérience au-dessus ----------------
	const float IconW = 22.f * S;
	const float BarX = Margin + IconW;
	const float BarW = 280.f * S;
	const float HealthY = H - Margin - 30.f * S;
	const float HealthH = 12.f * S;
	const float StaminaY = HealthY + HealthH + 7.f * S;
	const float StaminaH = 7.f * S;
	auto DrawBar = [this](const FVector2D& Pos, const FVector2D& Size, float Pct, const FLinearColor& Color, float Alpha)
	{
		RoundRect(Canvas, Pos - FVector2D(2.f, 2.f) * S, Size + FVector2D(4.f, 4.f) * S, (Size.Y * 0.5f + 2.f * S), FLinearColor(0.f, 0.f, 0.f, 0.5f * Alpha));
		RoundRect(Canvas, Pos, Size, Size.Y * 0.5f, WithAlpha(Color, 0.22f * Alpha));
		const float Fill = Size.X * FMath::Clamp(Pct, 0.f, 1.f);
		if (Fill > 1.f)
		{
			RoundRect(Canvas, Pos, FVector2D(FMath::Max(Fill, Size.Y), Size.Y), Size.Y * 0.5f, WithAlpha(Color, Alpha));
		}
	};

	// Vie : rouge, clignote sous 20 %.
	const float HealthPct = Survival->GetHealthPct();
	const bool bCritical = HealthPct < 0.2f && !Survival->IsDead();
	const float Pulse = bCritical ? 0.55f + 0.45f * FMath::Abs(FMath::Sin(Now * 4.f)) : 1.f;
	DrawStatIcon(0, FVector2D(Margin + 8.f * S, HealthY + HealthH * 0.5f), 15.f * S, WithAlpha(bCritical ? SelvaColors::Bad : SelvaColors::Text, 0.9f * Pulse));
	DrawBar(FVector2D(BarX, HealthY), FVector2D(BarW, HealthH), HealthPct, SelvaColors::Stats[0], Pulse);
	Text(Canvas, FString::Printf(TEXT("%d / %d"), FMath::CeilToInt(Survival->GetHealth()), FMath::RoundToInt(Survival->GetMaxHealth())),
		FVector2D(BarX + BarW - 6.f * S, HealthY + HealthH * 0.5f), Font(9.f * S, true), WithAlpha(SelvaColors::Text, 0.95f), FVector2D(1.f, 0.5f), true);

	// Endurance : jaune, plus fine ; grisée quand le sommeil manque (elle revient lentement).
	const FLinearColor StaminaColor = Survival->IsExhausted() ? SelvaColors::Muted : SelvaColors::Stats[3];
	DrawStatIcon(3, FVector2D(Margin + 8.f * S, StaminaY + StaminaH * 0.5f), 13.f * S, WithAlpha(SelvaColors::Text, 0.8f));
	DrawBar(FVector2D(BarX, StaminaY), FVector2D(BarW, StaminaH), Survival->GetStaminaPct(), StaminaColor, 1.f);

	// Air : jauge discrète au centre, seulement la tête sous l'eau ; le chiffre n'apparaît que quand
	// l'air manque. Clignote quand un Noyé tire le tuyau.
	if (const USelvaBreathComponent* Breath = Survival->GetOwner() ? Survival->GetOwner()->FindComponentByClass<USelvaBreathComponent>() : nullptr)
	{
		if (Breath->IsUnderwater() || Breath->IsHosePulled())
		{
			const float AirW = 140.f * S;
			const float AirH = 4.f * S;
			const FVector2D AirPos(Canvas->ClipX * 0.5f - AirW * 0.5f, H * 0.82f);
			const bool bLowAir = Breath->GetAirPct() < 0.25f;
			const float AirPulse = Breath->IsHosePulled() || bLowAir ? 0.5f + 0.5f * FMath::Abs(FMath::Sin(Now * (bLowAir ? 5.f : 8.f))) : 0.75f;
			const FLinearColor AirColor = bLowAir || Breath->IsHosePulled() ? SelvaColors::Bad : FLinearColor(0.55f, 0.82f, 0.92f);
			DrawBar(AirPos, FVector2D(AirW, AirH), Breath->GetAirPct(), AirColor, AirPulse);
			if (Breath->IsHosePulled() || bLowAir)
			{
				Text(Canvas, Breath->IsHosePulled() ? FString(TEXT("Tuyau arraché !")) : FString::Printf(TEXT("%d s"), FMath::CeilToInt(Breath->GetAir())),
					AirPos + FVector2D(AirW * 0.5f, -8.f * S), Font(9.f * S, true), WithAlpha(SelvaColors::Text, 0.85f), FVector2D(0.5f, 0.5f), true);
			}
		}
	}

	// Écran mouillé quelques secondes après la sortie de l'eau : gouttes qui s'effacent.
	if (const USelvaSwimComponent* SwimComp = USelvaSwimComponent::Get(GetOwningPawn()))
	{
		if (const float Wet = SwimComp->GetWetAlpha(); Wet > 0.f)
		{
			FRandomStream Drops(1234);
			for (int32 i = 0; i < 22; ++i)
			{
				const FVector2D At(Drops.FRandRange(0.03f, 0.97f) * Canvas->ClipX, Drops.FRandRange(0.03f, 0.97f) * H);
				const float Size = Drops.FRandRange(6.f, 22.f) * S;
				// Les gouttes glissent un peu vers le bas en séchant.
				const FVector2D Slide(0.f, (1.f - Wet) * Drops.FRandRange(10.f, 50.f) * S);
				const float A = Wet * Drops.FRandRange(0.08f, 0.2f);
				RoundRect(Canvas, At + Slide, FVector2D(Size, Size * 1.15f), Size * 0.5f, FLinearColor(0.75f, 0.85f, 0.9f, A));
				RoundRect(Canvas, At + Slide + FVector2D(Size * 0.2f, Size * 0.18f), FVector2D(Size * 0.3f, Size * 0.3f), Size * 0.15f, FLinearColor(1.f, 1.f, 1.f, A * 1.4f));
			}
		}
	}

	// Souffle sous l'eau (eau de grotte) : bleu, seulement quand il baisse.
	float BreathMax = 1.f;
	const float BreathLeft = ASelvaCaveWater::FindBreathLeft(GetOwningPawn(), &BreathMax);
	if (BreathLeft >= 0.f && BreathLeft < BreathMax - 0.05f)
	{
		const float BreathY = StaminaY + StaminaH + 6.f * S;
		const bool bLow = BreathLeft < 3.f;
		const float BreathPulse = bLow ? 0.55f + 0.45f * FMath::Abs(FMath::Sin(Now * 6.f)) : 1.f;
		DrawBar(FVector2D(BarX, BreathY), FVector2D(BarW, StaminaH), BreathLeft / BreathMax, FLinearColor(0.35f, 0.7f, 1.f), BreathPulse);
	}

	// Frontale portée : charge de la pile et piles en réserve, sous les jauges.
	if (const USelvaPlayerLightComponent* Light = GetOwningPawn() ? GetOwningPawn()->FindComponentByClass<USelvaPlayerLightComponent>() : nullptr; Light && Light->IsHeadlampWorn())
	{
		const int32 Pct = Light->GetHeadlampChargePct();
		const int32 Spare = Inventory ? Inventory->CountOf(SelvaItems::Ids::Battery) : 0;
		const bool bOn = Light->GetMode() == ESelvaPlayerLightMode::Headlamp;
		const FString LampText = FString::Printf(TEXT("Frontale %s  %d %%  ·  %d pile%s"), bOn ? TEXT("allumée") : TEXT("éteinte"), Pct, Spare, Spare > 1 ? TEXT("s") : TEXT(""));
		const float LampY = StaminaY + StaminaH + 20.f * S;
		const FLinearColor LampColor = Pct < 10 && Spare == 0 ? SelvaColors::Bad : WithAlpha(SelvaColors::Text, bOn ? 0.9f : 0.6f);
		const float KeyW = DrawKeyCap(TEXT("J"), FVector2D(BarX, LampY - 10.f * S), 0.7f);
		Text(Canvas, LampText, FVector2D(BarX + KeyW + 6.f * S, LampY), Font(10.f * S), LampColor, FVector2D(0.f, 0.5f), true);
	}

	// Souffle sous l'eau (mer, lacs, bassin) : bleu, seulement quand il baisse ; mêmes règles que l'eau des grottes.
	{
		float IslandBreathMax = 1.f;
		const float IslandBreathLeft = ASelvaWaterVolume::FindBreathLeft(GetOwningPawn(), &IslandBreathMax);
		if (IslandBreathLeft >= 0.f && IslandBreathLeft < IslandBreathMax - 0.05f)
		{
			const float IslandBreathY = StaminaY + StaminaH + 6.f * S;
			const bool bIslandLow = IslandBreathLeft < 3.f;
			const float IslandBreathPulse = bIslandLow ? 0.55f + 0.45f * FMath::Abs(FMath::Sin(Now * 6.f)) : 1.f;
			DrawBar(FVector2D(BarX, IslandBreathY), FVector2D(BarW, StaminaH), IslandBreathLeft / IslandBreathMax, FLinearColor(0.35f, 0.7f, 1.f), IslandBreathPulse);
		}
	}

	// Au-dessus : niveau, points à placer, et l'état de la récupération quand la vie n'est pas pleine.
	const float InfoY = HealthY - 13.f * S;
	float InfoX = BarX;
	if (const USelvaSkillsComponent* Skills = PS ? PS->GetSkills() : nullptr)
	{
		const FString LevelText = FString::Printf(TEXT("Niv. %d"), Skills->GetLevel());
		Text(Canvas, LevelText, FVector2D(InfoX, InfoY), Font(10.f * S, true), SelvaColors::Accent, FVector2D(0.f, 0.5f), true);
		InfoX += Measure(LevelText, Font(10.f * S, true)).X + 8.f * S;
		// Expérience du niveau en cours : un trait fin à droite du niveau.
		const float XpW = 90.f * S;
		RoundRect(Canvas, FVector2D(InfoX, InfoY - 2.f * S), FVector2D(XpW, 4.f * S), 2.f * S, FLinearColor(0.f, 0.f, 0.f, 0.5f));
		RoundRect(Canvas, FVector2D(InfoX, InfoY - 2.f * S), FVector2D(FMath::Max(XpW * Skills->GetLevelProgress(), 4.f * S), 4.f * S), 2.f * S, WithAlpha(SelvaColors::Accent, 0.85f));
		InfoX += XpW + 10.f * S;
		if (const int32 Points = Skills->GetUnspentPoints(); Points > 0)
		{
			const float Blink = 0.7f + 0.3f * FMath::Abs(FMath::Sin(Now * 2.f));
			const FString PointText = FString::Printf(TEXT("%d point%s à placer"), Points, Points > 1 ? TEXT("s") : TEXT(""));
			Text(Canvas, PointText, FVector2D(InfoX, InfoY), Font(10.f * S), WithAlpha(SelvaColors::Accent, Blink), FVector2D(0.f, 0.5f), true);
			InfoX += Measure(PointText, Font(10.f * S)).X + 6.f * S;
			InfoX += DrawKeyCap(TEXT("K"), FVector2D(InfoX, InfoY - 10.f * S), 0.8f) + 10.f * S;
		}
	}
	if (!Survival->IsDead() && HealthPct < 0.999f)
	{
		FString Regen;
		FLinearColor RegenColor = SelvaColors::Muted;
		const float Factor = Survival->GetNeedsRegenFactor();
		if (Survival->GetHunger() <= 0.f || Survival->GetThirst() <= 0.f)
		{
			Regen = Survival->GetHunger() <= 0.f ? TEXT("affamé : tu perds de la vie") : TEXT("assoiffé : tu perds de la vie");
			RegenColor = SelvaColors::Bad;
		}
		else if (Factor <= 0.f)
		{
			Regen = TEXT("pas de récupération : mange, bois, dors");
			RegenColor = SelvaColors::Warn;
		}
		else if (!Survival->IsRegenDelayed())
		{
			TArray<FString> Missing;
			if (Survival->GetNeedFactor(Survival->GetHungerPct()) < 1.f) Missing.Add(TEXT("faim"));
			if (Survival->GetNeedFactor(Survival->GetThirstPct()) < 1.f) Missing.Add(TEXT("soif"));
			if (Survival->TracksRest() && Survival->GetNeedFactor(Survival->GetRestPct()) < 1.f) Missing.Add(TEXT("sommeil"));
			Regen = Missing.IsEmpty() ? FString(TEXT("récupère")) : TEXT("récupère lentement (") + FString::Join(Missing, TEXT(", ")) + TEXT(")");
			RegenColor = Missing.IsEmpty() ? SelvaColors::Good : SelvaColors::Warn;
		}
		if (!Regen.IsEmpty())
		{
			Text(Canvas, Regen, FVector2D(BarX, StaminaY + StaminaH + 11.f * S), Font(9.f * S), RegenColor, FVector2D(0.f, 0.5f), true); // sous les barres
		}
	}

	// --- Faim, soif, sommeil : anneaux qui apparaissent quand ils bougent ou sont bas -------------
	const float Radius = 17.f * S;
	const float Thick = 4.f * S;
	const float Step = 48.f * S;
	const FVector2D Base(BarX + BarW + 26.f * S + Radius, StaminaY + StaminaH - Radius);
	struct FRing { int32 Stat; const TCHAR* Name; float Pct; };
	TArray<FRing, TInlineAllocator<3>> Rings = {
		{ 1, TEXT("Faim"), Survival->GetHungerPct() },
		{ 2, TEXT("Soif"), Survival->GetThirstPct() },
	};
	if (Survival->TracksRest())
	{
		Rings.Add({ 5, TEXT("Sommeil"), Survival->GetRestPct() });
	}
	float RingsRight = Base.X - Radius;
	for (int32 Slot = 0; Slot < Rings.Num(); ++Slot)
	{
		const FRing& R = Rings[Slot];
		const float Pct = FMath::Clamp(R.Pct, 0.f, 1.f);
		const float Low = Pct < 0.35f ? 1.f : 0.f;
		const float Recent = 1.f - FMath::SmoothStep(3.f, 4.5f, Now - StatTracks[R.Stat].LastChange);
		const float Target = FMath::Max3(Low, Recent, bSpawn ? 1.f : 0.f);
		Shown[R.Stat] = FMath::FInterpTo(Shown[R.Stat], Target, DeltaTime, 6.f);
		const float Alpha = Shown[R.Stat];
		const FVector2D C = Base + FVector2D(Step * Slot, 0.f);
		RingsRight = C.X + Radius;
		if (Alpha < 0.02f)
		{
			continue;
		}
		const bool bRingCritical = Pct < 0.2f;
		const float RingPulse = bRingCritical ? 0.55f + 0.45f * FMath::Abs(FMath::Sin(Now * 4.f)) : 1.f;
		const FLinearColor Color = SelvaColors::Stats[R.Stat];
		Circle(Canvas, C, Radius + 2.f * S, FLinearColor(0.f, 0.f, 0.f, 0.45f * Alpha), 28);
		Ring(Canvas, C, Radius, Thick, WithAlpha(Color, 0.22f * Alpha));
		Ring(Canvas, C, Radius, Thick, WithAlpha(Color, Alpha * RingPulse), 0.f, 360.f * Pct);
		DrawStatIcon(R.Stat, C, 15.f * S, WithAlpha(bRingCritical ? SelvaColors::Bad : SelvaColors::Text, Alpha * (bRingCritical ? RingPulse : 0.9f)));
		Text(Canvas, R.Name, C + FVector2D(0.f, -Radius - 11.f * S), Font(8.f * S), WithAlpha(SelvaColors::Muted, Alpha * 0.9f), FVector2D(0.5f, 0.5f), true);
	}

	// Charge du sac et bûches portées, à droite des anneaux.
	if (Inventory)
	{
		const float Load = StatTracks[4].Value;
		const float Recent = 1.f - FMath::SmoothStep(3.f, 4.5f, Now - StatTracks[4].LastChange);
		const int32 Logs = PS ? PS->GetLogCount() : 0;
		const int32 Rocks = PS ? PS->GetRockCount() : 0;
		const float Target = FMath::Max3(Load > 0.6f ? 1.f : 0.f, Recent, bSpawn ? 1.f : 0.f);
		Shown[4] = FMath::FInterpTo(Shown[4], FMath::Max(Target, Logs + Rocks > 0 ? 1.f : 0.f), DeltaTime, 6.f);
		const float Alpha = Shown[4];
		if (Alpha > 0.02f)
		{
			const FVector2D P(RingsRight + 22.f * S, Base.Y - 4.f * S);
			const float LoadW = 150.f * S;
			const FLinearColor Color = Load > 0.95f ? SelvaColors::Bad : Load > 0.6f ? SelvaColors::Warn : SelvaColors::Stats[4];
			DrawStatIcon(4, P + FVector2D(8.f * S, -6.f * S), 16.f * S, WithAlpha(Color, Alpha));
			Text(Canvas, FString::Printf(TEXT("%.1f / %.0f kg"), Inventory->GetCurrentWeight(), Inventory->GetMaxWeight()),
				P + FVector2D(24.f * S, -6.f * S), Font(11.f * S, true), WithAlpha(SelvaColors::Text, Alpha), FVector2D(0.f, 0.5f), true);
			if (Load > 0.6f)
			{
				Text(Canvas, Load > 0.95f ? TEXT("surchargé") : TEXT("chargé"), P + FVector2D(LoadW, -6.f * S), Font(9.f * S),
					WithAlpha(Color, Alpha), FVector2D(1.f, 0.5f), true);
			}
			RoundRect(Canvas, P + FVector2D(0.f, 8.f * S), FVector2D(LoadW, 5.f * S), 2.5f * S, FLinearColor(0.f, 0.f, 0.f, 0.5f * Alpha));
			RoundRect(Canvas, P + FVector2D(0.f, 8.f * S), FVector2D(LoadW * FMath::Clamp(Load, 0.f, 1.f), 5.f * S), 2.5f * S, WithAlpha(Color, Alpha));
			FillRect(Canvas, P + FVector2D(LoadW * 0.6f, 6.f * S), FVector2D(1.f * S, 9.f * S), WithAlpha(SelvaColors::Muted, 0.6f * Alpha));
			if (Logs > 0)
			{
				Text(Canvas, FString::Printf(TEXT("Bûches à bras %d / %d"), Logs, ASelvaPlayerState::MaxCarriedLogs),
					P + FVector2D(0.f, -24.f * S), Font(10.f * S), WithAlpha(SelvaColors::Warn, Alpha), FVector2D(0.f, 0.5f), true);
			}
			else if (Rocks > 0)
			{
				Text(Canvas, FString::Printf(TEXT("Roches à bras %d / %d"), Rocks, ASelvaPlayerState::MaxCarriedRocks),
					P + FVector2D(0.f, -24.f * S), Font(10.f * S), WithAlpha(SelvaColors::Warn, Alpha), FVector2D(0.f, 0.5f), true);
			}
		}
	}
}

// ---------------------------------------------------------------------------------------
// Compétences (K)
// ---------------------------------------------------------------------------------------

int32 ASelvaHUD::HitTestSkills(const FVector2D& Point) const
{
	for (int32 i = 0; i < SkillRowRects.Num(); ++i)
	{
		if (SkillRowRects[i].IsInside(Point))
		{
			return i;
		}
	}
	return INDEX_NONE;
}

void ASelvaHUD::DrawSkills(const ASelvaPlayerState* PS)
{
	const USelvaSkillsComponent* Skills = PS ? PS->GetSkills() : nullptr;
	const ASelvaPlayerController* SelvaPC = Cast<ASelvaPlayerController>(GetOwningPlayerController());
	if (!Skills || !SelvaPC)
	{
		return;
	}
	const float W = Canvas->ClipX;
	const float H = Canvas->ClipY;
	FillRect(Canvas, FVector2D::ZeroVector, FVector2D(W, H), FLinearColor(0.f, 0.f, 0.f, 0.45f));
	const FVector2D Size(760.f * S, 640.f * S);
	const FVector2D Pos((W - Size.X) * 0.5f, (H - Size.Y) * 0.5f);
	DrawPanel(Pos, Size);
	const float X = Pos.X + 32.f * S;
	const float Inner = Size.X - 64.f * S;

	// En-tête : nom, niveau, expérience.
	Text(Canvas, TEXT("Compétences"), FVector2D(X, Pos.Y + 28.f * S), Font(20.f * S, true), SelvaColors::Accent);
	if (PS)
	{
		Text(Canvas, PS->GetCharacterName(), FVector2D(X + Inner, Pos.Y + 34.f * S), Font(12.f * S, true), PS->GetCharacterColor(), FVector2D(1.f, 0.f));
	}
	int32 InLevel = 0, Needed = 0;
	const float Progress = Skills->GetLevelProgress(&InLevel, &Needed);
	const float LevelY = Pos.Y + 76.f * S;
	Text(Canvas, FString::Printf(TEXT("Niveau %d"), Skills->GetLevel()), FVector2D(X, LevelY), Font(14.f * S, true), SelvaColors::Text);
	const FString XpText = Needed > 0 ? FString::Printf(TEXT("%d / %d XP"), InLevel, Needed) : FString(TEXT("niveau maximum"));
	Text(Canvas, XpText, FVector2D(X + Inner, LevelY + 2.f * S), Font(11.f * S), SelvaColors::Muted, FVector2D(1.f, 0.f));
	RoundRect(Canvas, FVector2D(X, LevelY + 28.f * S), FVector2D(Inner, 8.f * S), 4.f * S, FLinearColor(0.f, 0.f, 0.f, 0.5f));
	RoundRect(Canvas, FVector2D(X, LevelY + 28.f * S), FVector2D(FMath::Max(Inner * Progress, 8.f * S), 8.f * S), 4.f * S, SelvaColors::Accent);
	const int32 Points = Skills->GetUnspentPoints();
	Text(Canvas, Points > 0 ? FString::Printf(TEXT("%d point%s à placer"), Points, Points > 1 ? TEXT("s") : TEXT(""))
		: FString(TEXT("Aucun point à placer : gagne de l'expérience (ennemis, chasse, abattage, construction, lieux)")),
		FVector2D(X, LevelY + 48.f * S), Font(11.f * S, Points > 0), Points > 0 ? SelvaColors::Good : SelvaColors::Muted);

	// Six lignes.
	float MouseX = -1.f, MouseY = -1.f;
	const bool bMouse = SelvaPC->GetMousePosition(MouseX, MouseY);
	float Y = LevelY + 80.f * S;
	const float RowH = 66.f * S;
	SkillRowRects.SetNum(USelvaSkillsComponent::NumSkills);
	for (int32 i = 0; i < USelvaSkillsComponent::NumSkills; ++i)
	{
		const ESelvaSkill Skill = static_cast<ESelvaSkill>(i);
		const int32 Rank = Skills->GetRank(Skill);
		const FVector2D RP(X - 12.f * S, Y);
		const FVector2D RS(Inner + 24.f * S, RowH - 6.f * S);
		SkillRowRects[i] = FBox2D(RP, RP + RS);
		const bool bHover = bMouse && SkillRowRects[i].IsInside(FVector2D(MouseX, MouseY));
		const bool bSel = bHover || (!bMouse && i == SelvaPC->GetSkillSelected());
		const bool bCanSpend = Points > 0 && Rank < USelvaSkillsComponent::MaxRank;
		RoundRect(Canvas, RP, RS, 6.f * S, bSel ? Hex(TEXT("#d9a441"), 0.16f) : FLinearColor(1.f, 1.f, 1.f, 0.03f));

		DrawKeyCap(FString::FromInt(i + 1), FVector2D(X, Y + 10.f * S), 0.7f);
		const float NameX = X + 40.f * S;
		Text(Canvas, USelvaSkillsComponent::GetSkillName(Skill), FVector2D(NameX, Y + 10.f * S), Font(14.f * S, true), SelvaColors::Text);
		Text(Canvas, USelvaSkillsComponent::GetSkillEffect(Skill), FVector2D(NameX, Y + 36.f * S), Font(10.f * S), SelvaColors::Muted);

		// Rangs : cinq pastilles.
		const float PipR = 7.f * S;
		const float PipStep = 22.f * S;
		const float PipsX = X + Inner - 90.f * S - PipStep * (USelvaSkillsComponent::MaxRank - 1);
		for (int32 r = 0; r < USelvaSkillsComponent::MaxRank; ++r)
		{
			const FVector2D PipC(PipsX + PipStep * r, Y + 20.f * S);
			Circle(Canvas, PipC, PipR, FLinearColor(0.f, 0.f, 0.f, 0.5f), 16);
			Circle(Canvas, PipC, PipR - 2.f * S, r < Rank ? SelvaColors::Accent : WithAlpha(SelvaColors::Dim, 0.6f), 16);
		}
		Text(Canvas, USelvaSkillsComponent::GetSkillTotal(Skill, Rank), FVector2D(PipsX - PipR, Y + 37.f * S), Font(10.f * S),
			Rank > 0 ? SelvaColors::Good : SelvaColors::Dim);
		// Bouton « + ».
		const FVector2D BP(X + Inner - 40.f * S, Y + 6.f * S);
		const FVector2D BS(34.f * S, 30.f * S);
		RoundRect(Canvas, BP, BS, 6.f * S, bCanSpend ? (bSel ? SelvaColors::Accent : Hex(TEXT("#d9a441"), 0.6f)) : FLinearColor(1.f, 1.f, 1.f, 0.06f));
		Text(Canvas, Rank >= USelvaSkillsComponent::MaxRank ? TEXT("max") : TEXT("+"), BP + BS * 0.5f,
			Font(Rank >= USelvaSkillsComponent::MaxRank ? 9.f * S : 16.f * S, true), bCanSpend ? Hex(TEXT("#1a140c")) : SelvaColors::Dim, FVector2D(0.5f, 0.5f));
		Y += RowH;
	}

	DrawPromptLine(TEXT("Clic ou 1 à 6 : placer un point   K : fermer"), FVector2D(W * 0.5f, Pos.Y + Size.Y - 26.f * S));
}

void ASelvaHUD::DrawVignette(const USelvaSurvivalComponent* Survival)
{
	if (!VignetteTexture)
	{
		return;
	}
	const float Health = Survival ? Survival->GetHealthPct() : 1.f;
	// Blessé : vignette rouge qui bat doucement sous 35 % de vie, éclair à chaque coup.
	const float Low = Survival && Survival->IsDead() ? 0.9f : FMath::Clamp((0.35f - Health) / 0.35f, 0.f, 1.f);
	const float Beat = Low > 0.f ? 0.75f + 0.25f * FMath::Sin(Now * (3.f + 3.f * Low)) : 0.f;
	const float Alpha = FMath::Clamp(FMath::Max(DamageFlash * 0.85f, Low * 0.8f * Beat), 0.f, 1.f);
	if (Alpha > 0.01f)
	{
		Image(Canvas, VignetteTexture, FVector2D::ZeroVector, FVector2D(Canvas->ClipX, Canvas->ClipY), FLinearColor(0.55f, 0.02f, 0.02f, Alpha));
	}
}

// ---------------------------------------------------------------------------------------
// Réticule et invites
// ---------------------------------------------------------------------------------------

void ASelvaHUD::DrawReticleAndPrompt(ASelvaCharacter* Character, const ASelvaPlayerState* PS)
{
	const float W = Canvas->ClipX;
	const float H = Canvas->ClipY;
	const FVector2D C(W * 0.5f, H * 0.5f);
	if (!Character)
	{
		Circle(Canvas, C, 2.5f * S, FLinearColor(1.f, 1.f, 1.f, 0.8f), 10);
		return;
	}

	// Ce qui est visé : une invite principale (touche + action + nom) et des lignes de détail.
	FString Title;
	TArray<FString> Prompts;
	TArray<TPair<FString, FLinearColor>> Details;
	float Bar = -1.f; // barre de vie de la cible (arbre)
	ESelvaFoliageKind FoliageKind = ESelvaFoliageKind::None;
	{
		int32 FoliageIndex = INDEX_NONE;
		const UInstancedStaticMeshComponent* FoliageComponent = Character->GetAimedFoliage(FoliageIndex);
		const USelvaFoliageSubsystem* Foliage = USelvaFoliageSubsystem::Get(Character);
		if (FoliageComponent && Foliage)
		{
			FoliageKind = Foliage->GetInstanceKind(FoliageComponent, FoliageIndex);
		}
	}
	if (const ASelvaTree* Tree = Character->GetAimedTree())
	{
		Title = TEXT("Arbre");
		Bar = Tree->GetMaxHealth() > 0.f ? Tree->GetHealth() / Tree->GetMaxHealth() : 0.f;
		Prompts.Add(TEXT("Clic gauche : abattre"));
	}
	else if (FoliageKind != ESelvaFoliageKind::None && !Character->GetAimedLog() && !Character->GetAimedRock() && !Character->GetAimedPickup())
	{
		Title = USelvaFoliageSubsystem::GetKindName(FoliageKind);
		Prompts.Add(FoliageKind == ESelvaFoliageKind::Tree ? TEXT("Clic gauche : abattre") : TEXT("Clic gauche : couper"));
		const TCHAR* Gives = FoliageKind == ESelvaFoliageKind::Tree ? TEXT("Bûches, bâtons, feuilles, lianes")
			: FoliageKind == ESelvaFoliageKind::Bush ? TEXT("Bâtons, feuilles, parfois une liane")
			: FoliageKind == ESelvaFoliageKind::Palm ? TEXT("Feuilles, bâton, souvent une liane")
			: TEXT("Feuilles");
		Details.Add({ Gives, SelvaColors::Muted });
	}
	else if (Character->GetAimedLog())
	{
		Title = TEXT("Bûche");
		Prompts.Add(TEXT("E : ramasser"));
	}
	else if (Character->GetAimedRock())
	{
		Title = TEXT("Roche");
		Prompts.Add(TEXT("E : porter à deux mains (2 au plus)"));
	}
	else if (const ASelvaItemPickup* Pickup = Character->GetAimedPickup())
	{
		Title = Pickup->GetLabel();
		Prompts.Add(Pickup->IsBag() ? TEXT("E : récupérer le sac") : TEXT("E : ramasser"));
	}
	else if (Character->GetAimedArrow())
	{
		Title = TEXT("Flèche plantée");
		Prompts.Add(TEXT("E : reprendre"));
	}
	else if (const ASelvaAnimal* Carcass = Character->GetAimedCarcass())
	{
		Title = Carcass->GetDisplayName() + TEXT(" (mort)");
		const bool bTool = ASelvaAnimal::HasSkinningTool(Character->GetInventory());
		if (bTool)
		{
			Prompts.Add(TEXT("E maintenu : dépecer"));
		}
		else
		{
			Details.Add({ TEXT("Il faut un couteau ou une hache pour dépecer"), SelvaColors::Bad });
		}
	}
	if (const ASelvaBuildSite* Site = Character->GetAimedSite())
	{
		const USelvaStructureRecipe* Recipe = Site->GetRecipe();
		const ISelvaResourceHolder* Holder = Cast<ISelvaResourceHolder>(PS);
		const FString Name = Recipe ? Recipe->DisplayName.ToString() : TEXT("Structure");
		const float Cancel = Character->GetCancelProgress();
		Prompts.Reset();
		if (Site->IsComplete())
		{
			Title = Name;
			switch (Site->GetActiveFunction())
			{
			case ESelvaStructureFunction::Storage:
				Details.Add({ FString::Printf(TEXT("%s %d / %d"), *SelvaResources::GetDisplayName(Recipe->StorageResource), Site->GetStoredUnits(), Site->GetStorageCapacity()), SelvaColors::Muted });
				Prompts.Add(TEXT("E : ranger / reprendre"));
				break;
			case ESelvaStructureFunction::Door:
				Prompts.Add(Site->IsDoorOpen() ? TEXT("E : fermer") : TEXT("E : ouvrir"));
				break;
			case ESelvaStructureFunction::Bed:
				Prompts.Add(TEXT("E : dormir"));
				break;
			case ESelvaStructureFunction::Fire:
				if (const USelvaCampfireComponent* Fire = Site->GetCampfire())
				{
					const int32 FuelMin = FMath::CeilToInt(Fire->GetFuelRemaining() / 60.f);
					Details.Add({ Fire->IsLit() ? FString::Printf(TEXT("Allumé, bois pour %d min"), FuelMin)
						: (Fire->GetFuelRemaining() > 0.f ? TEXT("Éteint") : TEXT("Éteint, plus de bois")), Fire->IsLit() ? SelvaColors::Warn : SelvaColors::Muted });
					for (int32 i = 0; i < Fire->GetSlots().Num(); ++i)
					{
						const USelvaItemDefinition* Def = SelvaItems::Find(Fire->GetSlots()[i].ItemId);
						const float P = Fire->GetCookProgress(i);
						const ESelvaCookState State = Fire->GetCookState(i);
						const FString PieceName = Def ? Def->DisplayName.ToString() : TEXT("?");
						if (State == ESelvaCookState::Burnt)
						{
							Details.Add({ FString::Printf(TEXT("%s : brûlé"), *PieceName), SelvaColors::Bad });
						}
						else if (State == ESelvaCookState::Cooked)
						{
							Details.Add({ FString::Printf(TEXT("%s : cuit, brûle dans %d s"), *PieceName,
								FMath::Max(0, FMath::CeilToInt(Def ? Def->CookSeconds + Def->BurnSeconds - Fire->GetCookSeconds(i) : 0.f))), SelvaColors::Good });
						}
						else
						{
							Details.Add({ FString::Printf(TEXT("%s : cuisson %d %%"), *PieceName, FMath::RoundToInt(P * 100.f)), SelvaColors::Text });
						}
					}
					const FString Interaction = Fire->DescribeInteraction(Character->GetInventory(), Holder);
					if (Interaction.StartsWith(TEXT("E : ")))
					{
						Prompts.Add(Interaction);
					}
					else
					{
						Details.Add({ Interaction, SelvaColors::Muted });
					}
				}
				break;
			default:
				break;
			}
			// Construction v2 : solidité, contenu (coffre, séchoir, eau, piège) et réparation.
			if (const USelvaStructureStateComponent* StructState = Site->GetState())
			{
				TArray<FString> Lines;
				StructState->DescribeState(Lines);
				for (const FString& Line : Lines)
				{
					Details.Add({ Line, Line.StartsWith(TEXT("Solidité")) ? SelvaColors::Warn : SelvaColors::Muted });
				}
				if (StructState->IsDamaged() && Recipe)
				{
					Prompts.Add(FString::Printf(TEXT("E : réparer (1 %s)"), *SelvaResources::GetDisplayName(Recipe->GetRepairResource(), false).ToLower()));
				}
				const FString Use = StructState->DescribeUse(Character);
				if (!Use.IsEmpty())
				{
					Prompts.Add(Use);
				}
			}
			Prompts.Add(Cancel > 0.f ? FString::Printf(TEXT("Démontage %d %%"), FMath::RoundToInt(Cancel * 100.f)) : TEXT("C maintenu : démonter (la moitié rendue)"));
		}
		else
		{
			Title = Name + TEXT(" (plan)");
			if (Recipe)
			{
				for (const FSelvaResourceAmount& Cost : Recipe->GetTotalCost())
				{
					const int32 Delivered = Site->GetDelivered(Cost.Resource);
					Details.Add({ FString::Printf(TEXT("%s  %d / %d"), *SelvaResources::GetDisplayName(Cost.Resource), Delivered, Cost.Count),
						Delivered >= Cost.Count ? SelvaColors::Good : SelvaColors::Text });
				}
			}
			ESelvaResource Needed;
			if (Site->GetNeededResource(Needed))
			{
				const bool bCanGive = Holder && Holder->GetResourceCount(Needed) > 0;
				if (bCanGive)
				{
					Prompts.Add(FString::Printf(TEXT("E : déposer (%s)"), *SelvaResources::GetDisplayName(Needed, false).ToLower()));
				}
				else
				{
					Details.Add({ FString::Printf(TEXT("Il faut : %s"), *SelvaResources::GetDisplayName(Needed, false).ToLower()), SelvaColors::Bad });
				}
			}
			Prompts.Add(Cancel > 0.f ? FString::Printf(TEXT("Annulation %d %%"), FMath::RoundToInt(Cancel * 100.f)) : TEXT("C maintenu : annuler"));
		}
	}
	// Traîneau ou tyrolienne visés : E et F s'y appliquent.
	if (const USelvaEquipmentComponent* Equipment = Character->GetEquipment())
	{
		const FString GearText = Equipment->GetAimText();
		if (!GearText.IsEmpty())
		{
			Title.Reset();
			Details.Reset();
			Bar = -1.f;
			Prompts.Reset();
			Prompts.Add(GearText);
		}
	}

	// Escalade : paroi de roche à piolet, échelle, ancrage, hamac ; pendant l'escalade, la ligne d'état.
	if (const USelvaClimbComponent* Climb = USelvaClimbComponent::Get(Character))
	{
		const FString ClimbText = Climb->IsClimbing() ? Climb->GetStatusText() : Climb->GetAimText();
		if (!ClimbText.IsEmpty() && (Climb->IsClimbing() || (Title.IsEmpty() && Prompts.IsEmpty())))
		{
			Title.Reset();
			Details.Reset();
			Bar = -1.f;
			Prompts.Reset();
			Prompts.Add(ClimbText);
			if (Climb->IsSlipping())
			{
				Details.Add({ TEXT("Plus d'endurance"), SelvaColors::Bad });
			}
		}
	}

	// Réticule : point, cerclé quand quelque chose est à portée.
	const bool bTarget = !Title.IsEmpty() || !Prompts.IsEmpty();
	Circle(Canvas, C, 2.4f * S, FLinearColor(0.f, 0.f, 0.f, 0.35f), 10);
	Circle(Canvas, C, 1.8f * S, FLinearColor(1.f, 1.f, 1.f, bTarget ? 1.f : 0.75f), 10);
	if (bTarget)
	{
		Ring(Canvas, C, 11.f * S, 1.6f * S, FLinearColor(1.f, 1.f, 1.f, 0.7f), 0.f, 360.f, 32);
	}

	// Combat : marque de touche (rouge si la cible tombe) et tension de l'arc.
	if (const USelvaCombatComponent* Combat = Character->GetCombat())
	{
		const float SinceHit = GetWorld()->GetTimeSeconds() - Combat->GetLastHitTime();
		if (SinceHit < 0.3f)
		{
			const FLinearColor HitColor = Combat->WasLastHitKill() ? SelvaColors::Bad : FLinearColor::White;
			const float In = 9.f * S, Out = 17.f * S;
			for (const FVector2D Corner : { FVector2D(1, 1), FVector2D(-1, 1), FVector2D(1, -1), FVector2D(-1, -1) })
			{
				Line(Canvas, C + Corner * In, C + Corner * Out, 2.f * S, HitColor);
			}
		}
		// Coup chargé (clic maintenu) et dépeçage (E maintenu) : anneau autour du réticule.
		const float Hold = Combat->IsCharging() ? Combat->GetChargePct() : Combat->IsSkinning() ? Combat->GetSkinProgress() : -1.f;
		if (Hold >= 0.f)
		{
			Ring(Canvas, C, 16.f * S, 2.5f * S, FLinearColor(0.f, 0.f, 0.f, 0.4f));
			Ring(Canvas, C, 16.f * S, 2.5f * S, Hold >= 1.f ? SelvaColors::Bad : SelvaColors::Text, 0.f, 360.f * FMath::Clamp(Hold, 0.f, 1.f));
		}
		if (Combat->IsBlocking())
		{
			Line(Canvas, C + FVector2D(-14.f, 14.f) * S, C + FVector2D(14.f, 14.f) * S, 3.f * S, FLinearColor(0.6f, 0.8f, 1.f));
		}
		if (Combat->IsDrawing())
		{
			const float Pct = Combat->GetDrawPct();
			Ring(Canvas, C, 16.f * S, 2.5f * S, FLinearColor(0.f, 0.f, 0.f, 0.4f));
			Ring(Canvas, C, 16.f * S, 2.5f * S, Pct >= 1.f ? SelvaColors::Good : SelvaColors::Warn, 0.f, 360.f * Pct);
		}
	}

	// Message (refus, résultat) au-dessus du réticule.
	{
		FString Message = Character->GetActionMessage();
		bool bPositive = false;
		if (Message.IsEmpty() && Character->GetInventory()) { Message = Character->GetInventory()->GetMessage(); }
		if (Message.IsEmpty() && Character->GetCombat()) { Message = Character->GetCombat()->GetMessage(); bPositive = true; }
		if (Message.IsEmpty() && Character->GetEquipment()) { Message = Character->GetEquipment()->GetMessage(); bPositive = true; }
		if (Message.IsEmpty() && Character->GetCrafting())
		{
			Message = Character->GetCrafting()->GetMessage();
			bPositive = Character->GetCrafting()->IsMessagePositive();
		}
		if (!Message.IsEmpty())
		{
			Text(Canvas, Message, C + FVector2D(0.f, -46.f * S), Font(13.f * S, true), bPositive ? SelvaColors::Good : SelvaColors::Bad, FVector2D(0.5f, 0.5f), true);
		}
	}

	if (!bTarget)
	{
		return;
	}
	float Y = C.Y + 34.f * S;
	if (!Title.IsEmpty())
	{
		Text(Canvas, Title, FVector2D(C.X, Y), Font(13.f * S, true), SelvaColors::Text, FVector2D(0.5f, 0.5f), true);
		Y += 20.f * S;
	}
	if (Bar >= 0.f)
	{
		const float BarW = 90.f * S;
		RoundRect(Canvas, FVector2D(C.X - BarW * 0.5f, Y - 3.f * S), FVector2D(BarW, 5.f * S), 2.f * S, FLinearColor(0.f, 0.f, 0.f, 0.5f));
		RoundRect(Canvas, FVector2D(C.X - BarW * 0.5f, Y - 3.f * S), FVector2D(BarW * FMath::Clamp(Bar, 0.f, 1.f), 5.f * S), 2.f * S, Hex(TEXT("#b7d68a")));
		Y += 14.f * S;
	}
	for (const TPair<FString, FLinearColor>& Detail : Details)
	{
		Text(Canvas, Detail.Key, FVector2D(C.X, Y), Font(11.f * S), Detail.Value, FVector2D(0.5f, 0.5f), true);
		Y += 18.f * S;
	}
	if (!Prompts.IsEmpty())
	{
		Y += 10.f * S;
		DrawPromptLine(FString::Join(Prompts, TEXT("   ")), FVector2D(C.X, Y));
	}
}

// ---------------------------------------------------------------------------------------
// GPS tenu en main gauche
// ---------------------------------------------------------------------------------------

void ASelvaHUD::DrawHeldGps(const ASelvaCharacter* Character)
{
	const USelvaGpsComponent* Gps = Character ? Character->FindComponentByClass<USelvaGpsComponent>() : nullptr;
	UTexture* Texture = Gps ? Gps->GetScreenTexture() : nullptr;
	FVector Corners[4];
	if (!Texture || !Texture->GetResource() || !Gps->GetScreenCorners(Corners))
	{
		return;
	}
	// L'écran est découpé en petites cases : chaque sommet est projeté, l'image suit la perspective.
	constexpr int32 NX = 4, NY = 5;
	FVector2D Grid[NX + 1][NY + 1];
	for (int32 X = 0; X <= NX; ++X)
	{
		for (int32 Y = 0; Y <= NY; ++Y)
		{
			const float U = static_cast<float>(X) / NX, V = static_cast<float>(Y) / NY;
			const FVector Top = FMath::Lerp(Corners[0], Corners[1], U);
			const FVector Bottom = FMath::Lerp(Corners[3], Corners[2], U);
			const FVector World = FMath::Lerp(Top, Bottom, V);
			const FVector P = Canvas->Project(World, false);
			if (P.Z <= 0.f)
			{
				return; // derrière la caméra (ne devrait pas arriver)
			}
			Grid[X][Y] = FVector2D(P.X, P.Y);
		}
	}
	const float B = Gps->ScreenBrightness;
	const FLinearColor Tint(B, B, B, 1.f);
	TArray<FCanvasUVTri> Tris;
	Tris.Reserve(NX * NY * 2);
	for (int32 X = 0; X < NX; ++X)
	{
		for (int32 Y = 0; Y < NY; ++Y)
		{
			const FVector2D UV0(static_cast<float>(X) / NX, static_cast<float>(Y) / NY);
			const FVector2D UV1(static_cast<float>(X + 1) / NX, static_cast<float>(Y + 1) / NY);
			FCanvasUVTri A, C;
			A.V0_Pos = Grid[X][Y];         A.V0_UV = UV0;                       A.V0_Color = Tint;
			A.V1_Pos = Grid[X + 1][Y];     A.V1_UV = FVector2D(UV1.X, UV0.Y);   A.V1_Color = Tint;
			A.V2_Pos = Grid[X + 1][Y + 1]; A.V2_UV = UV1;                       A.V2_Color = Tint;
			C.V0_Pos = Grid[X][Y];         C.V0_UV = UV0;                       C.V0_Color = Tint;
			C.V1_Pos = Grid[X + 1][Y + 1]; C.V1_UV = UV1;                       C.V1_Color = Tint;
			C.V2_Pos = Grid[X][Y + 1];     C.V2_UV = FVector2D(UV0.X, UV1.Y);   C.V2_Color = Tint;
			Tris.Add(A);
			Tris.Add(C);
		}
	}
	FCanvasTriangleItem Item(Tris, Texture->GetResource());
	Item.BlendMode = SE_BLEND_Opaque;
	Canvas->DrawItem(Item);
}

// ---------------------------------------------------------------------------------------
// Boussole du GPS
// ---------------------------------------------------------------------------------------

void ASelvaHUD::DrawCompass(const ASelvaCharacter* Character)
{
	const USelvaInventoryComponent* Inventory = Character ? Character->GetInventory() : nullptr;
	const APlayerController* PC = GetOwningPlayerController();
	if (!Inventory || !PC || Inventory->CountOf(SelvaItems::Ids::Gps) <= 0)
	{
		return;
	}
	const float W = Canvas->ClipX;
	const float StripW = 460.f * S;
	const float X0 = (W - StripW) * 0.5f;
	const float Y = 34.f * S;
	// Nord = -Y du monde ; le lacet croît dans le sens horaire vu du dessus : face au nord, lacet -90 -> cap 0.
	const float Heading = FMath::Fmod(PC->GetControlRotation().Yaw + 90.f + 720.f, 360.f);
	const float Span = 150.f; // degrés visibles sur la bande
	auto ToX = [&](float Bearing) -> float
	{
		const float Delta = FRotator::NormalizeAxis(Bearing - Heading);
		return W * 0.5f + Delta / Span * StripW;
	};
	auto Fade = [&](float X) { return 1.f - FMath::SmoothStep(StripW * 0.35f, StripW * 0.5f, FMath::Abs(X - W * 0.5f)); };

	FillRect(Canvas, FVector2D(X0, Y + 12.f * S), FVector2D(StripW, 1.f * S), FLinearColor(1.f, 1.f, 1.f, 0.18f));
	static const TCHAR* Dirs[] = { TEXT("N"), TEXT("NE"), TEXT("E"), TEXT("SE"), TEXT("S"), TEXT("SO"), TEXT("O"), TEXT("NO") };
	for (int32 Deg = 0; Deg < 360; Deg += 15)
	{
		const float X = ToX(static_cast<float>(Deg));
		if (FMath::Abs(X - W * 0.5f) > StripW * 0.5f)
		{
			continue;
		}
		const float A = Fade(X);
		if (Deg % 45 == 0)
		{
			const bool bCardinal = Deg % 90 == 0;
			Text(Canvas, Dirs[Deg / 45], FVector2D(X, Y), Font((bCardinal ? 13.f : 10.f) * S, bCardinal),
				WithAlpha(Deg == 0 ? SelvaColors::Accent : SelvaColors::Text, A), FVector2D(0.5f, 0.5f), true);
		}
		else
		{
			FillRect(Canvas, FVector2D(X - 0.5f * S, Y + 6.f * S), FVector2D(1.f * S, 6.f * S), FLinearColor(1.f, 1.f, 1.f, 0.45f * A));
		}
	}
	// Coéquipiers et marqueurs : petites marques colorées sur la bande.
	const FVector Here = Character->GetActorLocation();
	auto BearingTo = [&](const FVector& There) { return FMath::Fmod(FMath::RadiansToDegrees(FMath::Atan2(There.Y - Here.Y, There.X - Here.X)) + 90.f + 720.f, 360.f); };
	if (const ASelvaGameState* GS = ASelvaGameState::Get(this))
	{
		const FSelvaMapCalibration Calib = USelvaMapSettings::GetCalibration(this);
		for (const FSelvaMapMarker& Marker : GS->MapMarkers)
		{
			const FVector There = Calib.MapToWorld(Marker.Pos);
			const float X = ToX(BearingTo(There));
			if (FMath::Abs(X - W * 0.5f) <= StripW * 0.5f)
			{
				DrawMarkerGlyph(Marker.Icon, FVector2D(X, Y + 26.f * S), 11.f * S, WithAlpha(ASelvaPlayerState::GetCharacterColorAt(Marker.OwnerIndex), 0.9f * Fade(X)));
			}
		}
		for (const APlayerState* Other : GS->PlayerArray)
		{
			const ASelvaPlayerState* OtherPS = Cast<ASelvaPlayerState>(Other);
			const APawn* OtherPawn = OtherPS ? OtherPS->GetPawn() : nullptr;
			if (!OtherPawn || OtherPawn == Character)
			{
				continue;
			}
			const float X = ToX(BearingTo(OtherPawn->GetActorLocation()));
			if (FMath::Abs(X - W * 0.5f) <= StripW * 0.5f)
			{
				Circle(Canvas, FVector2D(X, Y + 26.f * S), 4.5f * S, WithAlpha(OtherPS->GetCharacterColor(), Fade(X)), 12);
			}
		}
	}
	ConvexPoly(Canvas, { FVector2D(W * 0.5f, Y + 13.f * S), FVector2D(W * 0.5f + 5.f * S, Y + 20.f * S), FVector2D(W * 0.5f - 5.f * S, Y + 20.f * S) }, SelvaColors::Accent);
	// Position et zone (repère de la carte : mètres depuis le point de départ, +X est, +Y sud).
	const FVector2D MapPos = USelvaMapSettings::GetCalibration(this).WorldToMap(Here);
	const FString Zone = FSelvaMapData::Get().GetZoneAt(MapPos);
	FString Coords = FString::Printf(TEXT("%03d°   E %d  S %d   alt. %d m"), FMath::RoundToInt(Heading) % 360,
		FMath::RoundToInt(MapPos.X), FMath::RoundToInt(MapPos.Y), FMath::RoundToInt(Here.Z / 100.f));
	if (!Zone.IsEmpty())
	{
		Coords = Zone + TEXT("   ") + Coords;
	}
	Text(Canvas, Coords, FVector2D(W * 0.5f, Y + 44.f * S), Font(9.f * S), WithAlpha(SelvaColors::Muted, 0.9f), FVector2D(0.5f, 0.5f), true);
}

// ---------------------------------------------------------------------------------------
// Notifications, aide, mort
// ---------------------------------------------------------------------------------------

void ASelvaHUD::DrawNotices()
{
	Notices.RemoveAll([this](const FNotice& N) { return Now - N.Start > N.Duration; });
	const float W = Canvas->ClipX;
	const float H = Canvas->ClipY;
	float Y = H * 0.64f;
	for (int32 i = Notices.Num() - 1; i >= 0; --i)
	{
		const FNotice& N = Notices[i];
		const float T = Now - N.Start;
		const float Alpha = FMath::Clamp(T / 0.15f, 0.f, 1.f) * (1.f - FMath::SmoothStep(N.Duration - 0.6f, N.Duration, T));
		const float Slide = (1.f - FMath::Clamp(T / 0.2f, 0.f, 1.f)) * 30.f * S;
		const FSlateFontInfo NoticeFont = Font(12.f * S, true);
		const FVector2D Size = Measure(N.Text, NoticeFont) + FVector2D(26.f, 12.f) * S;
		const FVector2D Pos(W - 30.f * S - Size.X + Slide, Y - Size.Y);
		RoundRect(Canvas, Pos, Size, 6.f * S, Hex(TEXT("#12150f"), 0.72f * Alpha));
		FillRect(Canvas, Pos + FVector2D(0.f, 4.f * S), FVector2D(3.f * S, Size.Y - 8.f * S), WithAlpha(N.Color, Alpha));
		Text(Canvas, N.Text, Pos + FVector2D(14.f * S, Size.Y * 0.5f), NoticeFont, WithAlpha(N.Color, Alpha), FVector2D(0.f, 0.5f));
		Y -= Size.Y + 6.f * S;
	}
}

void ASelvaHUD::DrawHelp()
{
	static const TCHAR* Lines[][2] = {
		{ TEXT("ZQSD"), TEXT("se déplacer") }, { TEXT("Maj"), TEXT("sprint") }, { TEXT("Ctrl"), TEXT("s'accroupir") },
		{ TEXT("E"), TEXT("ramasser, utiliser, déposer") }, { TEXT("Clic gauche"), TEXT("frapper, couper, tirer (maintenir : coup chargé)") },
		{ TEXT("Clic droit"), TEXT("parer (arme de mêlée), lunette") }, { TEXT("Alt"), TEXT("esquiver") },
		{ TEXT("E maintenu"), TEXT("dépecer") }, { TEXT("H"), TEXT("relever un allié à terre") },
		{ TEXT("Q"), TEXT("utiliser / équiper / réparer l'objet choisi") }, { TEXT("X"), TEXT("lâcher l'objet choisi") },
		{ TEXT("I / Tab"), TEXT("sac") }, { TEXT("V"), TEXT("fabrication") }, { TEXT("B"), TEXT("livre de construction") },
		{ TEXT("K"), TEXT("compétences et niveau") }, { TEXT("M"), TEXT("lever le GPS (maintenir : carte)") }, { TEXT("G"), TEXT("poser une bûche ou une roche (maintenir : lancer)") },
		{ TEXT("C"), TEXT("maintenir : annuler / démonter") }, { TEXT("O"), TEXT("ordres aux compagnons (N : compagnon suivant)") },
		{ TEXT("J"), TEXT("allumer la frontale (si tu la portes)") },
		{ TEXT("Échap"), TEXT("pause") }, { TEXT("F1"), TEXT("fermer l'aide") },
	};
	const float Row = 28.f * S;
	float TextW = 0.f;
	for (const auto& Line : Lines)
	{
		TextW = FMath::Max(TextW, static_cast<float>(Measure(Line[1], Font(11.f * S)).X));
	}
	const FVector2D Size(130.f * S + TextW + 24.f * S, UE_ARRAY_COUNT(Lines) * Row + 54.f * S);
	const FVector2D Pos(Canvas->ClipX - 30.f * S - Size.X, Canvas->ClipY - 30.f * S - Size.Y);
	DrawPanel(Pos, Size);
	Text(Canvas, TEXT("Touches"), Pos + FVector2D(18.f, 16.f) * S, Font(14.f * S, true), SelvaColors::Accent);
	float Y = Pos.Y + 48.f * S;
	for (const auto& Line : Lines)
	{
		DrawKeyCap(Line[0], FVector2D(Pos.X + 18.f * S, Y));
		Text(Canvas, Line[1], FVector2D(Pos.X + 130.f * S, Y + 11.f * S), Font(11.f * S), SelvaColors::Text, FVector2D(0.f, 0.5f));
		Y += Row;
	}
}

void ASelvaHUD::DrawPlight(const ASelvaCharacter* Character)
{
	const USelvaDownedComponent* Downed = Character ? Character->FindComponentByClass<USelvaDownedComponent>() : nullptr;
	if (!Downed)
	{
		return;
	}
	const float W = Canvas->ClipX;
	const float H = Canvas->ClipY;
	const ESelvaPlayerPlight Plight = Downed->GetPlight();
	if (Plight != ESelvaPlayerPlight::Standing)
	{
		// Bandeau au centre bas : état, consigne, temps restant.
		FString Title, Hint;
		switch (Plight)
		{
		case ESelvaPlayerPlight::Downed:
			Title = TEXT("À terre");
			Hint = TEXT("Un allié peut te relever : H maintenu à côté de toi");
			break;
		case ESelvaPlayerPlight::Bound:
			Title = TEXT("Ligoté");
			Hint = TEXT("H maintenu : frotter le lien contre une pierre");
			break;
		default:
			Title = TEXT("Pendu");
			Hint = TEXT("H maintenu : couper la liane au couteau");
			break;
		}
		FillRect(Canvas, FVector2D(0.f, H * 0.62f - 60.f * S), FVector2D(W, 120.f * S), FLinearColor(0.f, 0.f, 0.f, 0.35f));
		Text(Canvas, Upper(Title), FVector2D(W * 0.5f, H * 0.62f - 26.f * S), Font(26.f * S, true), SelvaColors::Bad, FVector2D(0.5f, 0.5f), true);
		Text(Canvas, Hint, FVector2D(W * 0.5f, H * 0.62f + 10.f * S), Font(12.f * S), SelvaColors::Text, FVector2D(0.5f, 0.5f), true);
		if (Plight == ESelvaPlayerPlight::Downed && Downed->GetTimeLeft() > 0.f)
		{
			const float Ratio = FMath::Clamp(Downed->GetTimeLeft() / FMath::Max(Downed->DownedDuration, 1.f), 0.f, 1.f);
			const float BarW = 320.f * S;
			const FVector2D BarPos(W * 0.5f - BarW * 0.5f, H * 0.62f + 34.f * S);
			RoundRect(Canvas, BarPos, FVector2D(BarW, 5.f * S), 2.5f * S, FLinearColor(1.f, 1.f, 1.f, 0.12f));
			RoundRect(Canvas, BarPos, FVector2D(BarW * Ratio, 5.f * S), 2.5f * S, SelvaColors::Bad);
			Text(Canvas, FString::Printf(TEXT("%d s"), FMath::CeilToInt(Downed->GetTimeLeft())), BarPos + FVector2D(BarW + 12.f * S, 2.5f * S), Font(11.f * S, true), SelvaColors::Text, FVector2D(0.f, 0.5f));
		}
	}
	// Action d'aide en cours (relever, se détacher, couper, crocheter) : anneau au réticule.
	if (Downed->GetAction() != ESelvaHelpAction::None && Downed->GetActionProgress() > 0.f)
	{
		const FVector2D C(W * 0.5f, H * 0.5f);
		Ring(Canvas, C, 26.f * S, 4.f * S, FLinearColor(1.f, 1.f, 1.f, 0.15f));
		Ring(Canvas, C, 26.f * S, 4.f * S, SelvaColors::Accent, 0.f, 360.f * FMath::Clamp(Downed->GetActionProgress(), 0.f, 1.f));
		FString Label;
		switch (Downed->GetAction())
		{
		case ESelvaHelpAction::Revive: Label = TEXT("Relever"); break;
		case ESelvaHelpAction::Untie: Label = TEXT("Se détacher"); break;
		case ESelvaHelpAction::CutVine: Label = TEXT("Couper la liane"); break;
		default: Label = TEXT("Crocheter"); break;
		}
		Text(Canvas, Label, C + FVector2D(0.f, 44.f * S), Font(12.f * S, true), SelvaColors::Text, FVector2D(0.5f, 0.5f), true);
	}
}

void ASelvaHUD::DrawDeathScreen(const ASelvaPlayerState* PS)
{
	const float W = Canvas->ClipX;
	const float H = Canvas->ClipY;
	const AGameStateBase* GS = GetWorld()->GetGameState();
	const float ServerNow = GS ? GS->GetServerWorldTimeSeconds() : GetWorld()->GetTimeSeconds();
	const float Remaining = PS && PS->RespawnServerTime > 0.f ? FMath::Max(0.f, PS->RespawnServerTime - ServerNow) : 0.f;
	FillRect(Canvas, FVector2D::ZeroVector, FVector2D(W, H), FLinearColor(0.03f, 0.f, 0.f, 0.55f));
	Text(Canvas, TEXT("Tu es tombé"), FVector2D(W * 0.5f, H * 0.38f), Font(44.f * S, true), Hex(TEXT("#e8d9c4")), FVector2D(0.5f, 0.5f), true);
	const FString Where = PS && !PS->RespawnWhere.IsEmpty() ? PS->RespawnWhere : TEXT("au dernier abri");
	Text(Canvas, Remaining > 0.05f ? FString::Printf(TEXT("Réveil %s dans %d s"), *Where, FMath::CeilToInt(Remaining)) : FString::Printf(TEXT("Réveil %s..."), *Where),
		FVector2D(W * 0.5f, H * 0.38f + 58.f * S), Font(15.f * S), SelvaColors::Text, FVector2D(0.5f, 0.5f), true);
	Text(Canvas, TEXT("Briquet, couteau et GPS restent avec toi. Le reste t'attend dans ton sac, là où tu es tombé (repéré sur la carte)."),
		FVector2D(W * 0.5f, H * 0.38f + 90.f * S), Font(11.f * S), SelvaColors::Muted, FVector2D(0.5f, 0.5f), true);
	if (PS && PS->RespawnServerTime > 0.f)
	{
		const float BarW = 320.f * S;
		const float Pct = 1.f - FMath::Clamp(Remaining / 6.f, 0.f, 1.f);
		RoundRect(Canvas, FVector2D(W * 0.5f - BarW * 0.5f, H * 0.38f + 116.f * S), FVector2D(BarW, 4.f * S), 2.f * S, FLinearColor(1.f, 1.f, 1.f, 0.15f));
		RoundRect(Canvas, FVector2D(W * 0.5f - BarW * 0.5f, H * 0.38f + 116.f * S), FVector2D(BarW * Pct, 4.f * S), 2.f * S, Hex(TEXT("#e8d9c4"), 0.8f));
	}
}
