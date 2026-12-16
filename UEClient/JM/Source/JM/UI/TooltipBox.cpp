#include "UI/TooltipBox.h"

#include "Components/TextBlock.h"
#include "UI/UIStyle.h"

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
}

void UTooltipBox::SetContent(const FText& InTitle, const FText& InBody, const FText& InSub)
{
	SetLine(TxtTitle, InTitle);
	SetLine(TxtBody, InBody);
	SetLine(TxtSub, InSub);
}
