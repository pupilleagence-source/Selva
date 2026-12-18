// Selva - panneaux plein écran du HUD : sac ouvert et fabrication, livre de construction, pause.

#include "SelvaHUD.h"
#include "SelvaGameState.h"

#include "Engine/Canvas.h"
#include "GameFramework/GameStateBase.h"
#include "SelvaBuildCatalog.h"
#include "SelvaCharacter.h"
#include "SelvaCombatComponent.h"
#include "SelvaCraftRecipe.h"
#include "SelvaCraftingComponent.h"
#include "SelvaInventoryComponent.h"
#include "SelvaItemDefinition.h"
#include "SelvaPlayerController.h"
#include "SelvaPlayerState.h"
#include "SelvaResources.h"
#include "SelvaStructureRecipe.h"
#include "SelvaUIDraw.h"

using namespace SelvaUI;

namespace
{
	const FLinearColor PInk = Hex(TEXT("#ede6d6"));
	const FLinearColor PMuted = Hex(TEXT("#a59d8a"));
	const FLinearColor PDim = Hex(TEXT("#6f6a5e"));
	const FLinearColor PAccent = Hex(TEXT("#d9a441"));
	const FLinearColor PGood = Hex(TEXT("#8fcb6b"));
	const FLinearColor PBad = Hex(TEXT("#e0614f"));
	const FLinearColor PWarn = Hex(TEXT("#e8a33d"));
	const FLinearColor PTile = Hex(TEXT("#1d2118"));
	const FLinearColor PTileHover = Hex(TEXT("#2b3122"));
	const FLinearColor PLine1 = Hex(TEXT("#3c4533"));

	/** Filtres du sac : nom et catégories d'objets incluses. */
	struct FBagFilter
	{
		const TCHAR* Name;
		TArray<ESelvaItemCategory> Categories;
	};
	const TArray<FBagFilter>& BagFilters()
	{
		static const TArray<FBagFilter> Filters = {
			{ TEXT("Tout"), {} },
			{ TEXT("Ressources"), { ESelvaItemCategory::Resource } },
			{ TEXT("Vivres"), { ESelvaItemCategory::Food, ESelvaItemCategory::Drink } },
			{ TEXT("Soins"), { ESelvaItemCategory::Medicine } },
			{ TEXT("Armes"), { ESelvaItemCategory::Weapon, ESelvaItemCategory::Ammo } },
			{ TEXT("Outils"), { ESelvaItemCategory::Tool, ESelvaItemCategory::Battery } },
			{ TEXT("Trouvailles"), { ESelvaItemCategory::Collectible } },
		};
		return Filters;
	}

	/** Rang d'affichage d'une catégorie (sections du sac ouvert). */
	int32 CategoryRank(ESelvaItemCategory Category)
	{
		switch (Category)
		{
		case ESelvaItemCategory::Tool: return 0;
		case ESelvaItemCategory::Weapon: return 1;
		case ESelvaItemCategory::Ammo: return 2;
		case ESelvaItemCategory::Food: return 3;
		case ESelvaItemCategory::Drink: return 4;
		case ESelvaItemCategory::Medicine: return 5;
		case ESelvaItemCategory::Resource: return 6;
		case ESelvaItemCategory::Battery: return 7;
		default: return 8;
		}
	}

	FLinearColor CategoryColor(ESelvaItemCategory Category)
	{
		switch (Category)
		{
		case ESelvaItemCategory::Tool: return Hex(TEXT("#c9b27a"));
		case ESelvaItemCategory::Weapon:
		case ESelvaItemCategory::Ammo: return Hex(TEXT("#d0705a"));
		case ESelvaItemCategory::Food:
		case ESelvaItemCategory::Drink: return Hex(TEXT("#8fcb6b"));
		case ESelvaItemCategory::Medicine: return Hex(TEXT("#e8e4dc"));
		case ESelvaItemCategory::Collectible: return Hex(TEXT("#b48fd0"));
		default: return Hex(TEXT("#8a9a8c"));
		}
	}

	FString CategoryName(ESelvaItemCategory Category)
	{
		switch (Category)
		{
		case ESelvaItemCategory::Resource: return TEXT("Ressources");
		case ESelvaItemCategory::Food: return TEXT("Nourriture");
		case ESelvaItemCategory::Drink: return TEXT("Boisson");
		case ESelvaItemCategory::Medicine: return TEXT("Soins");
		case ESelvaItemCategory::Ammo: return TEXT("Munitions");
		case ESelvaItemCategory::Battery: return TEXT("Piles");
		case ESelvaItemCategory::Weapon: return TEXT("Armes");
		case ESelvaItemCategory::Collectible: return TEXT("Trouvailles");
		case ESelvaItemCategory::Tool: return TEXT("Outils");
		default: return TEXT("Divers");
		}
	}

	/** Verbe du bouton « utiliser » selon l'objet (vide : rien à faire avec Q). */
	FString UseVerb(const USelvaItemDefinition* Def, const ASelvaCharacter* Character)
	{
		if (!Def)
		{
			return FString();
		}
		if (Def->WeaponKind != ESelvaWeaponKind::None)
		{
			const USelvaCombatComponent* Combat = Character ? Character->GetCombat() : nullptr;
			return Combat && Combat->GetWeapon() == Def ? TEXT("Ranger") : TEXT("Équiper");
		}
		if (Def->FoodValue > 0.f) { return Def->Category == ESelvaItemCategory::Drink ? TEXT("Boire") : TEXT("Manger"); }
		if (Def->WaterValue > 0.f) { return TEXT("Boire"); }
		if (Def->HealValue > 0.f) { return TEXT("Se soigner"); }
		if (Def->bActivatable) { return TEXT("Utiliser"); }
		return FString();
	}
}

int32 ASelvaHUD::GetBagFilterCount()
{
	return BagFilters().Num();
}

void ASelvaHUD::GetVisibleBagSlots(const USelvaInventoryComponent* Inventory, TArray<int32>& Out) const
{
	Out.Reset();
	if (!Inventory)
	{
		return;
	}
	const TArray<FSelvaItemStack>& Slots = Inventory->GetSlots();
	const FBagFilter& Filter = BagFilters()[FMath::Clamp(BagFilter, 0, BagFilters().Num() - 1)];
	for (int32 i = 0; i < Slots.Num(); ++i)
	{
		const USelvaItemDefinition* Def = SelvaItems::Find(Slots[i].ItemId);
		const ESelvaItemCategory Category = ASelvaHUD::GetUICategory(Def);
		if (Filter.Categories.IsEmpty() || Filter.Categories.Contains(Category))
		{
			Out.Add(i);
		}
	}
	// Rangé par catégorie puis par nom : le sac « s'étale » toujours de la même façon.
	Out.StableSort([&Slots](int32 A, int32 B)
	{
		const USelvaItemDefinition* DA = SelvaItems::Find(Slots[A].ItemId);
		const USelvaItemDefinition* DB = SelvaItems::Find(Slots[B].ItemId);
		const int32 RA = DA ? CategoryRank(ASelvaHUD::GetUICategory(DA)) : 9, RB = DB ? CategoryRank(ASelvaHUD::GetUICategory(DB)) : 9;
		if (RA != RB)
		{
			return RA < RB;
		}
		const FString NA = DA ? DA->DisplayName.ToString() : Slots[A].ItemId.ToString();
		const FString NB = DB ? DB->DisplayName.ToString() : Slots[B].ItemId.ToString();
		return NA < NB;
	});
}

// ---------------------------------------------------------------------------------------
// Sac ouvert et fabrication
// ---------------------------------------------------------------------------------------

void ASelvaHUD::DrawBag(ASelvaCharacter* Character, bool bCraftTab)
{
	const float W = Canvas->ClipX;
	const float H = Canvas->ClipY;
	FillRect(Canvas, FVector2D::ZeroVector, FVector2D(W, H), FLinearColor(0.f, 0.f, 0.f, 0.6f));
	if (GlowTexture)
	{
		// Lumière douce au centre : le sac est posé devant soi.
		Image(Canvas, GlowTexture, FVector2D(W * 0.5f - 900.f * S, H * 0.5f - 600.f * S), FVector2D(1800.f, 1200.f) * S, Hex(TEXT("#3a3424"), 0.5f));
	}
	const FVector2D Size(FMath::Min(W - 80.f * S, 1480.f * S), FMath::Min(H - 80.f * S, 820.f * S));
	const FVector2D Pos((W - Size.X) * 0.5f, (H - Size.Y) * 0.5f);
	DrawPanel(Pos, Size);

	// Onglets.
	const USelvaInventoryComponent* Inventory = Character->GetInventory();
	float TabX = Pos.X + 26.f * S;
	const float TabY = Pos.Y + 18.f * S;
	for (int32 Tab = 0; Tab < 2; ++Tab)
	{
		const FString Name = Tab == 0 ? TEXT("Sac") : TEXT("Fabrication");
		const FSlateFontInfo TabFont = Font(17.f * S, true);
		const FVector2D TextSize = Measure(Name, TabFont);
		const bool bActive = (Tab == 1) == bCraftTab;
		Text(Canvas, Name, FVector2D(TabX, TabY), TabFont, bActive ? PInk : PDim);
		if (bActive)
		{
			FillRect(Canvas, FVector2D(TabX, TabY + TextSize.Y + 4.f * S), FVector2D(TextSize.X, 3.f * S), PAccent);
		}
		const FString Key = Tab == 0 ? TEXT("I") : TEXT("V");
		DrawKeyCap(Key, FVector2D(TabX + TextSize.X + 8.f * S, TabY + 4.f * S), bActive ? 0.9f : 0.45f);
		AddHit(FVector2D(TabX - 6.f * S, TabY - 4.f * S), FVector2D(TextSize.X + 46.f * S, TextSize.Y + 14.f * S), Tab == 0 ? ESelvaUIHit::TabBag : ESelvaUIHit::TabCraft);
		TabX += TextSize.X + 70.f * S;
	}

	// Charge totale, en haut à droite.
	if (Inventory)
	{
		const float Weight = Inventory->GetCurrentWeight();
		const float Max = Inventory->GetMaxWeight();
		const float Load = Max > 0.f ? Weight / Max : 0.f;
		const FLinearColor Color = Load > 0.95f ? PBad : Load > 0.6f ? PWarn : PInk;
		const float BarW = 220.f * S;
		const FVector2D BarPos(Pos.X + Size.X - 26.f * S - BarW, Pos.Y + 44.f * S);
		Text(Canvas, FString::Printf(TEXT("%.1f / %.0f kg"), Weight, Max), BarPos + FVector2D(BarW, -8.f * S), Font(14.f * S, true), Color, FVector2D(1.f, 1.f));
		Text(Canvas, Load > 0.6f ? FString::Printf(TEXT("Tu marches %d %% moins vite"), FMath::RoundToInt((1.f - Inventory->GetSpeedFactor()) * 100.f)) : TEXT("Charge"),
			BarPos + FVector2D(0.f, -8.f * S), Font(10.f * S), Load > 0.6f ? Color : PMuted, FVector2D(0.f, 1.f));
		RoundRect(Canvas, BarPos, FVector2D(BarW, 6.f * S), 3.f * S, FLinearColor(1.f, 1.f, 1.f, 0.1f));
		RoundRect(Canvas, BarPos, FVector2D(BarW * FMath::Clamp(Load, 0.f, 1.f), 6.f * S), 3.f * S, Color);
		FillRect(Canvas, BarPos + FVector2D(BarW * 0.6f, -2.f * S), FVector2D(1.f * S, 10.f * S), WithAlpha(PMuted, 0.7f));
	}
	FillRect(Canvas, Pos + FVector2D(20.f * S, 70.f * S), FVector2D(Size.X - 40.f * S, 1.f * S), PLine1);

	const FVector2D ContentPos = Pos + FVector2D(26.f * S, 86.f * S);
	const FVector2D ContentSize(Size.X - 52.f * S, Size.Y - 86.f * S - 56.f * S);
	if (bCraftTab)
	{
		DrawCraftContent(Character, ContentPos, ContentSize);
	}
	else
	{
		DrawBagContent(Character, ContentPos, ContentSize);
	}

	// Aide en bas du panneau.
	const FString Help = bCraftTab
		? TEXT("Clic : choisir   E : fabriquer   I : sac   V : fermer")
		: TEXT("Clic : choisir   Q : utiliser / équiper   X : jeter   Molette : parcourir   I : fermer");
	DrawPromptLine(Help, FVector2D(Pos.X + Size.X * 0.5f, Pos.Y + Size.Y - 28.f * S), 0.8f);
}

void ASelvaHUD::DrawBagContent(ASelvaCharacter* Character, const FVector2D& Pos, const FVector2D& Size)
{
	const USelvaInventoryComponent* Inventory = Character->GetInventory();
	if (!Inventory)
	{
		return;
	}
	const TArray<FSelvaItemStack>& Slots = Inventory->GetSlots();
	float MouseX = 0.f, MouseY = 0.f;
	const bool bMouse = GetOwningPlayerController() && GetOwningPlayerController()->GetMousePosition(MouseX, MouseY);
	const FVector2D Mouse(MouseX, MouseY);

	// Filtres à gauche.
	const float FilterW = 170.f * S;
	float Y = Pos.Y;
	for (int32 i = 0; i < BagFilters().Num(); ++i)
	{
		const FBagFilter& Filter = BagFilters()[i];
		int32 Count = 0;
		for (const FSelvaItemStack& Stack : Slots)
		{
			const USelvaItemDefinition* Def = SelvaItems::Find(Stack.ItemId);
			if (Filter.Categories.IsEmpty() || (Def && Filter.Categories.Contains(ASelvaHUD::GetUICategory(Def))))
			{
				++Count;
			}
		}
		const FVector2D RowPos(Pos.X, Y);
		const FVector2D RowSize(FilterW, 34.f * S);
		const bool bActive = i == BagFilter;
		const bool bHover = bMouse && FBox2D(RowPos, RowPos + RowSize).IsInside(Mouse);
		if (bActive || bHover)
		{
			RoundRect(Canvas, RowPos, RowSize, 5.f * S, bActive ? Hex(TEXT("#d9a441"), 0.16f) : Hex(TEXT("#ffffff"), 0.05f));
		}
		if (bActive)
		{
			FillRect(Canvas, RowPos + FVector2D(0.f, 7.f * S), FVector2D(3.f * S, RowSize.Y - 14.f * S), PAccent);
		}
		Text(Canvas, Filter.Name, RowPos + FVector2D(14.f * S, RowSize.Y * 0.5f), Font(12.f * S, bActive), Count > 0 ? PInk : PDim, FVector2D(0.f, 0.5f));
		Text(Canvas, FString::FromInt(Count), RowPos + FVector2D(RowSize.X - 10.f * S, RowSize.Y * 0.5f), Font(10.f * S), PDim, FVector2D(1.f, 0.5f));
		AddHit(RowPos, RowSize, ESelvaUIHit::Filter, i);
		Y += RowSize.Y + 4.f * S;
	}

	// Grille au centre, par sections de catégorie.
	const float DetailW = 380.f * S;
	const FVector2D GridPos(Pos.X + FilterW + 26.f * S, Pos.Y);
	const float GridW = Size.X - FilterW - 26.f * S - DetailW - 26.f * S;
	const float TileSize = 104.f * S;
	const float Gap = 10.f * S;
	const int32 Columns = FMath::Max(1, FMath::FloorToInt((GridW + Gap) / (TileSize + Gap)));
	TArray<int32> Visible;
	GetVisibleBagSlots(Inventory, Visible);
	const AGameStateBase* GS = GetWorld()->GetGameState();
	const float ServerNow = GS ? GS->GetServerWorldTimeSeconds() : GetWorld()->GetTimeSeconds();
	const int32 Selected = Inventory->GetSelectedSlot();
	int32 Hovered = INDEX_NONE;
	float GY = GridPos.Y;
	int32 Column = 0;
	const float GridBottom = Pos.Y + Size.Y;
	// Grille continue, rangée par catégorie (le filtre à gauche isole une catégorie) ; un liseré de
	// couleur sous chaque tuile rappelle sa catégorie.
	for (int32 Slot : Visible)
	{
		const FSelvaItemStack& Stack = Slots[Slot];
		const USelvaItemDefinition* Def = SelvaItems::Find(Stack.ItemId);
		if (GY + TileSize > GridBottom)
		{
			break; // plus de place : le reste se voit avec un filtre
		}
		const FVector2D TilePos(GridPos.X + Column * (TileSize + Gap), GY);
		const bool bHover = bMouse && FBox2D(TilePos, TilePos + FVector2D(TileSize)).IsInside(Mouse);
		if (bHover)
		{
			Hovered = Slot;
		}
		const bool bSel = Slot == Selected;
		RoundRect(Canvas, TilePos, FVector2D(TileSize), 7.f * S, bSel ? Hex(TEXT("#d9a441"), 0.9f) : PLine1);
		RoundRect(Canvas, TilePos + FVector2D(1.5f * S), FVector2D(TileSize - 3.f * S), 6.f * S, bHover ? PTileHover : PTile);
		FillRect(Canvas, TilePos + FVector2D(14.f * S, TileSize - 4.f * S), FVector2D(TileSize - 28.f * S, 2.f * S), WithAlpha(CategoryColor(ASelvaHUD::GetUICategory(Def)), 0.8f));
		DrawItemIcon(Stack, TilePos + FVector2D(TileSize * 0.5f, TileSize * 0.42f), TileSize * 0.42f);
		FString Name = Def ? Def->DisplayName.ToString() : Stack.ItemId.ToString();
		const FSlateFontInfo NameFont = Font(9.f * S);
		while (Name.Len() > 4 && Measure(Name, NameFont).X > TileSize - 12.f * S)
		{
			Name = Name.LeftChop(2) + TEXT("…");
			Name.RemoveAt(Name.Len() - 2);
		}
		Text(Canvas, Name, TilePos + FVector2D(TileSize * 0.5f, TileSize - 14.f * S), NameFont, PMuted, FVector2D(0.5f, 0.5f));
		if (Stack.Count > 1)
		{
			Text(Canvas, FString::Printf(TEXT("×%d"), Stack.Count), TilePos + FVector2D(TileSize - 8.f * S, 8.f * S), Font(11.f * S, true), PInk, FVector2D(1.f, 0.f));
		}
		if (Def && Def->bStarterGear)
		{
			Circle(Canvas, TilePos + FVector2D(11.f * S, 11.f * S), 3.5f * S, PAccent, 10); // kit de départ
		}
		if (Stack.SpoilAt > 0.f && Stack.SpoilAt - ServerNow < 300.f)
		{
			Circle(Canvas, TilePos + FVector2D(11.f * S, TileSize - 30.f * S), 3.5f * S, PBad, 10); // bientôt avarié
		}
		AddHit(TilePos, FVector2D(TileSize), ESelvaUIHit::Item, Slot);
		if (++Column >= Columns)
		{
			Column = 0;
			GY += TileSize + Gap;
		}
	}
	if (Visible.IsEmpty())
	{
		Text(Canvas, Slots.IsEmpty() ? TEXT("Le sac est vide.") : TEXT("Rien dans cette catégorie."), GridPos + FVector2D(GridW * 0.5f, 120.f * S),
			Font(13.f * S), PDim, FVector2D(0.5f, 0.5f));
	}

	// Détail à droite : objet survolé, sinon objet choisi.
	const FVector2D DPos(Pos.X + Size.X - DetailW, Pos.Y);
	const FVector2D DSize(DetailW, Size.Y);
	RoundRect(Canvas, DPos, DSize, 8.f * S, Hex(TEXT("#0c0e0a"), 0.6f));
	const int32 Shown = Hovered != INDEX_NONE ? Hovered : (Slots.IsValidIndex(Selected) ? Selected : INDEX_NONE);
	if (Shown == INDEX_NONE)
	{
		Text(Canvas, TEXT("Choisis un objet"), DPos + DSize * 0.5f, Font(12.f * S), PDim, FVector2D(0.5f, 0.5f));
		return;
	}
	const FSelvaItemStack& Stack = Slots[Shown];
	const USelvaItemDefinition* Def = SelvaItems::Find(Stack.ItemId);
	float DY = DPos.Y + 22.f * S;
	const float DX = DPos.X + 22.f * S;
	const float DW = DetailW - 44.f * S;
	RoundRect(Canvas, FVector2D(DX, DY), FVector2D(84.f * S), 8.f * S, PTile);
	DrawItemIcon(Stack, FVector2D(DX + 42.f * S, DY + 42.f * S), 46.f * S);
	Text(Canvas, Def ? Def->DisplayName.ToString() : Stack.ItemId.ToString(), FVector2D(DX + 100.f * S, DY + 6.f * S), Font(16.f * S, true), PInk);
	Text(Canvas, CategoryName(ASelvaHUD::GetUICategory(Def)), FVector2D(DX + 100.f * S, DY + 36.f * S), Font(10.f * S), PAccent);
	if (Def && Def->bStarterGear)
	{
		Text(Canvas, TEXT("Kit de départ : jamais perdu"), FVector2D(DX + 100.f * S, DY + 56.f * S), Font(9.f * S), PMuted);
	}
	else if (Def && Def->bKeptOnDeath)
	{
		Text(Canvas, TEXT("Gardé à la mort"), FVector2D(DX + 100.f * S, DY + 56.f * S), Font(9.f * S), PMuted);
	}
	DY += 104.f * S;
	if (Def)
	{
		for (const FString& L : Wrap(Def->Description.ToString(), Font(11.f * S), DW))
		{
			Text(Canvas, L, FVector2D(DX, DY), Font(11.f * S), PMuted);
			DY += 19.f * S;
		}
		DY += 10.f * S;
	}
	auto Row = [&](const FString& Label, const FString& Value, const FLinearColor& Color)
	{
		Text(Canvas, Label, FVector2D(DX, DY), Font(11.f * S), PDim);
		Text(Canvas, Value, FVector2D(DX + DW, DY), Font(11.f * S, true), Color, FVector2D(1.f, 0.f));
		DY += 22.f * S;
	};
	Row(TEXT("Quantité"), FString::FromInt(Stack.Count), PInk);
	if (Def)
	{
		Row(TEXT("Poids"), FString::Printf(TEXT("%.2f kg  (total %.1f kg)"), Def->Weight, Def->Weight * Stack.Count), PInk);
		if (Def->FoodValue > 0.f) { Row(TEXT("Faim"), FString::Printf(TEXT("+%.0f"), Def->FoodValue), PGood); }
		if (Def->WaterValue > 0.f) { Row(TEXT("Soif"), FString::Printf(TEXT("+%.0f"), Def->WaterValue), PGood); }
		if (Def->HealValue > 0.f) { Row(TEXT("Vie"), FString::Printf(TEXT("+%.0f"), Def->HealValue), PGood); }
		if (Def->WeaponKind == ESelvaWeaponKind::Melee) { Row(TEXT("Dégâts"), FString::Printf(TEXT("%.0f"), Def->MeleeDamage), PInk); }
		if (Def->IsCookable()) { Row(TEXT("Cuisson"), FString::Printf(TEXT("%.0f s au feu"), Def->CookSeconds), PInk); }
	}
	if (Stack.SpoilAt > 0.f)
	{
		const int32 Minutes = FMath::Max(0, FMath::CeilToInt((Stack.SpoilAt - ServerNow) / 60.f));
		Row(TEXT("Pourrit dans"), FString::Printf(TEXT("%d min"), Minutes), Minutes <= 5 ? PBad : PWarn);
	}
	else if (Def && Def->Category == ESelvaItemCategory::Food && Def->bSpoils == false && Def->IsCookable() == false)
	{
		Row(TEXT("Conservation"), TEXT("se garde"), PGood);
	}

	// Boutons (objet choisi seulement : on clique d'abord la tuile).
	if (Shown != Selected)
	{
		Text(Canvas, TEXT("Clique pour choisir cet objet"), FVector2D(DX, DPos.Y + DSize.Y - 40.f * S), Font(10.f * S), PDim);
		return;
	}
	float BY = DPos.Y + DSize.Y - 22.f * S - 44.f * S;
	auto Button = [&](const FString& Key, const FString& Label, bool bEnabled, ESelvaUIHit Hit, float X, float BW)
	{
		const FVector2D BP(X, BY);
		const FVector2D BS(BW, 44.f * S);
		const bool bHover = bEnabled && bMouse && FBox2D(BP, BP + BS).IsInside(Mouse);
		RoundRect(Canvas, BP, BS, 6.f * S, !bEnabled ? Hex(TEXT("#ffffff"), 0.04f) : bHover ? Hex(TEXT("#d9a441"), 0.95f) : Hex(TEXT("#d9a441"), 0.22f));
		float KX = BP.X + 12.f * S;
		if (!Key.IsEmpty())
		{
			KX += DrawKeyCap(Key, FVector2D(KX, BP.Y + 11.f * S), bEnabled ? 1.f : 0.35f) + 8.f * S;
		}
		Text(Canvas, Label, FVector2D(KX, BP.Y + BS.Y * 0.5f), Font(12.f * S, true), !bEnabled ? PDim : bHover ? Hex(TEXT("#15170f")) : PInk, FVector2D(0.f, 0.5f));
		if (bEnabled)
		{
			AddHit(BP, BS, Hit);
		}
	};
	const FString Verb = UseVerb(Def, Character);
	const bool bInspect = Def && Def->bInspectable;
	const bool bCanDrop = Def && !Def->bStarterGear;
	const float Half = (DW - 10.f * S) * 0.5f;
	Button(TEXT("Q"), Verb.IsEmpty() ? TEXT("Utiliser") : Verb, !Verb.IsEmpty(), ESelvaUIHit::ButtonUse, DX, Half);
	Button(TEXT("X"), bCanDrop ? TEXT("Jeter") : TEXT("Kit de départ"), bCanDrop, ESelvaUIHit::ButtonDrop, DX + Half + 10.f * S, Half);
	if (bInspect)
	{
		BY -= 54.f * S;
		Button(FString(), TEXT("Examiner"), true, ESelvaUIHit::ButtonInspect, DX, DW);
	}
}

void ASelvaHUD::HitTestCraft(const FVector2D& Point, int32& OutRow, bool& bOutButton) const
{
	OutRow = INDEX_NONE;
	bOutButton = CraftButtonRect.bIsValid && CraftButtonRect.IsInside(Point);
	if (bOutButton)
	{
		return;
	}
	for (int32 Index = 0; Index < CraftRowRects.Num(); ++Index)
	{
		if (CraftRowRects[Index].bIsValid && CraftRowRects[Index].IsInside(Point))
		{
			OutRow = Index;
			return;
		}
	}
}

void ASelvaHUD::DrawCraftContent(ASelvaCharacter* Character, const FVector2D& Pos, const FVector2D& Size)
{
	const USelvaCraftingComponent* Crafting = Character->GetCrafting();
	const USelvaInventoryComponent* Inventory = Character->GetInventory();
	if (!Crafting || !Inventory)
	{
		return;
	}
	TArray<const USelvaCraftRecipe*> Recipes;
	Crafting->GetMenuRecipes(Recipes);
	const int32 Selected = Crafting->GetSelectedIndex();
	CraftRowRects.SetNum(Recipes.Num());

	// Liste à gauche, en colonnes si besoin, groupée par catégorie.
	const float ListW = Size.X * 0.5f;
	const float RowH = 30.f * S;
	const float ColW = (ListW - 16.f * S) * 0.5f;
	float X = Pos.X, Y = Pos.Y;
	int32 LastCategory = -1;
	const float Bottom = Pos.Y + Size.Y;
	for (int32 Index = 0; Index < Recipes.Num(); ++Index)
	{
		CraftRowRects[Index] = FBox2D(ForceInit);
		const USelvaCraftRecipe* Recipe = Recipes[Index];
		if (static_cast<int32>(Recipe->Category) != LastCategory)
		{
			if (Y + 26.f * S + RowH > Bottom)
			{
				X += ColW + 16.f * S;
				Y = Pos.Y;
			}
			LastCategory = static_cast<int32>(Recipe->Category);
			Y += LastCategory >= 0 && Y > Pos.Y ? 8.f * S : 0.f;
			Text(Canvas, Upper(SelvaCrafting::GetCategoryName(Recipe->Category)), FVector2D(X, Y), Font(9.f * S, true), PDim);
			Y += 20.f * S;
		}
		if (Y + RowH > Bottom)
		{
			X += ColW + 16.f * S;
			Y = Pos.Y;
		}
		if (X > Pos.X + ListW)
		{
			break;
		}
		const ESelvaCraftCheck State = SelvaCrafting::Check(Recipe, Inventory);
		const bool bSel = Index == Selected;
		const FVector2D RowPos(X, Y);
		const FVector2D RowSize(ColW, RowH - 3.f * S);
		if (bSel)
		{
			RoundRect(Canvas, RowPos, RowSize, 5.f * S, Hex(TEXT("#d9a441"), 0.18f));
			FillRect(Canvas, RowPos + FVector2D(0.f, 6.f * S), FVector2D(3.f * S, RowSize.Y - 12.f * S), PAccent);
		}
		// Pastille : vert = faisable, orange = trop lourd, gris = il manque des ingrédients.
		const FLinearColor DotColor = State == ESelvaCraftCheck::Ok ? PGood : State == ESelvaCraftCheck::TooHeavy ? PWarn : Hex(TEXT("#ffffff"), 0.15f);
		Circle(Canvas, RowPos + FVector2D(16.f * S, RowSize.Y * 0.5f), 4.f * S, DotColor, 10);
		Text(Canvas, Recipe->GetName(), RowPos + FVector2D(30.f * S, RowSize.Y * 0.5f), Font(12.f * S, bSel), State == ESelvaCraftCheck::Ok ? PInk : PDim, FVector2D(0.f, 0.5f));
		CraftRowRects[Index] = FBox2D(RowPos, RowPos + RowSize);
		Y += RowH;
	}

	// Détail à droite.
	const USelvaCraftRecipe* Recipe = Recipes.IsValidIndex(Selected) ? Recipes[Selected] : nullptr;
	const FVector2D DPos(Pos.X + ListW + 30.f * S, Pos.Y);
	const FVector2D DSize(Size.X - ListW - 30.f * S, Size.Y);
	RoundRect(Canvas, DPos, DSize, 8.f * S, Hex(TEXT("#0c0e0a"), 0.6f));
	if (!Recipe)
	{
		return;
	}
	const float DX = DPos.X + 26.f * S;
	const float DW = DSize.X - 52.f * S;
	float DY = DPos.Y + 22.f * S;
	const USelvaItemDefinition* Result = SelvaItems::Find(Recipe->ResultId);
	if (Result)
	{
		FSelvaItemStack Fake;
		Fake.ItemId = Result->ItemId;
		RoundRect(Canvas, FVector2D(DX, DY), FVector2D(72.f * S), 8.f * S, PTile);
		DrawItemIcon(Fake, FVector2D(DX + 36.f * S, DY + 36.f * S), 40.f * S);
	}
	Text(Canvas, Recipe->GetName(), FVector2D(DX + 88.f * S, DY + 4.f * S), Font(18.f * S, true), PInk);
	Text(Canvas, SelvaCrafting::GetCategoryName(Recipe->Category), FVector2D(DX + 88.f * S, DY + 38.f * S), Font(10.f * S), PAccent);
	DY += 92.f * S;
	for (const FString& L : Wrap(Recipe->GetDescriptionText(), Font(11.f * S), DW))
	{
		Text(Canvas, L, FVector2D(DX, DY), Font(11.f * S), PMuted);
		DY += 19.f * S;
	}
	DY += 14.f * S;
	Text(Canvas, TEXT("IL FAUT"), FVector2D(DX, DY), Font(9.f * S, true), PDim);
	DY += 22.f * S;
	TArray<FString> Missing;
	auto Ingredient = [&](const FString& Name, int32 Have, int32 Need, const FSelvaItemStack* IconStack)
	{
		const bool bEnough = Have >= Need;
		if (!bEnough)
		{
			Missing.Add(FString::Printf(TEXT("%s ×%d"), *Name.ToLower(), Need - Have));
		}
		RoundRect(Canvas, FVector2D(DX, DY), FVector2D(DW, 36.f * S), 5.f * S, Hex(TEXT("#ffffff"), 0.035f));
		if (IconStack)
		{
			DrawItemIcon(*IconStack, FVector2D(DX + 20.f * S, DY + 18.f * S), 22.f * S);
		}
		Text(Canvas, Name, FVector2D(DX + 42.f * S, DY + 18.f * S), Font(12.f * S), PInk, FVector2D(0.f, 0.5f));
		Text(Canvas, FString::Printf(TEXT("%d / %d"), FMath::Min(Have, 999), Need), FVector2D(DX + DW - 12.f * S, DY + 18.f * S), Font(12.f * S, true),
			bEnough ? PGood : PBad, FVector2D(1.f, 0.5f));
		DY += 40.f * S;
	};
	for (const FSelvaItemAmount& Item : Recipe->Ingredients)
	{
		const USelvaItemDefinition* Def = SelvaItems::Find(Item.ItemId);
		FSelvaItemStack Fake;
		Fake.ItemId = Item.ItemId;
		Ingredient(Def ? Def->DisplayName.ToString() : Item.ItemId.ToString(), Inventory->CountOf(Item.ItemId), Item.Count, &Fake);
	}
	if (Recipe->LogCost > 0)
	{
		FSelvaItemStack Fake;
		Fake.ItemId = SelvaItems::Ids::Log;
		Ingredient(TEXT("Bûches (à bras ou à tes pieds)"), SelvaCrafting::GetCarriedLogs(Inventory) + SelvaCrafting::CountNearbyLogs(Character), Recipe->LogCost, &Fake);
	}
	DY += 6.f * S;
	if (Result && Recipe->PlacedActorClass)
	{
		Text(Canvas, FString::Printf(TEXT("Donne : %s, posé au sol devant toi"), *Result->DisplayName.ToString()), FVector2D(DX, DY), Font(11.f * S), PInk);
	}
	else if (Result)
	{
		Text(Canvas, FString::Printf(TEXT("Donne : %s ×%d   (%.1f kg)"), *Result->DisplayName.ToString(), Recipe->ResultCount, Result->Weight * Recipe->ResultCount),
			FVector2D(DX, DY), Font(11.f * S), PInk);
		const int32 Owned = Inventory->CountOf(Result->ItemId);
		if (Owned > 0)
		{
			Text(Canvas, FString::Printf(TEXT("Déjà dans ton sac : %d"), Owned), FVector2D(DX, DY + 20.f * S), Font(10.f * S), PDim);
		}
	}

	// Bouton « Fabriquer ».
	const ESelvaCraftCheck State = SelvaCrafting::Check(Recipe, Inventory);
	const bool bCan = State == ESelvaCraftCheck::Ok;
	const bool bFlash = GetWorld()->GetTimeSeconds() - Crafting->GetLastCraftTime() < 0.5f;
	const FVector2D BtnSize(260.f * S, 48.f * S);
	const FVector2D BtnPos(DX, DPos.Y + DSize.Y - 26.f * S - BtnSize.Y - 24.f * S);
	float MouseX = 0.f, MouseY = 0.f;
	const bool bHover = bCan && GetOwningPlayerController() && GetOwningPlayerController()->GetMousePosition(MouseX, MouseY) && FBox2D(BtnPos, BtnPos + BtnSize).IsInside(FVector2D(MouseX, MouseY));
	RoundRect(Canvas, BtnPos, BtnSize, 7.f * S, bFlash ? PGood : !bCan ? Hex(TEXT("#ffffff"), 0.05f) : bHover ? PAccent : Hex(TEXT("#d9a441"), 0.3f));
	float KX = BtnPos.X + 14.f * S;
	KX += DrawKeyCap(TEXT("E"), FVector2D(KX, BtnPos.Y + 13.f * S), bCan ? 1.f : 0.35f) + 10.f * S;
	Text(Canvas, bFlash ? TEXT("Fabriqué !") : TEXT("Fabriquer"), FVector2D(KX, BtnPos.Y + BtnSize.Y * 0.5f), Font(14.f * S, true),
		bFlash || bHover ? Hex(TEXT("#15170f")) : bCan ? PInk : PDim, FVector2D(0.f, 0.5f));
	CraftButtonRect = FBox2D(BtnPos, BtnPos + BtnSize);
	FString Reason;
	if (State == ESelvaCraftCheck::MissingIngredients)
	{
		Reason = TEXT("Il manque : ") + FString::Join(Missing, TEXT(", "));
	}
	else if (State == ESelvaCraftCheck::TooHeavy)
	{
		Reason = Result && Result->bUnique && Inventory->CountOf(Result->ItemId) > 0 ? TEXT("Tu en as déjà un") : TEXT("Trop lourd : allège ton sac");
	}
	const FString Message = Crafting->GetMessage();
	if (!Message.IsEmpty())
	{
		Text(Canvas, Message, BtnPos + FVector2D(0.f, BtnSize.Y + 8.f * S), Font(11.f * S, true), Crafting->IsMessagePositive() ? PGood : PBad);
	}
	else if (!Reason.IsEmpty())
	{
		Text(Canvas, Reason, BtnPos + FVector2D(0.f, BtnSize.Y + 8.f * S), Font(11.f * S), State == ESelvaCraftCheck::TooHeavy ? PWarn : PBad);
	}
}

// ---------------------------------------------------------------------------------------
// Livre de construction
// ---------------------------------------------------------------------------------------

void ASelvaHUD::HitTestBook(const FVector2D& Point, int32& OutTab, int32& OutRow) const
{
	OutTab = INDEX_NONE;
	OutRow = INDEX_NONE;
	for (int32 Index = 0; Index < BookTabRects.Num(); ++Index)
	{
		if (BookTabRects[Index].IsInside(Point))
		{
			OutTab = Index;
			return;
		}
	}
	for (int32 Index = 0; Index < BookRowRects.Num(); ++Index)
	{
		if (BookRowRects[Index].IsInside(Point))
		{
			OutRow = Index;
			return;
		}
	}
}

void ASelvaHUD::DrawBook(const ASelvaCharacter* Character)
{
	const float W = Canvas->ClipX;
	const float H = Canvas->ClipY;
	const APlayerController* PC = GetOwningPlayerController();
	const ISelvaResourceHolder* Holder = PC ? Cast<ISelvaResourceHolder>(PC->PlayerState) : nullptr;

	// Carnet ouvert : deux pages de papier sur une couverture de toile.
	const FLinearColor Paper = Hex(TEXT("#e4d8bc"));
	const FLinearColor PaperDark = Hex(TEXT("#d2c4a2"));
	const FLinearColor BInk = Hex(TEXT("#2b2116"));
	const FLinearColor BFaded = Hex(TEXT("#6b5a42"));
	const FLinearColor BRed = Hex(TEXT("#9a2f1c"));
	const FLinearColor BGreen = Hex(TEXT("#3f6a2a"));
	FillRect(Canvas, FVector2D::ZeroVector, FVector2D(W, H), FLinearColor(0.f, 0.f, 0.f, 0.5f));
	const FVector2D Size(FMath::Min(W - 120.f * S, 1360.f * S), FMath::Min(H - 140.f * S, 780.f * S));
	const FVector2D Pos((W - Size.X) * 0.5f, (H - Size.Y) * 0.5f + 20.f * S);
	RoundRect(Canvas, Pos - FVector2D(18.f, 18.f) * S, Size + FVector2D(36.f, 36.f) * S, 14.f * S, Hex(TEXT("#3b2a1a")));
	RoundRect(Canvas, Pos - FVector2D(10.f, 10.f) * S, Size + FVector2D(20.f, 20.f) * S, 10.f * S, Hex(TEXT("#4a3522")));
	const float PageW = Size.X * 0.5f;
	RoundRect(Canvas, Pos, FVector2D(PageW, Size.Y), 6.f * S, Paper);
	RoundRect(Canvas, Pos + FVector2D(PageW, 0.f), FVector2D(PageW, Size.Y), 6.f * S, Paper);
	// Pli central et lignes du carnet.
	FillRect(Canvas, Pos + FVector2D(PageW - 14.f * S, 0.f), FVector2D(28.f * S, Size.Y), PaperDark);
	FillRect(Canvas, Pos + FVector2D(PageW - 1.f * S, 0.f), FVector2D(2.f * S, Size.Y), Hex(TEXT("#b5a582")));
	for (float LY = Pos.Y + 96.f * S; LY < Pos.Y + Size.Y - 30.f * S; LY += 34.f * S)
	{
		FillRect(Canvas, FVector2D(Pos.X + PageW + 40.f * S, LY), FVector2D(PageW - 80.f * S, 1.f * S), Hex(TEXT("#9fb4c8"), 0.25f));
	}

	// Onglets : marque-pages de couleur au-dessus du carnet.
	static const TCHAR* TabColors[] = { TEXT("#7a8f4a"), TEXT("#8a6a3c"), TEXT("#b0532e"), TEXT("#4f7a8a"), TEXT("#6e4a6a") };
	float TabX = Pos.X + 30.f * S;
	const float TabH = 38.f * S;
	BookTabRects.SetNum(SelvaBuild::NumCategories);
	for (int32 Cat = 0; Cat < SelvaBuild::NumCategories; ++Cat)
	{
		const FString Name = SelvaBuild::GetCategoryName(static_cast<ESelvaBuildCategory>(Cat));
		const FSlateFontInfo TabFont = Font(12.f * S, true);
		const float TabW = Measure(Name, TabFont).X + 36.f * S;
		const bool bActive = Cat == Character->GetBookCategory();
		const float Lift = bActive ? 12.f * S : 0.f;
		const FVector2D TP(TabX, Pos.Y - 18.f * S - TabH + 10.f * S - Lift);
		RoundRect(Canvas, TP, FVector2D(TabW, TabH + Lift + 8.f * S), 6.f * S, Hex(TabColors[Cat % UE_ARRAY_COUNT(TabColors)], bActive ? 1.f : 0.75f));
		Text(Canvas, Name, TP + FVector2D(TabW * 0.5f, TabH * 0.5f), TabFont, bActive ? Hex(TEXT("#fbf3df")) : Hex(TEXT("#efe3c8"), 0.85f), FVector2D(0.5f, 0.5f));
		BookTabRects[Cat] = FBox2D(TP, TP + FVector2D(TabW, TabH + Lift));
		TabX += TabW + 8.f * S;
	}

	// Page de gauche : les plans de l'onglet.
	TArray<USelvaStructureRecipe*> Recipes;
	SelvaBuild::GetCategory(static_cast<ESelvaBuildCategory>(Character->GetBookCategory()), Recipes);
	const float LX = Pos.X + 44.f * S;
	const float LW = PageW - 88.f * S;
	Text(Canvas, SelvaBuild::GetCategoryName(static_cast<ESelvaBuildCategory>(Character->GetBookCategory())), FVector2D(LX, Pos.Y + 30.f * S), Font(22.f * S, true), BInk);
	FillRect(Canvas, FVector2D(LX, Pos.Y + 74.f * S), FVector2D(LW, 2.f * S), BInk);
	float Y = Pos.Y + 92.f * S;
	const float RowH = 64.f * S;
	for (int32 Index = 0; Index < Recipes.Num(); ++Index)
	{
		const USelvaStructureRecipe* Recipe = Recipes[Index];
		const bool bSel = Index == Character->GetBookIndex();
		const FVector2D RP(LX - 10.f * S, Y);
		const FVector2D RS(LW + 20.f * S, RowH - 6.f * S);
		if (bSel)
		{
			RoundRect(Canvas, RP, RS, 6.f * S, Hex(TEXT("#8a6a3c"), 0.2f));
		}
		bool bAffordable = true;
		TArray<FString> CostParts;
		for (const FSelvaResourceAmount& Cost : Recipe->GetTotalCost())
		{
			const int32 Have = Holder ? Holder->GetResourceCount(Cost.Resource) : 0;
			// Les bûches et les roches se portent par deux : on ne les compte pas comme « manquantes ».
			bAffordable &= SelvaResources::IsCarriedInHands(Cost.Resource) || Have >= Cost.Count;
			CostParts.Add(FString::Printf(TEXT("%s ×%d"), *SelvaResources::GetDisplayName(Cost.Resource), Cost.Count));
		}
		Text(Canvas, Recipe->DisplayName.ToString(), RP + FVector2D(14.f * S, 10.f * S), Font(15.f * S, true), BInk);
		Text(Canvas, FString::Join(CostParts, TEXT("   ")), RP + FVector2D(14.f * S, 36.f * S), Font(10.f * S), bAffordable ? BFaded : BRed);
		BookRowRects.Add(FBox2D(RP, RP + RS));
		Y += RowH;
	}
	if (Recipes.IsEmpty())
	{
		Text(Canvas, TEXT("Aucun plan dans cet onglet."), FVector2D(LX, Y + 10.f * S), Font(12.f * S), BFaded);
	}

	// Page de droite : le plan choisi en détail.
	const USelvaStructureRecipe* Recipe = Recipes.IsValidIndex(Character->GetBookIndex()) ? Recipes[Character->GetBookIndex()] : nullptr;
	const float RX = Pos.X + PageW + 44.f * S;
	const float RW = PageW - 88.f * S;
	if (Recipe)
	{
		Text(Canvas, Recipe->DisplayName.ToString(), FVector2D(RX, Pos.Y + 30.f * S), Font(22.f * S, true), BInk);
		float DY = Pos.Y + 92.f * S;
		for (const FString& L : Wrap(Recipe->Description.ToString(), Font(12.f * S), RW))
		{
			Text(Canvas, L, FVector2D(RX, DY + 8.f * S), Font(12.f * S), BFaded);
			DY += 34.f * S;
		}
		DY += 10.f * S;
		Text(Canvas, TEXT("MATÉRIAUX"), FVector2D(RX, DY + 8.f * S), Font(10.f * S, true), BFaded);
		DY += 34.f * S;
		for (const FSelvaResourceAmount& Cost : Recipe->GetTotalCost())
		{
			const int32 Have = Holder ? Holder->GetResourceCount(Cost.Resource) : 0;
			const bool bLog = SelvaResources::IsCarriedInHands(Cost.Resource);
			Text(Canvas, SelvaResources::GetDisplayName(Cost.Resource), FVector2D(RX + 10.f * S, DY + 8.f * S), Font(13.f * S), BInk);
			Text(Canvas, bLog ? FString::Printf(TEXT("%d  (à porter au chantier)"), Cost.Count) : FString::Printf(TEXT("%d / %d sur toi"), FMath::Min(Have, 999), Cost.Count),
				FVector2D(RX + RW, DY + 8.f * S), Font(13.f * S, true), bLog ? BInk : Have >= Cost.Count ? BGreen : BRed, FVector2D(1.f, 0.f));
			DY += 34.f * S;
		}
		DY += 10.f * S;
		FString Use;
		switch (Recipe->Function)
		{
		case ESelvaStructureFunction::Fire: Use = TEXT("Une fois monté : feu pour cuire, éclairer et se réchauffer."); break;
		case ESelvaStructureFunction::Bed: Use = TEXT("Une fois monté : repos et point de réapparition."); break;
		case ESelvaStructureFunction::Storage: Use = FString::Printf(TEXT("Une fois monté : range %d %s."), Recipe->StorageCapacity, *SelvaResources::GetDisplayName(Recipe->StorageResource).ToLower()); break;
		case ESelvaStructureFunction::Door: Use = TEXT("Une fois monté : s'ouvre et se ferme (E)."); break;
		case ESelvaStructureFunction::Chest: Use = FString::Printf(TEXT("Une fois monté : coffre commun de %.0f kg."), Recipe->ContainerCapacity); break;
		case ESelvaStructureFunction::DryingRack: Use = TEXT("Une fois monté : sèche la viande crue, qui ne pourrit plus."); break;
		case ESelvaStructureFunction::WaterCollector: Use = TEXT("Une fois monté : recueille l'eau de pluie (boire, gourde)."); break;
		case ESelvaStructureFunction::Spikes: Use = TEXT("Une fois monté : blesse les créatures au contact."); break;
		case ESelvaStructureFunction::Trap: Use = TEXT("Une fois monté : piège armé ; se réarme avec E."); break;
		default: break;
		}
		if (!Use.IsEmpty())
		{
			Text(Canvas, Use, FVector2D(RX, DY + 8.f * S), Font(11.f * S), BFaded);
			DY += 34.f * S;
		}
		Text(Canvas, TEXT("Le plan se pose gratuitement : apporte ensuite les matériaux au chantier (E)."), FVector2D(RX, Pos.Y + Size.Y - 92.f * S), Font(10.f * S), BFaded);
	}
	DrawPromptLine(TEXT("Clic gauche : poser le plan   Molette : choisir   F : onglet suivant   B : fermer"), FVector2D(W * 0.5f, Pos.Y + Size.Y + 44.f * S));
}

// ---------------------------------------------------------------------------------------
// Menu pause
// ---------------------------------------------------------------------------------------

int32 ASelvaHUD::HitTestSaveMenu(const FVector2D& Point) const
{
	for (int32 Index = 0; Index < SaveMenuRowRects.Num(); ++Index)
	{
		if (SaveMenuRowRects[Index].bIsValid && SaveMenuRowRects[Index].IsInside(Point))
		{
			return Index;
		}
	}
	return INDEX_NONE;
}

void ASelvaHUD::DrawSaveMenu(const ASelvaPlayerController* PC)
{
	const float W = Canvas->ClipX;
	const float H = Canvas->ClipY;
	const TArray<FSelvaSaveMenuRow>& Rows = PC->GetSaveMenuRows();
	FillRect(Canvas, FVector2D::ZeroVector, FVector2D(W, H), FLinearColor(0.f, 0.f, 0.f, 0.62f));

	// Colonne à gauche, façon écran de pause : titre, lignes, message.
	const float X = 120.f * S;
	Text(Canvas, TEXT("SELVA"), FVector2D(X, H * 0.2f), Font(13.f * S, true), PAccent);
	const bool bConsent = PC->IsConsentPrompt();
	Text(Canvas, bConsent ? TEXT("Voix volées") : TEXT("Pause"), FVector2D(X, H * 0.2f + 24.f * S), Font(40.f * S, true), PInk);
	float Y = H * 0.2f + 130.f * S;
	const float RowH = 46.f * S;
	const float RowW = 620.f * S;
	if (bConsent)
	{
		// La question, au-dessus des deux choix.
		for (const FString& L : Wrap(PC->GetSaveMenuMessage(), Font(13.f * S), RowW - 20.f * S))
		{
			Text(Canvas, L, FVector2D(X, Y - 40.f * S), Font(13.f * S), PMuted);
			Y += 22.f * S;
		}
		Y += 10.f * S;
	}
	else if (const ASelvaGameState* GS = ASelvaGameState::Get(this))
	{
		Text(Canvas, GS->GetClockText(), FVector2D(X, H * 0.2f + 84.f * S), Font(12.f * S), PMuted);
	}
	const int32 Selected = PC->GetSaveMenuSelected();
	const int32 Pending = PC->GetSaveMenuPendingConfirm();
	SaveMenuRowRects.SetNum(Rows.Num());
	for (int32 Index = 0; Index < Rows.Num(); ++Index)
	{
		SaveMenuRowRects[Index] = FBox2D(ForceInit);
		if (Y + RowH > H - 120.f * S)
		{
			continue; // trop de sauvegardes pour l'écran : les plus anciennes ne sont pas montrées
		}
		const FSelvaSaveMenuRow& Row = Rows[Index];
		const FVector2D RP(X - 16.f * S, Y);
		const FVector2D RS(RowW, RowH - 6.f * S);
		SaveMenuRowRects[Index] = FBox2D(RP, RP + RS);
		const bool bSel = Index == Selected;
		if (bSel)
		{
			RoundRect(Canvas, RP, RS, 6.f * S, Index == Pending ? Hex(TEXT("#e0614f"), 0.3f) : Hex(TEXT("#d9a441"), 0.18f));
			FillRect(Canvas, RP + FVector2D(0.f, 8.f * S), FVector2D(3.f * S, RS.Y - 16.f * S), Index == Pending ? PBad : PAccent);
		}
		const bool bInactive = Row.Action == FSelvaSaveMenuRow::EAction::None;
		const FString Label = Index == Pending ? Row.Label + TEXT(" : confirmer ?") : Row.Label;
		Text(Canvas, Label, RP + FVector2D(16.f * S, RS.Y * 0.5f), Font(16.f * S, bSel), bInactive ? PDim : Index == Pending ? PBad : PInk, FVector2D(0.f, 0.5f));
		if (!Row.Detail.IsEmpty())
		{
			Text(Canvas, Row.Detail, RP + FVector2D(RS.X - 14.f * S, RS.Y * 0.5f), Font(10.f * S), PMuted, FVector2D(1.f, 0.5f));
		}
		Y += RowH;
	}
	if (!PC->GetSaveMenuMessage().IsEmpty() && !bConsent)
	{
		Text(Canvas, PC->GetSaveMenuMessage(), FVector2D(X, Y + 16.f * S), Font(11.f * S), Pending != INDEX_NONE ? PBad : PMuted);
	}
	DrawPromptLine(bConsent ? TEXT("Haut / Bas : choisir   Entrée : valider   Échap : refuser") : TEXT("Haut / Bas : choisir   Entrée : valider   Échap : reprendre"), FVector2D(X + RowW * 0.5f - 16.f * S, H - 70.f * S), 0.8f);
}
