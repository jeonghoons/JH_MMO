#include "UI/ItemSlotWidget.h"
#include "JMLog.h"
#include "Components/Border.h"
#include "Components/Image.h"
#include "UI/UIStyle.h"
#include "UI/TooltipBox.h"
#include "Managers/JMDataManager.h"
#include "Components/TextBlock.h"
#include "Blueprint/DragDropOperation.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "Data/ItemTableRow.h"
#include "Managers/JMInventoryManager.h"

void UItemSlotWidget::InitBagSlot(int32 InSlotIndex)
{
	SlotIndex = InSlotIndex;
	EquipPart = 0;
	if (TxtLabel) TxtLabel->SetVisibility(ESlateVisibility::Collapsed);
	SetItem(nullptr, nullptr);
	SetSelected(false);
}

void UItemSlotWidget::InitEquipSlot(int32 InEquipPart, const FText& Label)
{
	SlotIndex = -1;
	EquipPart = InEquipPart;
	if (TxtLabel) TxtLabel->SetText(Label);
	SetItem(nullptr, nullptr);
	SetSelected(false);
}

void UItemSlotWidget::SetItem(const FJMInventoryItem* Item, const FItemTableRow* Row)
{
	ItemDbId = Item ? Item->ItemDbId : 0;
	ItemId = Item ? Item->ItemId : 0;
	Count = Item ? Item->Count : 0;

	IconTexture = nullptr;
	if (Item && Row && !Row->Icon.IsNull())
	{
		IconTexture = Row->Icon.LoadSynchronous();
		if (IconTexture == nullptr)
		{
			UE_LOG(LogJMUI, Warning, TEXT("ItemSlot: Icon load failed (%s)"), *Row->Icon.ToString());
		}
	}

	if (SlotBg)
	{
		// 빈 칸은 Slot_Empty 색, 아이템이 있으면 등급 색
		SlotBg->SetBrushColor(Item && Row ? JMUIStyle::GradeColor(this, static_cast<uint8>(Row->Grade)) : JMUIStyle::Color(this, JMUIStyle::Token::SlotEmpty));
	}
	if (ImgIcon)
	{
		if (IconTexture) ImgIcon->SetBrushFromTexture(IconTexture);
		ImgIcon->SetVisibility(IconTexture ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Hidden);
	}
	if (TxtCount)
	{
		TxtCount->SetText(FText::AsNumber(Count));
		TxtCount->SetVisibility(Count >= 2 ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
	// 호버 중에 내용이 바뀌면(물약 사용·칸 교체) 툴팁도 바로 고침
	if (IsHovered()) RefreshTooltip();   // 빈 칸 → 아이템으로 바뀐 경우도 바로 띄움
	if (TxtLabel && IsEquipSlot())
	{
		TxtLabel->SetVisibility(Item ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}
}

void UItemSlotWidget::SetSelected(bool bSelected)
{
	if (SelectedFrame)
	{
		SelectedFrame->SetVisibility(bSelected ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
}

FReply UItemSlotWidget::NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	if (InMouseEvent.GetEffectingButton() == EKeys::RightMouseButton)
	{
		OnRightClicked.ExecuteIfBound(this);
		return FReply::Handled();
	}
	if (InMouseEvent.GetEffectingButton() == EKeys::LeftMouseButton)
	{
		OnClicked.ExecuteIfBound(this);
		// 아이템이 있는 칸은 누른 채 움직이면 끌기가 시작된다.
		if (HasItem() && bDragEnabled)
		{
			return UWidgetBlueprintLibrary::DetectDragIfPressed(InMouseEvent, this, EKeys::LeftMouseButton).NativeReply;
		}
		return FReply::Handled();
	}
	return Super::NativeOnMouseButtonDown(InGeometry, InMouseEvent);
}

void UItemSlotWidget::NativeOnDragDetected(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent, UDragDropOperation*& OutOperation)
{
	Super::NativeOnDragDetected(InGeometry, InMouseEvent, OutOperation);
	if (!HasItem() || !bDragEnabled) return;

	UDragDropOperation* Operation = NewObject<UDragDropOperation>(this);
	Operation->Payload = this;
	Operation->Pivot = EDragPivot::CenterCenter;

	// 끄는 동안 커서를 따라다니는 그림: 같은 아이콘
	if (IconTexture)
	{
		UImage* Visual = NewObject<UImage>(this);
		Visual->SetBrushFromTexture(IconTexture);
		Visual->SetDesiredSizeOverride(InGeometry.GetLocalSize());
		Visual->SetRenderOpacity(0.8f);
		Operation->DefaultDragVisual = Visual;
	}
	OutOperation = Operation;
}

bool UItemSlotWidget::NativeOnDrop(const FGeometry& InGeometry, const FDragDropEvent& InDragDropEvent, UDragDropOperation* InOperation)
{
	UItemSlotWidget* From = InOperation ? Cast<UItemSlotWidget>(InOperation->Payload) : nullptr;
	if (From == nullptr) return false;

	if (From != this) OnDropped.ExecuteIfBound(From, this);
	return true;
}

void UItemSlotWidget::RefreshTooltip()
{
	const UGameInstance* GameInstance = GetGameInstance();
	const UJMDataManager* DataManager = GameInstance ? GameInstance->GetSubsystem<UJMDataManager>() : nullptr;
	const FItemTableRow* Row = (HasItem() && DataManager) ? DataManager->FindItemById(ItemId) : nullptr;
	if (Row == nullptr || !TooltipClass || !IsHovered())
	{
		if (Tooltip) Tooltip->Hide();
		return;
	}
	if (Tooltip == nullptr) Tooltip = CreateWidget<UTooltipBox>(GetOwningPlayer(), TooltipClass);
	if (Tooltip == nullptr) return;
	Tooltip->SetItem(*Row, TooltipBuyPrice > 0 ? 0 : Count, TooltipBuyPrice);
	// 칸이 든 창(이 칸을 만든 위젯)의 틀 밖에 띄운다 — 틀이 없는 창이면 칸 옆
	UWidget* Avoid = this;
	if (UUserWidget* Window = GetTypedOuter<UUserWidget>())
	{
		if (UWidget* WindowFrame = Window->GetWidgetFromName(TEXT("Frame"))) Avoid = WindowFrame;
	}
	Tooltip->ShowBeside(this, Avoid);
}

void UItemSlotWidget::NativeDestruct()
{
	if (Tooltip) Tooltip->Hide();
	Super::NativeDestruct();
}

void UItemSlotWidget::NativeOnMouseEnter(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	Super::NativeOnMouseEnter(InGeometry, InMouseEvent);
	RefreshTooltip();
	FSlateBrush Brush;
	if (SlotBg && JMUIStyle::MakeBrush(this, JMUIStyle::Token::SlotHover, Brush))
	{
		const FLinearColor Color = SlotBg->GetBrushColor();
		SlotBg->SetBrush(Brush);
		SlotBg->SetBrushColor(Color);
	}
}

void UItemSlotWidget::NativeOnMouseLeave(const FPointerEvent& InMouseEvent)
{
	Super::NativeOnMouseLeave(InMouseEvent);
	if (Tooltip) Tooltip->Hide();
	FSlateBrush Brush;
	if (SlotBg && JMUIStyle::MakeBrush(this, JMUIStyle::Token::Slot, Brush))
	{
		const FLinearColor Color = SlotBg->GetBrushColor();
		SlotBg->SetBrush(Brush);
		SlotBg->SetBrushColor(Color);
	}
}
