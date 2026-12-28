#include "UI/NameplateWidget.h"
#include "JMLog.h"
#include "UI/UIStyle.h"
#include "Blueprint/WidgetTree.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Fonts/SlateFontInfo.h"
#include "Managers/JMQuestManager.h"

namespace
{
	UTextBlock* MakeLine(UWidgetTree* Tree, UVerticalBox* Box, int32 FontSize, int32 Outline, const FLinearColor& Color)
	{
		UTextBlock* Text = Tree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
		FSlateFontInfo FontInfo = Text->GetFont();
		JMUIStyle::ApplyFont(Tree->GetTypedOuter<UUserWidget>(), FontInfo, JMUIStyle::Title);   // 이름표는 제목 글꼴(D-270)
		FontInfo.Size = FontSize;
		// 밝은 배경(나무 벽·하늘)에서도 읽히게 검은 외곽선
		FontInfo.OutlineSettings.OutlineSize = Outline;
		FontInfo.OutlineSettings.OutlineColor = FLinearColor::Black;
		Text->SetFont(FontInfo);
		Text->SetColorAndOpacity(FSlateColor(Color));
		Text->SetJustification(ETextJustify::Center);
		if (UVerticalBoxSlot* BoxSlot = Box->AddChildToVerticalBox(Text)) BoxSlot->SetHorizontalAlignment(HAlign_Center);
		return Text;
	}
}

bool UNameplateWidget::Initialize()
{
	const bool bFirst = Super::Initialize();
	// WBP 없이 쓰면 트리가 비어 있으므로 여기서 만든다.
	if (bFirst && WidgetTree && WidgetTree->RootWidget == nullptr)
	{
		UVerticalBox* Box = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
		WidgetTree->RootWidget = Box;
		// 색은 토큰(UI11): 표식 = 강조 금색, 이름 = 본문 색 + 진한 그림자(게임 화면 위 글자)
		TxtMarker = MakeLine(WidgetTree, Box, 26, 2, JMUIStyle::Color(this, JMUIStyle::Token::TextHighlight, FLinearColor(1.f, 0.82f, 0.15f)));
		TxtName = MakeLine(WidgetTree, Box, 14, 1, JMUIStyle::Color(this, JMUIStyle::Token::TextPrimary, FLinearColor(0.92f, 0.9f, 0.85f)));
		JMUIStyle::ApplyShadow(this, TxtMarker, true);
		JMUIStyle::ApplyShadow(this, TxtName, true);
	}
	if (bFirst) SetVisibility(ESlateVisibility::HitTestInvisible);
	return bFirst;
}

void UNameplateWidget::NativeConstruct()
{
	Super::NativeConstruct();
	if (UJMQuestManager* Quest = GetGameInstance() ? GetGameInstance()->GetSubsystem<UJMQuestManager>() : nullptr)
	{
		QuestChangedHandle = Quest->OnQuestChanged.AddUObject(this, &UNameplateWidget::RefreshMarker);
	}
	RefreshMarker();
}

void UNameplateWidget::NativeDestruct()
{
	if (UJMQuestManager* Quest = GetGameInstance() ? GetGameInstance()->GetSubsystem<UJMQuestManager>() : nullptr)
	{
		Quest->OnQuestChanged.Remove(QuestChangedHandle);
	}
	Super::NativeDestruct();
}

void UNameplateWidget::Setup(const FString& Name, int32 InNpcTemplateId)
{
	NpcTemplateId = InNpcTemplateId;
	if (TxtName) TxtName->SetText(FText::FromString(Name));
	RefreshMarker();
}

void UNameplateWidget::SetupLine(const FString& Line, const FLinearColor& Color)
{
	bSingleLine = true;
	NpcTemplateId = 0;
	if (TxtName)
	{
		TxtName->SetText(FText::FromString(Line));
		TxtName->SetColorAndOpacity(FSlateColor(Color));
	}
	RefreshMarker();
}

void UNameplateWidget::SetNameShown(bool bShow)
{
	if (TxtName == nullptr) return;
	const ESlateVisibility Want = bShow ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Hidden;
	if (TxtName->GetVisibility() != Want) TxtName->SetVisibility(Want);
}

FVector2D UNameplateWidget::GetNameSize()
{
	if (TxtName == nullptr) return FVector2D::ZeroVector;
	if (TxtName->GetDesiredSize().IsNearlyZero()) ForceLayoutPrepass();
	return TxtName->GetDesiredSize();
}

FString UNameplateWidget::GetNameText() const
{
	return TxtName ? TxtName->GetText().ToString() : FString();
}

void UNameplateWidget::RefreshMarker()
{
	if (TxtMarker == nullptr) return;
	// 한 줄 이름표는 표식 줄 자리도 남기지 않는다(머리 위 점에 이름이 바로 붙게)
	if (bSingleLine)
	{
		TxtMarker->SetVisibility(ESlateVisibility::Collapsed);
		return;
	}
	const UJMQuestManager* Quest = GetGameInstance() ? GetGameInstance()->GetSubsystem<UJMQuestManager>() : nullptr;
	const FString Marker = (Quest && NpcTemplateId != 0) ? Quest->GetNpcMarker(NpcTemplateId) : FString();
	if (Marker != ShownMarker)
	{
		UE_LOG(LogJMUI, Log, TEXT("Nameplate: npc template=%d marker='%s'"), NpcTemplateId, *Marker);
		ShownMarker = Marker;
	}
	TxtMarker->SetText(FText::FromString(Marker));
	// 표식이 없어도 줄 높이는 남겨 이름 위치가 흔들리지 않게 한다.
	TxtMarker->SetVisibility(Marker.IsEmpty() ? ESlateVisibility::Hidden : ESlateVisibility::HitTestInvisible);
}
