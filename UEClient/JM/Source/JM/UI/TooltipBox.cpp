#include "UI/TooltipBox.h"

#include "Components/TextBlock.h"
#include "UI/UIStyle.h"
#include "Data/ItemTableRow.h"
#include "Blueprint/SlateBlueprintLibrary.h"
#include "Blueprint/WidgetLayoutLibrary.h"

namespace
{
	void StyleText(const UObject* Context, UTextBlock* Text, FName FontKey, FName SizeKey)
	{
		if (Text == nullptr) return;
		FSlateFontInfo Info = Text->GetFont();
		JMUIStyle::ApplyTextStyle(Context, Info, FontKey, SizeKey);
		Text->SetFont(Info);
	}

	void SetLine(UTextBlock* Text, const FText& Value)
	{
		if (Text == nullptr) return;
		Text->SetText(Value);
		Text->SetVisibility(Value.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}
}

void UTooltipBox::NativeOnInitialized()
{
	Super::NativeOnInitialized();	// 공용 글꼴·창 바탕(ApplyTree)
	StyleText(this, TxtTitle, JMUIStyle::Title, JMUIStyle::Token::FontSizeRow);
	StyleText(this, TxtBody, JMUIStyle::Body, JMUIStyle::Token::FontSizeBody);
	StyleText(this, TxtSub, JMUIStyle::Body, JMUIStyle::Token::FontSizeSmall);
	if (TxtSub) TxtSub->SetColorAndOpacity(FSlateColor(JMUIStyle::Color(this, JMUIStyle::Token::TextMuted, FLinearColor(0.55f, 0.55f, 0.55f))));
	// 자동 줄바꿈은 툴팁이 크기를 잡기 전의 좁은 폭으로 줄을 바꾼다("최대 HP" / "+100"). 에셋의 고정 폭(WrapTextAt)으로만 바꾼다
	for (UTextBlock* Text : { TxtTitle.Get(), TxtBody.Get(), TxtSub.Get() })
	{
		if (Text) Text->SetAutoWrapText(false);
	}
}

void UTooltipBox::SetContent(const FText& InTitle, const FText& InBody, const FText& InSub)
{
	SetLine(TxtTitle, InTitle);
	SetLine(TxtBody, InBody);
	SetLine(TxtSub, InSub);
}

namespace
{
	FString SlotName(const FItemTableRow& Row)
	{
		switch (Row.Slot)
		{
		case EEquipSlot::Head: return TEXT("머리");
		case EEquipSlot::Top: return TEXT("상의");
		case EEquipSlot::Bottom: return TEXT("하의");
		case EEquipSlot::Gloves: return TEXT("장갑");
		case EEquipSlot::Boots: return TEXT("신발");
		case EEquipSlot::Offhand: return TEXT("방패");
		case EEquipSlot::Weapon:
			return Row.WeaponType == EWeaponType::Bow ? TEXT("활") : Row.WeaponType == EWeaponType::TwoHandSword ? TEXT("양손검") : TEXT("한손검");
		case EEquipSlot::None: break;
		}
		return Row.UseEffect != EItemUseEffect::None ? TEXT("소비") : TEXT("전리품");
	}

	FString TierName(EItemTier Tier)
	{
		switch (Tier)
		{
		case EItemTier::Cloth: return TEXT("천");
		case EItemTier::Leather: return TEXT("가죽");
		case EItemTier::Plate: return TEXT("판금");
		case EItemTier::Ornate: return TEXT("근위");
		case EItemTier::None: break;
		}
		return FString();
	}
}

void UTooltipBox::SetItem(const FItemTableRow& Row, int64 Count, int64 BuyPrice)
{
	TArray<FString> Lines;
	const FString Tier = TierName(Row.Tier);
	const FString KindLine = Tier.IsEmpty() ? SlotName(Row) : FString::Printf(TEXT("%s %s"), *Tier, *SlotName(Row));   // "가죽 상의"
	if (!KindLine.IsEmpty() && KindLine != Row.DisplayName.ToString()) Lines.Add(KindLine);   // 이름이 곧 종류면("천 한손검") 겹쳐 쓰지 않는다
	if (Row.BonusAttackDamage > 0) Lines.Add(FString::Printf(TEXT("공격력 +%d"), Row.BonusAttackDamage));
	if (Row.BonusMaxHp > 0) Lines.Add(FString::Printf(TEXT("최대 HP +%d"), Row.BonusMaxHp));
	if (Row.BonusMaxMp > 0) Lines.Add(FString::Printf(TEXT("최대 MP +%d"), Row.BonusMaxMp));
	if (Row.UseEffect != EItemUseEffect::None)
	{
		Lines.Add(FString::Printf(TEXT("%s %d 회복"), Row.UseEffect == EItemUseEffect::HealMp ? TEXT("MP") : TEXT("HP"), Row.UseValue));
		if (Row.UseCooldownMs > 0) Lines.Add(FString::Printf(TEXT("재사용 %g초"), Row.UseCooldownMs / 1000.0));
	}
	if (Row.RequiredLevel > 1) Lines.Add(FString::Printf(TEXT("필요 레벨 %d"), Row.RequiredLevel));

	// 보조 줄: 한 줄에 하나(U6). 묶음이면 판매가가 개당인 것을 밝힌다
	TArray<FString> SubParts;
	if (BuyPrice > 0) SubParts.Add(FString::Printf(TEXT("구매가    %s G"), *JMUIStyle::GoldText(BuyPrice)));
	else if (Count >= 2) SubParts.Add(FString::Printf(TEXT("수량    %s개"), *JMUIStyle::GoldText(Count)));
	if (Row.SellPrice <= 0) SubParts.Add(TEXT("판매 불가"));
	else SubParts.Add(FString::Printf(TEXT("%s    %s G"), (BuyPrice <= 0 && Count >= 2) ? TEXT("개당 판매가") : TEXT("판매가"), *JMUIStyle::GoldText(Row.SellPrice)));

	SetContent(Row.DisplayName, FText::FromString(FString::Join(Lines, TEXT("\n"))), FText::FromString(FString::Join(SubParts, TEXT("\n"))));
	if (TxtTitle) TxtTitle->SetColorAndOpacity(FSlateColor(JMUIStyle::GradeColor(this, static_cast<uint8>(Row.Grade))));
}

void UTooltipBox::ShowBeside(UWidget* Anchor, UWidget* Avoid)
{
	if (Anchor == nullptr) return;
	AnchorWidget = Anchor;
	AvoidWidget = Avoid ? Avoid : Anchor;
	OwnerWindow = Anchor->GetTypedOuter<UUserWidget>();
	if (!IsInViewport()) AddToViewport(190);   // 창(120~129) 위, 시스템 메시지(200) 아래
	SetVisibility(ESlateVisibility::HitTestInvisible);
	SetAlignmentInViewport(FVector2D::ZeroVector);
	PlaceBeside();
}

void UTooltipBox::Hide()
{
	AnchorWidget.Reset();
	AvoidWidget.Reset();
	if (IsInViewport()) RemoveFromParent();
}

void UTooltipBox::PlaceBeside()
{
	UWidget* Anchor = AnchorWidget.Get();
	UWidget* Avoid = AvoidWidget.Get();
	if (Anchor == nullptr || Avoid == nullptr) return;
	ForceLayoutPrepass();
	const FVector2D Size = GetDesiredSize();
	const FGeometry& AvoidGeo = Avoid->GetCachedGeometry();
	const FGeometry& AnchorGeo = Anchor->GetCachedGeometry();
	FVector2D Pixel, AvoidTopLeft, AvoidBottomRight, AnchorTopLeft;
	USlateBlueprintLibrary::AbsoluteToViewport(this, AvoidGeo.GetAbsolutePosition(), Pixel, AvoidTopLeft);
	USlateBlueprintLibrary::AbsoluteToViewport(this, AvoidGeo.GetAbsolutePosition() + AvoidGeo.GetAbsoluteSize(), Pixel, AvoidBottomRight);
	USlateBlueprintLibrary::AbsoluteToViewport(this, AnchorGeo.GetAbsolutePosition(), Pixel, AnchorTopLeft);
	const float Scale = FMath::Max(UWidgetLayoutLibrary::GetViewportScale(this), KINDA_SMALL_NUMBER);
	const FVector2D View = UWidgetLayoutLibrary::GetViewportSize(this) / Scale;
	constexpr float Gap = 8.f;
	// 창 오른쪽 바깥 → 넘치면 왼쪽 바깥 → 그래도 넘치면 화면 안으로 밀어 넣음
	float X = AvoidBottomRight.X + Gap;
	if (X + Size.X > View.X) X = AvoidTopLeft.X - Gap - Size.X;
	X = FMath::Clamp(X, 0.f, FMath::Max(0.f, View.X - Size.X));
	const float Y = FMath::Clamp(AnchorTopLeft.Y, 0.f, FMath::Max(0.f, View.Y - Size.Y));
	SetPositionInViewport(FVector2D(X, Y), false);
}

void UTooltipBox::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	if (!IsInViewport()) return;
	// 칸에서 커서가 떠났거나 칸·창이 사라졌으면 내려간다(떠남 이벤트를 놓쳐도 남지 않게)
	const UWidget* Anchor = AnchorWidget.Get();
	const UUserWidget* Window = OwnerWindow.Get();
	if (Anchor == nullptr || !Anchor->IsHovered() || !Anchor->IsVisible() || (Window && !Window->IsVisible()))
	{
		Hide();
		return;
	}
	PlaceBeside();   // 창을 끌어 옮기는 중에도 따라감
}
