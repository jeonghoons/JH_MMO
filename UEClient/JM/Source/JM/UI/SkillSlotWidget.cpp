#include "UI/SkillSlotWidget.h"
#include "JMLog.h"
#include "Components/Image.h"
#include "Components/TextBlock.h"
#include "Components/ProgressBar.h"
#include "Data/SkillTableRow.h"
#include "Data/ItemTableRow.h"
#include "Blueprint/DragDropOperation.h"
#include "UI/ItemSlotWidget.h"
#include "UI/UIStyle.h"
#include "Blueprint/WidgetTree.h"
#include "Components/OverlaySlot.h"
#include "Components/PanelWidget.h"

void USkillSlotWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();	// 공용 글꼴·그림자(ApplyTree)
	// 쿨타임: BarCooldown(아래에서 위로 차는 막대) 자리에 원형 이미지를 넣고 막대는 숨긴다
	FSlateBrush Atlas;
	UPanelWidget* Parent = BarCooldown ? BarCooldown->GetParent() : nullptr;
	if (Parent && WidgetTree && JMUIStyle::MakeBrush(this, TEXT("CooldownAtlas"), Atlas))
	{
		ImgCooldown = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass());
		ImgCooldown->SetBrush(Atlas);
		Parent->InsertChildAt(Parent->GetChildIndex(BarCooldown), ImgCooldown);
		if (UOverlaySlot* CooldownSlot = Cast<UOverlaySlot>(ImgCooldown->Slot))
		{
			CooldownSlot->SetHorizontalAlignment(HAlign_Fill);
			CooldownSlot->SetVerticalAlignment(VAlign_Fill);
		}
		BarCooldown->SetVisibility(ESlateVisibility::Collapsed);
	}
	// 키 숫자 아래 작은 키 상자
	JMUIStyle::WrapInBorder(this, TxtKey, JMUIStyle::Token::KeyCap, FMargin(5.f, 0.f, 5.f, 2.f));
}

void USkillSlotWidget::SetCooldownRatio(float Remain01)
{
	if (ImgCooldown == nullptr)
	{
		if (BarCooldown) BarCooldown->SetPercent(Remain01);
		return;
	}
	const int32 Count = CooldownGrid * CooldownGrid;
	const int32 Frame = FMath::Clamp(FMath::RoundToInt((1.f - Remain01) * (Count - 1)), 0, Count - 1);
	if (Frame == ShownCooldownFrame) return;
	ShownCooldownFrame = Frame;
	FSlateBrush Brush = ImgCooldown->GetBrush();
	const float Step = 1.f / CooldownGrid;
	const FVector2f Min((Frame % CooldownGrid) * Step, (Frame / CooldownGrid) * Step);
	Brush.SetUVRegion(FBox2f(Min, Min + FVector2f(Step, Step)));
	ImgCooldown->SetBrush(Brush);
}

void USkillSlotWidget::NativeConstruct()
{
	Super::NativeConstruct();

	if (TxtKey) TxtKey->SetText(KeyLabel);
	if (TxtCount) TxtCount->SetVisibility(ESlateVisibility::Collapsed);
	ShowCooldown(false);
}

void USkillSlotWidget::SetSkill(const FSkillTableRow* Skill)
{
	ShowIcon(Skill ? Skill->Icon : TSoftObjectPtr<UTexture2D>());
	if (ImgIcon) ImgIcon->SetRenderOpacity(1.f);
	if (TxtCount) TxtCount->SetVisibility(ESlateVisibility::Collapsed);
}

void USkillSlotWidget::SetItem(const FItemTableRow* Item, int64 Count)
{
	ShowIcon(Item ? Item->Icon : TSoftObjectPtr<UTexture2D>());
	// 다 쓴 종류는 칸에 남기되 흐리게 보인다(수량 0).
	if (ImgIcon) ImgIcon->SetRenderOpacity(Count > 0 ? 1.f : 0.35f);
	if (TxtCount)
	{
		TxtCount->SetText(FText::AsNumber(Count));
		TxtCount->SetVisibility(Item ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
}

FReply USkillSlotWidget::NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	if (InMouseEvent.GetEffectingButton() == EKeys::RightMouseButton && OnRightClicked.IsBound())
	{
		OnRightClicked.Execute(this);
		return FReply::Handled();
	}
	return Super::NativeOnMouseButtonDown(InGeometry, InMouseEvent);
}

bool USkillSlotWidget::NativeOnDrop(const FGeometry& InGeometry, const FDragDropEvent& InDragDropEvent, UDragDropOperation* InOperation)
{
	// 인벤토리 칸(장착 칸 제외)에서 끌어온 아이템만 받는다. 올릴 수 있는 종류인지는 서버가 검증한다.
	const UItemSlotWidget* From = InOperation ? Cast<UItemSlotWidget>(InOperation->Payload) : nullptr;
	if (From == nullptr || From->IsEquipSlot() || !From->HasItem()) return false;
	OnItemDropped.ExecuteIfBound(this, From->GetItemId());
	return true;
}

void USkillSlotWidget::ShowIcon(const TSoftObjectPtr<UTexture2D>& IconRef)
{
	if (ImgIcon == nullptr) return;

	UTexture2D* Icon = IconRef.IsNull() ? nullptr : IconRef.LoadSynchronous();
	if (Icon)
	{
		ImgIcon->SetBrushFromTexture(Icon);
		ImgIcon->SetVisibility(ESlateVisibility::HitTestInvisible);
		return;
	}

	if (!IconRef.IsNull())
	{
		UE_LOG(LogJMUI, Warning, TEXT("SkillSlot: Icon load failed (%s)"), *IconRef.ToString());
	}
	ImgIcon->SetVisibility(ESlateVisibility::Hidden);
}

void USkillSlotWidget::StartCooldown(int32 CooldownMs)
{
	if (CooldownMs <= 0) return;

	CooldownDuration = CooldownMs / 1000.0;
	CooldownEndTime = FPlatformTime::Seconds() + CooldownDuration;
	ShowCooldown(true);
}

void USkillSlotWidget::SetCooldownRemain(int32 RemainMs, int32 TotalMs)
{
	if (RemainMs <= 0)
	{
		CooldownDuration = 0.0;
		ShowCooldown(false);
		return;
	}
	CooldownDuration = FMath::Max(TotalMs, RemainMs) / 1000.0;
	CooldownEndTime = FPlatformTime::Seconds() + RemainMs / 1000.0;
	ShowCooldown(true);
}

void USkillSlotWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);

	if (CooldownDuration <= 0.0) return;

	const double Remain = CooldownEndTime - FPlatformTime::Seconds();
	if (Remain <= 0.0)
	{
		CooldownDuration = 0.0;
		ShowCooldown(false);
		return;
	}

	SetCooldownRatio(static_cast<float>(Remain / CooldownDuration));
	if (TxtCooldown)
	{
		FNumberFormattingOptions Format;
		Format.SetMinimumFractionalDigits(1).SetMaximumFractionalDigits(1);
		TxtCooldown->SetText(FText::AsNumber(Remain, &Format));
	}
}

void USkillSlotWidget::ShowCooldown(bool bVisible)
{
	const ESlateVisibility NewVisibility = bVisible ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed;
	if (ImgCooldown) ImgCooldown->SetVisibility(NewVisibility);
	else if (BarCooldown) BarCooldown->SetVisibility(NewVisibility);
	if (!bVisible) ShownCooldownFrame = -1;
	else if (ShownCooldownFrame < 0 && CooldownDuration > 0.0)
	{
		// 다음 틱 전에 그려져도 아틀라스 전체가 보이지 않게 지금 남은 비율로 첫 프레임을 정함(복원 50%도 맞게)
		SetCooldownRatio(static_cast<float>((CooldownEndTime - FPlatformTime::Seconds()) / CooldownDuration));
	}
	if (TxtCooldown) TxtCooldown->SetVisibility(NewVisibility);
}
