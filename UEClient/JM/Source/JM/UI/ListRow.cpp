#include "UI/ListRow.h"

#include "Components/Button.h"
#include "Components/ButtonSlot.h"
#include "Components/TextBlock.h"
#include "UI/UIStyle.h"

void UListRow::NativeOnInitialized()
{
	Super::NativeOnInitialized();	// 공용 글꼴(ApplyTree)

	if (TxtLabel)
	{
		FSlateFontInfo Info = TxtLabel->GetFont();
		JMUIStyle::ApplyTextStyle(this, Info, JMUIStyle::Body, JMUIStyle::Token::FontSizeRow);
		TxtLabel->SetFont(Info);
		if (UButtonSlot* ButtonSlot = Cast<UButtonSlot>(TxtLabel->Slot))
		{
			ButtonSlot->SetHorizontalAlignment(HAlign_Left);
			ButtonSlot->SetPadding(FMargin(JMUIStyle::Value(this, JMUIStyle::Token::RowPadX, 8.f), JMUIStyle::Value(this, JMUIStyle::Token::RowPadY, 3.f)));
		}
	}
	if (RowButton) RowButton->OnClicked.AddUniqueDynamic(this, &UListRow::HandleClicked);
	UpdateBackground();
}

void UListRow::SetRow(const FString& Text, bool bInSelected, const FLinearColor& TextColor)
{
	if (TxtLabel)
	{
		TxtLabel->SetText(FText::FromString(Text));
		TxtLabel->SetColorAndOpacity(FSlateColor(TextColor));
	}
	bSelected = bInSelected;
	UpdateBackground();
}

void UListRow::SetClickable(bool bInClickable)
{
	bClickable = bInClickable;
	if (RowButton) RowButton->SetVisibility(bClickable ? ESlateVisibility::Visible : ESlateVisibility::HitTestInvisible);
	UpdateBackground();
}

void UListRow::UpdateBackground()
{
	if (RowButton == nullptr) return;
	const FLinearColor Color = bSelected ? JMUIStyle::Color(this, JMUIStyle::Token::RowSelected, FLinearColor(0.55f, 0.40f, 0.10f))
		: bClickable ? JMUIStyle::Color(this, JMUIStyle::Token::Row, FLinearColor(0.10f, 0.10f, 0.12f))
		: FLinearColor::Transparent;
	RowButton->SetBackgroundColor(Color);
}

void UListRow::HandleClicked()
{
	if (bClickable) OnRowClicked.ExecuteIfBound(Index);
}
