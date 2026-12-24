#include "UI/BarTrail.h"

#include "Blueprint/UserWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Brushes/SlateNoResource.h"
#include "Components/OverlaySlot.h"
#include "Components/PanelWidget.h"
#include "Components/ProgressBar.h"
#include "UI/UIStyle.h"

void FBarTrail::Attach(UUserWidget* Owner, UProgressBar* MainBar)
{
	if (MainBar == nullptr || Trail.IsValid()) return;
	Main = MainBar;		// 지연 바를 못 만들어도 본 바 값은 SetPercent로 맞춘다
	HoldSeconds = JMUIStyle::Value(Owner, JMUIStyle::Token::BarTrailHoldSec, HoldSeconds);
	DrainPerSecond = JMUIStyle::Value(Owner, JMUIStyle::Token::BarTrailDrainPerSec, DrainPerSecond);
	if (Owner == nullptr || Owner->WidgetTree == nullptr) return;
	UPanelWidget* Parent = MainBar->GetParent();
	if (Parent == nullptr) return;

	UProgressBar* TrailBar = Owner->WidgetTree->ConstructWidget<UProgressBar>(UProgressBar::StaticClass());
	Parent->InsertChildAt(Parent->GetChildIndex(MainBar), TrailBar);
	if (UOverlaySlot* TrailSlot = Cast<UOverlaySlot>(TrailBar->Slot))
	{
		const UOverlaySlot* MainSlot = Cast<UOverlaySlot>(MainBar->Slot);
		TrailSlot->SetHorizontalAlignment(MainSlot ? MainSlot->GetHorizontalAlignment() : HAlign_Fill);
		TrailSlot->SetVerticalAlignment(MainSlot ? MainSlot->GetVerticalAlignment() : VAlign_Fill);
		if (MainSlot) TrailSlot->SetPadding(MainSlot->GetPadding());
	}
	// 틀은 아래(지연 바)에, 본 바는 채움만 — 그래야 지연 바가 본 바 뒤로 보인다
	JMUIStyle::StyleBar(Owner, TrailBar, true);
	JMUIStyle::StyleBar(Owner, MainBar, false);
	TrailBar->SetFillColorAndOpacity(JMUIStyle::Color(Owner, JMUIStyle::Token::BarTrail, FLinearColor(1.f, 0.9f, 0.75f, 0.85f)));
	TrailBar->SetVisibility(ESlateVisibility::HitTestInvisible);
	Trail = TrailBar;
	Apply();
}

void FBarTrail::SetPercent(float Percent)
{
	Percent = FMath::Clamp(Percent, 0.f, 1.f);
	if (!bHasValue || Percent >= Shown || Percent > Target)   // 늘면(회복) 지연 바도 바로 맞춤 — 줄어드는 도중이라도
	{
		Shown = Percent;
		Hold = 0.f;
	}
	else if (Percent < Target && Shown <= Target + KINDA_SMALL_NUMBER)
	{
		// 새로 줄기 시작함 — 잠깐 멈췄다가 따라감(이미 따라가는 중이면 그대로 이어감)
		Hold = HoldSeconds;
	}
	Target = Percent;
	bHasValue = true;
	Apply();
}

void FBarTrail::Tick(float DeltaSeconds)
{
	if (Shown <= Target) return;
	if (Hold > 0.f)
	{
		Hold -= DeltaSeconds;
		return;
	}
	Shown = FMath::Max(Target, Shown - DrainPerSecond * DeltaSeconds);
	Apply();
}

void FBarTrail::Apply()
{
	if (Main.IsValid()) Main->SetPercent(Target);
	if (Trail.IsValid()) Trail->SetPercent(Shown);
}
