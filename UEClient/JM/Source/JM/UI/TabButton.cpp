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
	JMUIStyle::ApplyTabStyle(this, BtnTab, TxtLabel, bSelected);
}

void UTabButton::HandleClicked()
{
	OnTabClicked.ExecuteIfBound(Index);
}
