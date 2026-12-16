#include "UI/TabButton.h"

#include "Components/Button.h"
#include "Components/TextBlock.h"
#include "UI/UIStyle.h"

void UTabButton::NativeOnInitialized()
{
	Super::NativeOnInitialized();	// 공용 글꼴·버튼 틀(ApplyTree)
	if (TxtLabel)
	{
		FSlateFontInfo Info = TxtLabel->GetFont();
		JMUIStyle::ApplyTextStyle(this, Info, JMUIStyle::Body, JMUIStyle::Token::FontSizeRow);
		TxtLabel->SetFont(Info);
	}
	if (BtnTab) BtnTab->OnClicked.AddUniqueDynamic(this, &UTabButton::HandleClicked);
	SetSelected(bSelected);
}

void UTabButton::Setup(int32 InIndex, const FText& Label)
{
	Index = InIndex;
	if (TxtLabel) TxtLabel->SetText(Label);
}

void UTabButton::SetSelected(bool bInSelected)
{
	bSelected = bInSelected;
	if (TxtLabel == nullptr) return;
	const FLinearColor Color = bSelected ? JMUIStyle::Color(this, JMUIStyle::Token::TextHighlight, FLinearColor(1.f, 0.85f, 0.3f))
		: JMUIStyle::Color(this, TEXT("ButtonText"), FLinearColor(0.87f, 0.78f, 0.55f));
	TxtLabel->SetColorAndOpacity(FSlateColor(Color));
}

void UTabButton::HandleClicked()
{
	OnTabClicked.ExecuteIfBound(Index);
}
