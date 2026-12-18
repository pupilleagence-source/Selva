// Selva - outils de dessin de l'interface.

#include "SelvaUIDraw.h"

#include "CanvasItem.h"
#include "CanvasTypes.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/Font.h"
#include "Engine/Texture2D.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Rendering/SlateRenderer.h"
#include "Styling/CoreStyle.h"
#include "TextureResource.h"

namespace SelvaUI
{
	FLinearColor Hex(const TCHAR* InHex, float Alpha)
	{
		// Couleur d'écran (sRGB) : le Canvas travaille en linéaire et corrige le gamma à l'affichage.
		FLinearColor Color = FLinearColor::FromSRGBColor(FColor::FromHex(InHex));
		Color.A *= Alpha;
		return Color;
	}

	FLinearColor WithAlpha(const FLinearColor& Color, float Alpha)
	{
		return FLinearColor(Color.R, Color.G, Color.B, Color.A * Alpha);
	}

	FSlateFontInfo Font(float Size, bool bBold)
	{
		// Police Roboto du moteur (UFont composite, mise en cache à l'exécution) : c'est elle que le
		// Canvas sait dessiner ; elle est toujours livrée (police « petite » du moteur).
		const int32 Points = FMath::Max(1, FMath::RoundToInt(Size));
		if (UFont* EngineFont = GEngine ? GEngine->GetSmallFont() : nullptr; EngineFont && EngineFont->FontCacheType == EFontCacheType::Runtime)
		{
			return FSlateFontInfo(EngineFont, Points, bBold ? FName(TEXT("Bold")) : FName(TEXT("Regular")));
		}
		return FCoreStyle::GetDefaultFontStyle(bBold ? TEXT("Bold") : TEXT("Regular"), Points);
	}

	FString Upper(const FString& Text)
	{
		FString Out = Text.ToUpper();
		static const TCHAR* From = TEXT("éèêëàâäîïôöùûüçœæ");
		static const TCHAR* To = TEXT("ÉÈÊËÀÂÄÎÏÔÖÙÛÜÇŒÆ");
		for (TCHAR& C : Out)
		{
			for (int32 i = 0; From[i]; ++i)
			{
				if (C == From[i])
				{
					C = To[i];
					break;
				}
			}
		}
		return Out;
	}

	FVector2D Measure(const FString& Text, const FSlateFontInfo& Font)
	{
		if (Text.IsEmpty())
		{
			return FVector2D(0.f, Font.Size * 1.33f);
		}
		if (FSlateApplication::IsInitialized())
		{
			const TSharedRef<FSlateFontMeasure> Measure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
			return FVector2D(Measure->Measure(Text, Font));
		}
		return FVector2D(Text.Len() * Font.Size * 0.62f, Font.Size * 1.33f); // sans Slate : estimation
	}

	void Text(UCanvas* Canvas, const FString& String, const FVector2D& Pos, const FSlateFontInfo& Font, const FLinearColor& Color,
		const FVector2D& Align, bool bShadow)
	{
		if (!Canvas || String.IsEmpty() || Color.A <= 0.001f)
		{
			return;
		}
		FVector2D Where = Pos;
		if (!Align.IsZero())
		{
			Where -= Measure(String, Font) * Align;
		}
		FCanvasTextItem Item(FVector2D(FMath::RoundToFloat(Where.X), FMath::RoundToFloat(Where.Y)), FText::FromString(String), Font, Color);
		if (bShadow)
		{
			Item.EnableShadow(FLinearColor(0.f, 0.f, 0.f, 0.75f * Color.A), FVector2D(1.f, 1.f));
		}
		Canvas->DrawItem(Item);
	}

	TArray<FString> Wrap(const FString& String, const FSlateFontInfo& Font, float MaxWidth)
	{
		TArray<FString> Paragraphs, Lines;
		String.ParseIntoArray(Paragraphs, TEXT("\n"), false);
		for (const FString& Paragraph : Paragraphs)
		{
			TArray<FString> Words;
			Paragraph.ParseIntoArrayWS(Words);
			FString Current;
			for (const FString& Word : Words)
			{
				const FString Candidate = Current.IsEmpty() ? Word : Current + TEXT(" ") + Word;
				if (!Current.IsEmpty() && Measure(Candidate, Font).X > MaxWidth)
				{
					Lines.Add(Current);
					Current = Word;
				}
				else
				{
					Current = Candidate;
				}
			}
			Lines.Add(Current);
		}
		return Lines;
	}

	// --- Formes -------------------------------------------------------------------------------

	static FCanvasUVTri MakeTri(const FVector2D& A, const FVector2D& B, const FVector2D& C, const FLinearColor& Color)
	{
		FCanvasUVTri Tri;
		Tri.V0_Pos = A; Tri.V1_Pos = B; Tri.V2_Pos = C;
		Tri.V0_UV = Tri.V1_UV = Tri.V2_UV = FVector2D::ZeroVector;
		Tri.V0_Color = Tri.V1_Color = Tri.V2_Color = Color;
		return Tri;
	}

	static void Flush(UCanvas* Canvas, const TArray<FCanvasUVTri>& Tris)
	{
		if (!Canvas || Tris.IsEmpty())
		{
			return;
		}
		FCanvasTriangleItem Item(Tris, GWhiteTexture);
		Item.BlendMode = SE_BLEND_Translucent;
		Canvas->DrawItem(Item);
	}

	void FillRect(UCanvas* Canvas, const FVector2D& Pos, const FVector2D& Size, const FLinearColor& Color)
	{
		if (!Canvas || Color.A <= 0.001f || Size.X <= 0.f || Size.Y <= 0.f)
		{
			return;
		}
		FCanvasTileItem Item(Pos, Size, Color);
		Item.BlendMode = SE_BLEND_Translucent;
		Canvas->DrawItem(Item);
	}

	static void AddFan(TArray<FCanvasUVTri>& Tris, const FVector2D& Center, float Radius, float StartRad, float EndRad, int32 Segments, const FLinearColor& Color)
	{
		for (int32 i = 0; i < Segments; ++i)
		{
			const float A0 = FMath::Lerp(StartRad, EndRad, static_cast<float>(i) / Segments);
			const float A1 = FMath::Lerp(StartRad, EndRad, static_cast<float>(i + 1) / Segments);
			Tris.Add(MakeTri(Center, Center + FVector2D(FMath::Cos(A0), FMath::Sin(A0)) * Radius, Center + FVector2D(FMath::Cos(A1), FMath::Sin(A1)) * Radius, Color));
		}
	}

	static void AddQuad(TArray<FCanvasUVTri>& Tris, const FVector2D& A, const FVector2D& B, const FVector2D& C, const FVector2D& D, const FLinearColor& Color)
	{
		Tris.Add(MakeTri(A, B, C, Color));
		Tris.Add(MakeTri(A, C, D, Color));
	}

	void RoundRect(UCanvas* Canvas, const FVector2D& Pos, const FVector2D& Size, float Radius, const FLinearColor& Color)
	{
		if (!Canvas || Color.A <= 0.001f)
		{
			return;
		}
		const float R = FMath::Clamp(Radius, 0.f, FMath::Min(Size.X, Size.Y) * 0.5f);
		if (R < 0.5f)
		{
			FillRect(Canvas, Pos, Size, Color);
			return;
		}
		TArray<FCanvasUVTri> Tris;
		const FVector2D P0 = Pos, P1 = Pos + Size;
		// Croix centrale (3 bandes) puis 4 coins.
		AddQuad(Tris, FVector2D(P0.X + R, P0.Y), FVector2D(P1.X - R, P0.Y), FVector2D(P1.X - R, P1.Y), FVector2D(P0.X + R, P1.Y), Color);
		AddQuad(Tris, FVector2D(P0.X, P0.Y + R), FVector2D(P0.X + R, P0.Y + R), FVector2D(P0.X + R, P1.Y - R), FVector2D(P0.X, P1.Y - R), Color);
		AddQuad(Tris, FVector2D(P1.X - R, P0.Y + R), FVector2D(P1.X, P0.Y + R), FVector2D(P1.X, P1.Y - R), FVector2D(P1.X - R, P1.Y - R), Color);
		const int32 Seg = FMath::Clamp(FMath::RoundToInt(R * 0.6f), 3, 10);
		AddFan(Tris, FVector2D(P0.X + R, P0.Y + R), R, PI, 1.5f * PI, Seg, Color);
		AddFan(Tris, FVector2D(P1.X - R, P0.Y + R), R, 1.5f * PI, 2.f * PI, Seg, Color);
		AddFan(Tris, FVector2D(P1.X - R, P1.Y - R), R, 0.f, 0.5f * PI, Seg, Color);
		AddFan(Tris, FVector2D(P0.X + R, P1.Y - R), R, 0.5f * PI, PI, Seg, Color);
		Flush(Canvas, Tris);
	}

	void Frame(UCanvas* Canvas, const FVector2D& Pos, const FVector2D& Size, float T, const FLinearColor& Color)
	{
		FillRect(Canvas, Pos, FVector2D(Size.X, T), Color);
		FillRect(Canvas, FVector2D(Pos.X, Pos.Y + Size.Y - T), FVector2D(Size.X, T), Color);
		FillRect(Canvas, FVector2D(Pos.X, Pos.Y + T), FVector2D(T, Size.Y - 2.f * T), Color);
		FillRect(Canvas, FVector2D(Pos.X + Size.X - T, Pos.Y + T), FVector2D(T, Size.Y - 2.f * T), Color);
	}

	void Circle(UCanvas* Canvas, const FVector2D& Center, float Radius, const FLinearColor& Color, int32 Segments)
	{
		if (!Canvas || Color.A <= 0.001f || Radius <= 0.f)
		{
			return;
		}
		TArray<FCanvasUVTri> Tris;
		AddFan(Tris, Center, Radius, 0.f, 2.f * PI, FMath::Max(6, Segments), Color);
		Flush(Canvas, Tris);
	}

	void Ring(UCanvas* Canvas, const FVector2D& Center, float Radius, float Thickness, const FLinearColor& Color, float StartDeg, float SweepDeg, int32 Segments)
	{
		if (!Canvas || Color.A <= 0.001f || FMath::Abs(SweepDeg) < 0.01f)
		{
			return;
		}
		TArray<FCanvasUVTri> Tris;
		const float Inner = FMath::Max(0.f, Radius - Thickness);
		const int32 Seg = FMath::Max(2, FMath::CeilToInt(Segments * FMath::Abs(SweepDeg) / 360.f));
		for (int32 i = 0; i < Seg; ++i)
		{
			// 0° en haut, sens horaire (écran : Y vers le bas).
			const float A0 = FMath::DegreesToRadians(StartDeg + SweepDeg * i / Seg - 90.f);
			const float A1 = FMath::DegreesToRadians(StartDeg + SweepDeg * (i + 1) / Seg - 90.f);
			const FVector2D D0(FMath::Cos(A0), FMath::Sin(A0)), D1(FMath::Cos(A1), FMath::Sin(A1));
			AddQuad(Tris, Center + D0 * Inner, Center + D0 * Radius, Center + D1 * Radius, Center + D1 * Inner, Color);
		}
		Flush(Canvas, Tris);
	}

	static void AddLine(TArray<FCanvasUVTri>& Tris, const FVector2D& A, const FVector2D& B, float Thickness, const FLinearColor& Color)
	{
		const FVector2D Dir = (B - A).GetSafeNormal();
		if (Dir.IsZero())
		{
			return;
		}
		const FVector2D N = FVector2D(-Dir.Y, Dir.X) * (Thickness * 0.5f);
		AddQuad(Tris, A + N, B + N, B - N, A - N, Color);
	}

	void Line(UCanvas* Canvas, const FVector2D& A, const FVector2D& B, float Thickness, const FLinearColor& Color)
	{
		TArray<FCanvasUVTri> Tris;
		AddLine(Tris, A, B, Thickness, Color);
		Flush(Canvas, Tris);
	}

	void Polyline(UCanvas* Canvas, const TArray<FVector2D>& Points, float Thickness, const FLinearColor& Color, bool bClosed, bool bRoundJoints)
	{
		if (!Canvas || Points.Num() < 2 || Color.A <= 0.001f)
		{
			return;
		}
		TArray<FCanvasUVTri> Tris;
		Tris.Reserve(Points.Num() * (bRoundJoints && Thickness > 2.5f ? 10 : 2));
		const int32 Count = bClosed ? Points.Num() : Points.Num() - 1;
		for (int32 i = 0; i < Count; ++i)
		{
			AddLine(Tris, Points[i], Points[(i + 1) % Points.Num()], Thickness, Color);
		}
		if (bRoundJoints && Thickness > 2.5f)
		{
			const int32 Seg = Thickness > 10.f ? 12 : 8;
			for (int32 i = bClosed ? 0 : 1; i < (bClosed ? Points.Num() : Points.Num() - 1); ++i)
			{
				AddFan(Tris, Points[i], Thickness * 0.5f, 0.f, 2.f * PI, Seg, Color);
			}
		}
		Flush(Canvas, Tris);
	}

	void Dashed(UCanvas* Canvas, const TArray<FVector2D>& Points, float Thickness, const FLinearColor& Color, float Dash, float Gap)
	{
		if (!Canvas || Points.Num() < 2 || Dash <= 0.f)
		{
			return;
		}
		// Tiret puis espace, d'un segment à l'autre. On suit la longueur qui reste au tiret (ou à
		// l'espace) en cours plutôt qu'un Fmod de la distance cumulée : avec des tirets non entiers
		// (échelle d'écran ≠ 1, 1600 × 900 par exemple), l'arrondi des flottants laissait un reste
		// minuscule qui ne faisait plus avancer la boucle, qui empilait alors des triangles sans fin
		// (plantage de la carte GPS à l'ouverture).
		TArray<FCanvasUVTri> Tris;
		const float GapLen = FMath::Max(Gap, 0.f);
		bool bOn = true;   // dans un tiret ?
		float Left = Dash; // longueur qui reste au tiret ou à l'espace en cours
		int32 Guard = 200000;
		for (int32 i = 0; i + 1 < Points.Num() && Guard > 0; ++i)
		{
			const FVector2D A = Points[i], B = Points[i + 1];
			const double Len = FVector2D::Distance(A, B);
			if (!(Len > 0.0) || !FMath::IsFinite(Len))
			{
				continue;
			}
			const FVector2D Dir = (B - A) / Len;
			double T = 0.0;
			while (Guard-- > 0)
			{
				const double Rest = Len - T;
				if (Left >= Rest)
				{
					// Le tiret (ou l'espace) déborde sur le segment suivant.
					if (bOn)
					{
						AddLine(Tris, A + Dir * T, B, Thickness, Color);
					}
					Left -= static_cast<float>(Rest);
					break;
				}
				if (bOn && Left > 0.f)
				{
					AddLine(Tris, A + Dir * T, A + Dir * (T + Left), Thickness, Color);
				}
				T += Left;
				bOn = !bOn;
				Left = bOn ? Dash : GapLen;
			}
		}
		Flush(Canvas, Tris);
	}

	void ConvexPoly(UCanvas* Canvas, const TArray<FVector2D>& Points, const FLinearColor& Color)
	{
		if (Points.Num() < 3)
		{
			return;
		}
		TArray<FCanvasUVTri> Tris;
		for (int32 i = 1; i + 1 < Points.Num(); ++i)
		{
			Tris.Add(MakeTri(Points[0], Points[i], Points[i + 1], Color));
		}
		Flush(Canvas, Tris);
	}

	void Triangles(UCanvas* Canvas, const TArray<FVector2D>& Points, const TArray<int32>& Indices, const FLinearColor& Color)
	{
		if (!Canvas || Indices.Num() < 3 || Color.A <= 0.001f)
		{
			return;
		}
		TArray<FCanvasUVTri> Tris;
		Tris.Reserve(Indices.Num() / 3);
		for (int32 i = 0; i + 2 < Indices.Num(); i += 3)
		{
			Tris.Add(MakeTri(Points[Indices[i]], Points[Indices[i + 1]], Points[Indices[i + 2]], Color));
		}
		Flush(Canvas, Tris);
	}

	void Image(UCanvas* Canvas, UTexture2D* Texture, const FVector2D& Pos, const FVector2D& Size, const FLinearColor& Tint)
	{
		if (!Canvas || !Texture || !Texture->GetResource() || Tint.A <= 0.001f)
		{
			return;
		}
		FCanvasTileItem Item(Pos, Texture->GetResource(), Size, Tint);
		Item.BlendMode = SE_BLEND_Translucent;
		Canvas->DrawItem(Item);
	}

	// --- Géométrie ----------------------------------------------------------------------------

	static float SignedArea(const TArray<FVector2D>& P)
	{
		float A = 0.f;
		for (int32 i = 0, j = P.Num() - 1; i < P.Num(); j = i++)
		{
			A += (P[j].X * P[i].Y - P[i].X * P[j].Y);
		}
		return A * 0.5f;
	}

	static bool PointInTri(const FVector2D& P, const FVector2D& A, const FVector2D& B, const FVector2D& C)
	{
		const float D1 = FVector2D::CrossProduct(B - A, P - A);
		const float D2 = FVector2D::CrossProduct(C - B, P - B);
		const float D3 = FVector2D::CrossProduct(A - C, P - C);
		const bool bNeg = D1 < 0.f || D2 < 0.f || D3 < 0.f;
		const bool bPos = D1 > 0.f || D2 > 0.f || D3 > 0.f;
		return !(bNeg && bPos);
	}

	void Triangulate(const TArray<FVector2D>& Points, TArray<int32>& Out)
	{
		Out.Reset();
		const int32 N = Points.Num();
		if (N < 3)
		{
			return;
		}
		TArray<int32> V;
		V.Reserve(N);
		// Parcours rendu antihoraire (aire positive dans ce repère).
		if (SignedArea(Points) > 0.f)
		{
			for (int32 i = 0; i < N; ++i) { V.Add(i); }
		}
		else
		{
			for (int32 i = N - 1; i >= 0; --i) { V.Add(i); }
		}
		int32 Guard = 4 * N;
		int32 i = 0;
		while (V.Num() > 3 && Guard-- > 0)
		{
			const int32 Count = V.Num();
			const int32 Prev = V[(i + Count - 1) % Count], Cur = V[i % Count], Next = V[(i + 1) % Count];
			const FVector2D& A = Points[Prev];
			const FVector2D& B = Points[Cur];
			const FVector2D& C = Points[Next];
			bool bEar = FVector2D::CrossProduct(B - A, C - B) > 0.f; // sommet convexe
			if (bEar)
			{
				for (int32 k = 0; k < Count; ++k)
				{
					const int32 Idx = V[k];
					if (Idx != Prev && Idx != Cur && Idx != Next && PointInTri(Points[Idx], A, B, C))
					{
						bEar = false;
						break;
					}
				}
			}
			if (bEar)
			{
				Out.Add(Prev); Out.Add(Cur); Out.Add(Next);
				V.RemoveAt(i % Count);
				Guard = 4 * V.Num();
				i = FMath::Max(0, (i % Count) - 1);
			}
			else
			{
				i = (i + 1) % Count;
			}
		}
		if (V.Num() == 3)
		{
			Out.Add(V[0]); Out.Add(V[1]); Out.Add(V[2]);
		}
		else
		{
			// Polygone dégénéré (auto-intersection) : éventail de secours sur le reste.
			for (int32 k = 1; k + 1 < V.Num(); ++k)
			{
				Out.Add(V[0]); Out.Add(V[k]); Out.Add(V[k + 1]);
			}
		}
	}

	TArray<FVector2D> CatmullRom(const TArray<FVector2D>& P, bool bClosed, int32 Steps)
	{
		TArray<FVector2D> Out;
		const int32 N = P.Num();
		if (N < 3 || Steps < 2)
		{
			return P;
		}
		auto At = [&](int32 Index) -> FVector2D
		{
			if (bClosed)
			{
				return P[(Index % N + N) % N];
			}
			if (Index < 0) { return P[0] * 2.f - P[1]; }
			if (Index >= N) { return P[N - 1] * 2.f - P[N - 2]; }
			return P[Index];
		};
		const int32 Segments = bClosed ? N : N - 1;
		Out.Reserve(Segments * Steps + 1);
		for (int32 s = 0; s < Segments; ++s)
		{
			const FVector2D P0 = At(s - 1), P1 = At(s), P2 = At(s + 1), P3 = At(s + 2);
			// Catmull-Rom centripète (alpha 0,5) : pas de boucles sur les virages serrés.
			auto Knot = [](float T, const FVector2D& A, const FVector2D& B) { return T + FMath::Max(FMath::Sqrt(FVector2D::Distance(A, B)), 1e-3f); };
			const float T0 = 0.f, T1 = Knot(T0, P0, P1), T2 = Knot(T1, P1, P2), T3 = Knot(T2, P2, P3);
			for (int32 k = 0; k < Steps; ++k)
			{
				const float T = FMath::Lerp(T1, T2, static_cast<float>(k) / Steps);
				const FVector2D A1 = P0 * ((T1 - T) / (T1 - T0)) + P1 * ((T - T0) / (T1 - T0));
				const FVector2D A2 = P1 * ((T2 - T) / (T2 - T1)) + P2 * ((T - T1) / (T2 - T1));
				const FVector2D A3 = P2 * ((T3 - T) / (T3 - T2)) + P3 * ((T - T2) / (T3 - T2));
				const FVector2D B1 = A1 * ((T2 - T) / (T2 - T0)) + A2 * ((T - T0) / (T2 - T0));
				const FVector2D B2 = A2 * ((T3 - T) / (T3 - T1)) + A3 * ((T - T1) / (T3 - T1));
				Out.Add(B1 * ((T2 - T) / (T2 - T1)) + B2 * ((T - T1) / (T2 - T1)));
			}
		}
		if (!bClosed)
		{
			Out.Add(P.Last());
		}
		return Out;
	}

	UTexture2D* MakeRadialTexture(bool bInverted)
	{
		constexpr int32 Size = 128;
		UTexture2D* Texture = UTexture2D::CreateTransient(Size, Size, PF_B8G8R8A8);
		if (!Texture)
		{
			return nullptr;
		}
		Texture->SRGB = false;
		Texture->Filter = TF_Bilinear;
		Texture->AddressX = TA_Clamp;
		Texture->AddressY = TA_Clamp;
		FTexture2DMipMap& Mip = Texture->GetPlatformData()->Mips[0];
		FColor* Data = static_cast<FColor*>(Mip.BulkData.Lock(LOCK_READ_WRITE));
		for (int32 Y = 0; Y < Size; ++Y)
		{
			for (int32 X = 0; X < Size; ++X)
			{
				const FVector2D P((X + 0.5f) / Size * 2.f - 1.f, (Y + 0.5f) / Size * 2.f - 1.f);
				float A;
				if (bInverted)
				{
					// Vignette : nulle dans l'ovale central, pleine dans les coins.
					A = FMath::SmoothStep(0.45f, 1.25f, static_cast<float>(P.Size()));
				}
				else
				{
					A = 1.f - FMath::SmoothStep(0.f, 1.f, static_cast<float>(P.Size()));
				}
				Data[Y * Size + X] = FColor(255, 255, 255, static_cast<uint8>(FMath::Clamp(A, 0.f, 1.f) * 255.f));
			}
		}
		Mip.BulkData.Unlock();
		Texture->UpdateResource();
		return Texture;
	}
}
