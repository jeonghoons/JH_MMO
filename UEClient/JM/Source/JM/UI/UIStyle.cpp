#include "UI/UIStyle.h"

#include "Blueprint/UserWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/OverlaySlot.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/PanelWidget.h"
#include "Components/ProgressBar.h"
#include "Brushes/SlateNoResource.h"
#include "Brushes/SlateColorBrush.h"
#include "Components/EditableText.h"
#include "Components/EditableTextBox.h"
#include "Components/TextBlock.h"
#include "Data/ItemTableRow.h"
#include "Data/UIStyleTableRow.h"
#include "Engine/Font.h"
#include "Engine/GameInstance.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Managers/JMDataManager.h"

namespace JMUIStyle
{
	const FName Body(TEXT("Body"));
	const FName Title(TEXT("Title"));

	namespace Token
	{
		const FName FontSizeTitle(TEXT("FontSize_Title"));
		const FName FontSizeBody(TEXT("FontSize_Body"));
		const FName FontSizeSmall(TEXT("FontSize_Small"));
		const FName FontSizeRow(TEXT("FontSize_Row"));
		const FName PadWindow(TEXT("Pad_Window"));
		const FName TitleBarHeight(TEXT("TitleBarHeight"));
		const FName RowPadX(TEXT("Row_PadX"));
		const FName RowPadY(TEXT("Row_PadY"));
		const FName TextPrimary(TEXT("Text_Primary"));
		const FName TextMuted(TEXT("Text_Muted"));
		const FName TextHighlight(TEXT("Text_Highlight"));
		const FName Row(TEXT("Row"));
		const FName RowSelected(TEXT("Row_Selected"));
		const FName TextShadow(TEXT("Text_Shadow"));
		const FName TextShadowStrong(TEXT("Text_ShadowStrong"));
		const FName ShadowOffset(TEXT("ShadowOffset"));
		const FName ButtonPrimaryText(TEXT("ButtonPrimaryText"));
		const FName TextInput(TEXT("Text_Input"));
		const FName TextWarning(TEXT("Text_Warning"));
		const FName NamePlayer(TEXT("Name_Player"));
		const FName NameParty(TEXT("Name_Party"));
		const FName NameMonster(TEXT("Name_Monster"));
		const FName NameOverlapGapPx(TEXT("Name_OverlapGapPx"));
		const FName NameOverlapSwitchRatio(TEXT("Name_OverlapSwitchRatio"));
		const FName BarTrail(TEXT("Bar_Trail"));
		const FName BarTrailHoldSec(TEXT("Bar_TrailHoldSec"));
		const FName BarTrailDrainPerSec(TEXT("Bar_TrailDrainPerSec"));
		const FName FontSizeChat(TEXT("FontSize_Chat"));
		const FName ChatNormal(TEXT("Chat_Normal"));
		const FName ChatSystem(TEXT("Chat_System"));
		const FName ButtonText(TEXT("ButtonText"));
		const FName SlotEmpty(TEXT("Slot_Empty"));
		const FName ServerOnline(TEXT("ServerOnline"));
		const FName ServerOffline(TEXT("ServerOffline"));
		const FName ServerConnecting(TEXT("ServerConnecting"));
		const FName Slot(TEXT("Slot"));
		const FName SlotHover(TEXT("SlotHover"));
		const FName KeyCap(TEXT("KeyCap"));
		const FName FadePanel(TEXT("FadePanel"));
	}

	static const FUIStyleTableRow* FindRow(const UObject* WorldContext, FName Key)
	{
		const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
		const UGameInstance* GameInstance = World ? World->GetGameInstance() : nullptr;
		const UJMDataManager* DataManager = GameInstance ? GameInstance->GetSubsystem<UJMDataManager>() : nullptr;
		return DataManager ? DataManager->FindUIStyle(Key) : nullptr;
	}

	static bool HasTypeface(const UFont* Font, FName Name)
	{
		if (Font == nullptr || Name.IsNone()) return false;
		for (const FTypefaceEntry& Entry : Font->GetCompositeFont()->DefaultTypeface.Fonts)
		{
			if (Entry.Name == Name) return true;
		}
		return false;
	}

	void ApplyFont(const UObject* WorldContext, FSlateFontInfo& Info, FName Key)
	{
		const FUIStyleTableRow* Row = FindRow(WorldContext, Key);
		UFont* Font = Row ? Row->Font.LoadSynchronous() : nullptr;
		if (Font == nullptr) return;

		Info.FontObject = Font;
		if (!HasTypeface(Font, Info.TypefaceFontName)) Info.TypefaceFontName = Row->Typeface;
	}

	FLinearColor Color(const UObject* WorldContext, FName Key, const FLinearColor& Fallback)
	{
		const FUIStyleTableRow* Row = FindRow(WorldContext, Key);
		return Row ? FLinearColor(Row->Color) : Fallback;
	}

	float Value(const UObject* WorldContext, FName Key, float Fallback)
	{
		const FUIStyleTableRow* Row = FindRow(WorldContext, Key);
		return Row ? Row->Value : Fallback;
	}

	void ApplyTextStyle(const UObject* WorldContext, FSlateFontInfo& Info, FName FontKey, FName SizeKey)
	{
		ApplyFont(WorldContext, Info, FontKey);
		Info.Size = Value(WorldContext, SizeKey, Info.Size);
	}

	FLinearColor GradeColor(const UObject* WorldContext, uint8 Grade)
	{
		const FString Name = StaticEnum<EItemGrade>()->GetNameStringByValue(Grade);
		return Color(WorldContext, FName(*FString::Printf(TEXT("Grade_%s"), *Name)), FLinearColor(0.34f, 0.34f, 0.34f));
	}

	FString GoldText(int64 Value)
	{
		FString Digits = FString::Printf(TEXT("%lld"), Value < 0 ? -Value : Value);
		for (int32 Pos = Digits.Len() - 3; Pos > 0; Pos -= 3) Digits.InsertAt(Pos, TEXT(","));
		return Value < 0 ? TEXT("-") + Digits : Digits;
	}

	bool MakeBrush(const UObject* WorldContext, FName Key, FSlateBrush& Out)
	{
		const FUIStyleTableRow* Row = FindRow(WorldContext, Key);
		UTexture2D* Texture = Row ? Row->Texture.LoadSynchronous() : nullptr;
		if (Texture == nullptr) return false;

		Out.SetResourceObject(Texture);
		Out.ImageSize = FVector2D(Texture->GetSizeX(), Texture->GetSizeY());
		Out.TintColor = FSlateColor(FLinearColor(Row->Color));
		if (Row->MarginPx > 0.f)
		{
			// 9-slice: 여백은 텍스처 크기에 대한 비율
			Out.DrawAs = ESlateBrushDrawType::Box;
			Out.Margin = FMargin(Row->MarginPx / Out.ImageSize.X, Row->MarginPx / Out.ImageSize.Y);
		}
		else
		{
			Out.DrawAs = ESlateBrushDrawType::Image;
		}
		return true;
	}

	void ApplyShadow(const UObject* WorldContext, UTextBlock* Text, bool bStrong)
	{
		if (Text == nullptr || Text->GetShadowColorAndOpacity().A > 0.f) return;
		const FLinearColor Shadow = Color(WorldContext, bStrong ? Token::TextShadowStrong : Token::TextShadow, FLinearColor::Transparent);
		if (Shadow.A <= 0.f) return;
		const float Offset = Value(WorldContext, Token::ShadowOffset, 1.f);
		Text->SetShadowColorAndOpacity(Shadow);
		Text->SetShadowOffset(FVector2D(Offset, Offset));
	}

	void ApplyRowStyle(const UObject* WorldContext, UButton* Button, bool bSelected, bool bClickable)
	{
		if (Button == nullptr) return;
		const FLinearColor RowColor = bClickable ? Color(WorldContext, Token::Row, FLinearColor(0.10f, 0.10f, 0.12f)) : FLinearColor::Transparent;
		FSlateBrush Normal = FSlateColorBrush(RowColor);
		FSlateBrush Hover = FSlateColorBrush(bClickable ? RowColor * 1.45f : FLinearColor::Transparent);
		FSlateBrush Selected;
		if (bSelected && MakeBrush(WorldContext, TEXT("RowSelectedBrush"), Selected))
		{
			Selected.TintColor = FSlateColor(Color(WorldContext, Token::RowSelected, FLinearColor(0.79f, 0.64f, 0.37f)));
			Normal = Selected;
			Hover = Selected;
		}
		FButtonStyle Style = Button->GetStyle();
		Style.SetNormal(Normal);
		Style.SetHovered(Hover);
		Style.SetPressed(Hover);
		Style.SetDisabled(Normal);
		Button->SetStyle(Style);
		Button->SetBackgroundColor(FLinearColor::White);
		if (bClickable) Button->SetCursor(EMouseCursor::Hand);
	}

	void ApplyTabStyle(const UObject* WorldContext, UButton* Button, UTextBlock* Label, bool bSelected)
	{
		if (Button)
		{
			FSlateBrush SelectedBrush, HoverBrush;
			if (MakeBrush(WorldContext, TEXT("TabSelected"), SelectedBrush) && MakeBrush(WorldContext, TEXT("TabHover"), HoverBrush))
			{
				FButtonStyle Style = Button->GetStyle();
				Style.SetNormal(bSelected ? SelectedBrush : FSlateBrush(FSlateNoResource()));
				Style.SetHovered(bSelected ? SelectedBrush : HoverBrush);
				Style.SetPressed(bSelected ? SelectedBrush : HoverBrush);
				Style.SetDisabled(FSlateNoResource());
				Button->SetStyle(Style);
				Button->SetBackgroundColor(FLinearColor::White);
				Button->SetCursor(EMouseCursor::Hand);
			}
		}
		if (Label == nullptr) return;
		const FLinearColor TextColor = bSelected ? Color(WorldContext, Token::TextHighlight, FLinearColor(1.f, 0.85f, 0.3f))
			: Color(WorldContext, Token::ButtonText, FLinearColor(0.87f, 0.78f, 0.55f));
		Label->SetColorAndOpacity(FSlateColor(TextColor));
	}

	void ApplyButtonStyle(const UObject* WorldContext, UButton* Button, bool bPrimary)
	{
		if (Button == nullptr) return;
		FSlateBrush Normal, Hover, Pressed, Disabled;
		if (!MakeBrush(WorldContext, bPrimary ? TEXT("ButtonPrimary") : TEXT("Button"), Normal)) return;
		if (!MakeBrush(WorldContext, bPrimary ? TEXT("ButtonPrimaryHover") : TEXT("ButtonHover"), Hover)) Hover = Normal;
		if (!MakeBrush(WorldContext, TEXT("ButtonPressed"), Pressed)) Pressed = Hover;
		if (!MakeBrush(WorldContext, TEXT("ButtonDisabled"), Disabled)) Disabled = Normal;
		if (bPrimary)
		{
			// 주 버튼은 글자가 어두우므로 누름·비활성도 밝은 금 바탕을 쓴다(어두운 판이면 글자가 묻힘 — UI11 교차 검토)
			Pressed = Normal;
			Pressed.TintColor = FSlateColor(FLinearColor(0.85f, 0.85f, 0.85f, 1.f));
			Disabled = Normal;
			Disabled.TintColor = FSlateColor(FLinearColor(0.6f, 0.6f, 0.6f, 1.f));
		}
		FButtonStyle Style = Button->GetStyle();
		Style.SetNormal(Normal);
		Style.SetHovered(Hover);
		Style.SetPressed(Pressed);
		Style.SetDisabled(Disabled);
		// 누르면 글자가 1px 내려감(눌려 들어가는 느낌) — 좌우 여백은 WBP 값 그대로
		FMargin PressedPadding = Style.NormalPadding;
		PressedPadding.Top += 1.f;
		PressedPadding.Bottom = FMath::Max(0.f, PressedPadding.Bottom - 1.f);
		Style.SetPressedPadding(PressedPadding);
		Button->SetStyle(Style);
		// 버튼 위 커서 = 클릭 가능(UI2 하드웨어 커서 Hand, D-274)
		Button->SetCursor(EMouseCursor::Hand);
		// 버튼 글자색: 어두운 버튼 위는 밝게(ButtonText), 주 버튼(밝은 금) 위는 어둡게(ButtonPrimaryText). 비활성은 Slate가 흐리게 그림
		if (UTextBlock* Label = Cast<UTextBlock>(Button->GetContent()))
		{
			Label->SetColorAndOpacity(FSlateColor(bPrimary ? Color(WorldContext, Token::ButtonPrimaryText, FLinearColor(0.08f, 0.06f, 0.03f))
				: Color(WorldContext, Token::ButtonText, FLinearColor(0.87f, 0.78f, 0.55f))));
			if (bPrimary)
			{
				// 밝은 바탕 위 어두운 글자는 그림자와 검은 윤곽선을 빼야 획이 뭉개지지 않는다
				Label->SetShadowColorAndOpacity(FLinearColor::Transparent);
				FSlateFontInfo LabelFont = Label->GetFont();
				LabelFont.OutlineSettings.OutlineSize = 0;
				Label->SetFont(LabelFont);
			}
		}
	}

	void StyleBar(const UObject* WorldContext, UProgressBar* Bar, bool bBackground)
	{
		if (Bar == nullptr) return;
		FProgressBarStyle Style = Bar->GetWidgetStyle();
		FSlateBrush Fill, Frame;
		if (MakeBrush(WorldContext, TEXT("BarFill"), Fill)) Style.SetFillImage(Fill);
		if (bBackground && MakeBrush(WorldContext, TEXT("BarFrame"), Frame)) Style.SetBackgroundImage(Frame);
		else if (!bBackground) Style.SetBackgroundImage(FSlateNoResource());
		Bar->SetWidgetStyle(Style);
	}

	bool ReplaceInParent(UWidget* Old, UWidget* New)
	{
		UPanelWidget* Parent = Old ? Old->GetParent() : nullptr;
		if (Parent == nullptr || New == nullptr) return false;

		// 자리 정보를 먼저 기억(Old를 빼면 칸이 사라짐)
		const int32 Index = Parent->GetChildIndex(Old);
		const UCanvasPanelSlot* CanvasSlot = Cast<UCanvasPanelSlot>(Old->Slot);
		const FAnchorData Layout = CanvasSlot ? CanvasSlot->GetLayout() : FAnchorData();
		const bool bAutoSize = CanvasSlot && CanvasSlot->GetAutoSize();
		const int32 ZOrder = CanvasSlot ? CanvasSlot->GetZOrder() : 0;
		const UOverlaySlot* OverlaySlot = Cast<UOverlaySlot>(Old->Slot);
		const EHorizontalAlignment HAlign = OverlaySlot ? OverlaySlot->GetHorizontalAlignment() : HAlign_Fill;
		const EVerticalAlignment VAlign = OverlaySlot ? OverlaySlot->GetVerticalAlignment() : VAlign_Fill;
		FMargin SlotPadding = OverlaySlot ? OverlaySlot->GetPadding() : FMargin();
		EHorizontalAlignment BoxHAlign = HAlign_Fill;
		EVerticalAlignment BoxVAlign = VAlign_Fill;
		FSlateChildSize BoxSize;
		if (const UVerticalBoxSlot* VSlot = Cast<UVerticalBoxSlot>(Old->Slot))
		{
			SlotPadding = VSlot->GetPadding(); BoxHAlign = VSlot->GetHorizontalAlignment(); BoxVAlign = VSlot->GetVerticalAlignment(); BoxSize = VSlot->GetSize();
		}
		else if (const UHorizontalBoxSlot* HSlot = Cast<UHorizontalBoxSlot>(Old->Slot))
		{
			SlotPadding = HSlot->GetPadding(); BoxHAlign = HSlot->GetHorizontalAlignment(); BoxVAlign = HSlot->GetVerticalAlignment(); BoxSize = HSlot->GetSize();
		}
		const ESlateVisibility OldVisibility = Old->GetVisibility();

		Parent->RemoveChild(Old);
		Parent->InsertChildAt(Index, New);
		if (UCanvasPanelSlot* NewCanvas = Cast<UCanvasPanelSlot>(New->Slot))
		{
			NewCanvas->SetLayout(Layout);
			NewCanvas->SetAutoSize(bAutoSize);
			NewCanvas->SetZOrder(ZOrder);
		}
		if (UOverlaySlot* NewOverlay = Cast<UOverlaySlot>(New->Slot))
		{
			NewOverlay->SetHorizontalAlignment(HAlign);
			NewOverlay->SetVerticalAlignment(VAlign);
			NewOverlay->SetPadding(SlotPadding);
		}
		if (UVerticalBoxSlot* NewV = Cast<UVerticalBoxSlot>(New->Slot))
		{
			NewV->SetPadding(SlotPadding); NewV->SetHorizontalAlignment(BoxHAlign); NewV->SetVerticalAlignment(BoxVAlign); NewV->SetSize(BoxSize);
		}
		if (UHorizontalBoxSlot* NewH = Cast<UHorizontalBoxSlot>(New->Slot))
		{
			NewH->SetPadding(SlotPadding); NewH->SetHorizontalAlignment(BoxHAlign); NewH->SetVerticalAlignment(BoxVAlign); NewH->SetSize(BoxSize);
		}
		// 숨김(Collapsed·Hidden)은 새 위젯이 넘겨받고 안에 들어갈 Old는 보이게, 보이던 것이면 Old 상태는 그대로 두고 새 위젯은 자기만 클릭을 받지 않음
		const bool bWasHidden = OldVisibility == ESlateVisibility::Collapsed || OldVisibility == ESlateVisibility::Hidden;
		New->SetVisibility(bWasHidden ? OldVisibility : ESlateVisibility::SelfHitTestInvisible);
		if (bWasHidden) Old->SetVisibility(ESlateVisibility::HitTestInvisible);
		return true;
	}

	UBorder* WrapInBorder(UUserWidget* Owner, UWidget* Child, FName BrushKey, const FMargin& Padding)
	{
		if (Owner == nullptr || Owner->WidgetTree == nullptr || Child == nullptr || Child->GetParent() == nullptr) return nullptr;
		FSlateBrush Brush;
		if (!MakeBrush(Owner, BrushKey, Brush)) return nullptr;
		UBorder* Border = Owner->WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
		Border->SetBrush(Brush);
		Border->SetPadding(Padding);
		if (!ReplaceInParent(Child, Border)) return nullptr;
		Border->SetContent(Child);
		return Border;
	}

	void ApplyTree(UUserWidget* Widget, bool bStrongShadow)
	{
		if (Widget == nullptr || Widget->WidgetTree == nullptr) return;
		// 그림자를 먼저 입히고 버튼 글자는 나중에(주 버튼은 그림자를 뺌) — ForEachWidget은 부모(버튼)를 자식(글자)보다 먼저 돈다
		Widget->WidgetTree->ForEachWidget([Widget, bStrongShadow](UWidget* Child)
		{
			if (UTextBlock* Text = Cast<UTextBlock>(Child)) ApplyShadow(Widget, Text, bStrongShadow);
		});
		Widget->WidgetTree->ForEachWidget([Widget](UWidget* Child)
		{
			const FString Name = Child->GetName();
			const FName Key = Name.StartsWith(TEXT("TxtTitle")) ? Title : Body;
			if (UTextBlock* Text = Cast<UTextBlock>(Child))
			{
				FSlateFontInfo Info = Text->GetFont();
				ApplyFont(Widget, Info, Key);
				Text->SetFont(Info);
			}
			else if (UEditableText* Edit = Cast<UEditableText>(Child))
			{
				FSlateFontInfo Info = Edit->GetFont();
				ApplyFont(Widget, Info, Key);
				Edit->SetFont(Info);
			}
			else if (UEditableTextBox* Box = Cast<UEditableTextBox>(Child))
			{
				FEditableTextBoxStyle Style = Box->GetWidgetStyle();
				ApplyFont(Widget, Style.TextStyle.Font, Key);
				// 입력칸 바탕은 밝으므로 글자색을 WBP마다 두지 않고 토큰 하나로 정한다(안내 글자는 Slate가 이 색을 흐리게 그림)
				const FSlateColor InputColor(Color(Widget, Token::TextInput, FLinearColor(0.02f, 0.015f, 0.01f)));
				Style.SetForegroundColor(InputColor);
				Style.SetFocusedForegroundColor(InputColor);
				Style.SetReadOnlyForegroundColor(InputColor);
				Style.TextStyle.SetColorAndOpacity(FSlateColor::UseForeground());
				Box->SetWidgetStyle(Style);
			}
			else if (UBorder* Border = Cast<UBorder>(Child))
			{
				const FName BrushKey = Name == TEXT("Panel") ? FName(TEXT("Window")) : Name == TEXT("SlotBg") ? Token::Slot : NAME_None;
				FSlateBrush Brush;
				if (!BrushKey.IsNone() && MakeBrush(Widget, BrushKey, Brush))
				{
					Border->SetBrush(Brush);
					// 칸 테두리는 흰 텍스처에 색을 곱한다 — 빈 칸 색(Slot_Empty), 아이템 칸은 등급 색으로 다시 칠함(UItemSlotWidget)
					Border->SetBrushColor(BrushKey == Token::Slot ? Color(Widget, Token::SlotEmpty) : FLinearColor::White);
				}
			}
			else if (UButton* Button = Cast<UButton>(Child))
			{
				if (Name.StartsWith(TEXT("Btn"))) ApplyButtonStyle(Widget, Button, Name.StartsWith(TEXT("BtnPrimary")));
			}
		});
	}
}
