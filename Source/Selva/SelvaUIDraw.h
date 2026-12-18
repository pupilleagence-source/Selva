// Selva - petits outils de dessin de l'interface (Canvas du HUD), sans aucun asset.
//
// Tout ce que dessine ASelvaHUD passe par ici : texte en police vectorielle du moteur (Roboto,
// livrée avec Unreal, nette à toutes les tailles), rectangles arrondis, cercles, anneaux, traits
// épais, polygones remplis (triangles) et deux dégradés radiaux générés en mémoire (vignette,
// halo doux). Les couleurs sont données en valeurs d'écran (hexadécimal sRGB, converties en linéaire),
// comme le reste du HUD.

#pragma once

#include "CoreMinimal.h"
#include "Fonts/SlateFontInfo.h"
#include "Engine/EngineTypes.h"

class UCanvas;
class UTexture2D;

namespace SelvaUI
{
	/** Couleur d'écran depuis « #rrggbb » ou « #rrggbbaa » (sRGB, convertie en linéaire pour le Canvas). */
	SELVA_API FLinearColor Hex(const TCHAR* InHex, float Alpha = 1.f);
	SELVA_API FLinearColor WithAlpha(const FLinearColor& Color, float Alpha);

	/** Police du moteur (Roboto) à la taille donnée (points). */
	SELVA_API FSlateFontInfo Font(float Size, bool bBold = false);

	/** Majuscules, accents compris (« Matériaux » -> « MATÉRIAUX »). */
	SELVA_API FString Upper(const FString& Text);

	/** Taille du texte en pixels. */
	SELVA_API FVector2D Measure(const FString& Text, const FSlateFontInfo& Font);

	/** Texte ; Align.X 0 = gauche, 0,5 = centré, 1 = droite (idem Align.Y en hauteur). */
	SELVA_API void Text(UCanvas* Canvas, const FString& Text, const FVector2D& Pos, const FSlateFontInfo& Font,
		const FLinearColor& Color, const FVector2D& Align = FVector2D::ZeroVector, bool bShadow = false);

	/** Coupe un texte en lignes d'au plus MaxWidth pixels. */
	SELVA_API TArray<FString> Wrap(const FString& Text, const FSlateFontInfo& Font, float MaxWidth);

	SELVA_API void FillRect(UCanvas* Canvas, const FVector2D& Pos, const FVector2D& Size, const FLinearColor& Color);
	SELVA_API void RoundRect(UCanvas* Canvas, const FVector2D& Pos, const FVector2D& Size, float Radius, const FLinearColor& Color);
	/** Contour de rectangle (épaisseur vers l'intérieur). */
	SELVA_API void Frame(UCanvas* Canvas, const FVector2D& Pos, const FVector2D& Size, float Thickness, const FLinearColor& Color);
	SELVA_API void Circle(UCanvas* Canvas, const FVector2D& Center, float Radius, const FLinearColor& Color, int32 Segments = 24);
	/** Anneau ou arc : angles en degrés, 0 = haut, sens horaire. */
	SELVA_API void Ring(UCanvas* Canvas, const FVector2D& Center, float Radius, float Thickness, const FLinearColor& Color,
		float StartDeg = 0.f, float SweepDeg = 360.f, int32 Segments = 40);
	/** Trait épais (quadrilatère). */
	SELVA_API void Line(UCanvas* Canvas, const FVector2D& A, const FVector2D& B, float Thickness, const FLinearColor& Color);
	/** Ligne brisée ; bRoundJoints pose un disque à chaque sommet (traits épais sans trous). */
	SELVA_API void Polyline(UCanvas* Canvas, const TArray<FVector2D>& Points, float Thickness, const FLinearColor& Color, bool bClosed = false, bool bRoundJoints = true);
	/** Ligne en tirets (longueurs en pixels). */
	SELVA_API void Dashed(UCanvas* Canvas, const TArray<FVector2D>& Points, float Thickness, const FLinearColor& Color, float Dash, float Gap);
	/** Polygone convexe (éventail). */
	SELVA_API void ConvexPoly(UCanvas* Canvas, const TArray<FVector2D>& Points, const FLinearColor& Color);
	/** Liste de triangles déjà calculés (Indices par 3 dans Points). */
	SELVA_API void Triangles(UCanvas* Canvas, const TArray<FVector2D>& Points, const TArray<int32>& Indices, const FLinearColor& Color);
	/** Image étirée et teintée (dégradés ci-dessous). */
	SELVA_API void Image(UCanvas* Canvas, UTexture2D* Texture, const FVector2D& Pos, const FVector2D& Size, const FLinearColor& Tint);

	/**
	 * Triangulation d'un polygone simple (oreilles), indices dans Points. Fonctionne pour les
	 * polygones concaves dans les deux sens de parcours.
	 */
	SELVA_API void Triangulate(const TArray<FVector2D>& Points, TArray<int32>& OutIndices);

	/** Lissage Catmull-Rom (centripète) ; Steps points par segment. */
	SELVA_API TArray<FVector2D> CatmullRom(const TArray<FVector2D>& Points, bool bClosed, int32 Steps = 8);

	/**
	 * Dégradé radial carré 128 x 128 généré en mémoire : bInverted = transparent au centre et opaque
	 * au bord (vignette), sinon opaque au centre (halo). Garder une référence (UPROPERTY) dessus.
	 */
	SELVA_API UTexture2D* MakeRadialTexture(bool bInverted);
}
