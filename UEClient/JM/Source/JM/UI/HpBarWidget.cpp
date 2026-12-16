#include "HpBarWidget.h"
#include "Components/ProgressBar.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Blueprint/WidgetTree.h"

bool UHpBarWidget::Initialize()
{
    const bool bFirst = Super::Initialize();
    if (bFirst && WidgetTree && HpProgressBar && WidgetTree->RootWidget == HpProgressBar)
    {
        // 지연 바를 본 바 뒤에 겹치려면 부모가 필요하다 — WBP는 바 하나가 뿌리라 오버레이로 감싼다
        UOverlay* Root = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass());
        WidgetTree->RootWidget = Root;
        if (UOverlaySlot* BarSlot = Cast<UOverlaySlot>(Root->AddChild(HpProgressBar)))
        {
            // 새 오버레이 칸은 왼쪽 위 정렬이 기본 — 컴포넌트 크기(150×20)를 채우게(지연 바도 이 정렬을 복사함)
            BarSlot->SetHorizontalAlignment(HAlign_Fill);
            BarSlot->SetVerticalAlignment(VAlign_Fill);
        }
    }
    // 부모가 있으면 지연 바를 붙인다(뿌리 교체와 분리 — WBP에서 바를 다른 패널 아래로 옮겨도 붙음)
    if (bFirst && HpProgressBar && HpProgressBar->GetParent()) HpTrail.Attach(this, HpProgressBar);
    if (bFirst) SetVisibility(ESlateVisibility::HitTestInvisible);
    return bFirst;
}

void UHpBarWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
    Super::NativeTick(MyGeometry, InDeltaTime);
    HpTrail.Tick(InDeltaTime);
}

void UHpBarWidget::UpdateHp(float CurrentHp, float MaxHp)
{
    if (HpProgressBar && MaxHp > 0.f)
    {
        // ProgressBar의 Percent는 0.0 ~ 1.0 사이의 값입니다.
        HpTrail.SetPercent(CurrentHp / MaxHp);   // 본 바 + 지연 바(줄면 0.4초 뒤 따라 줄어듦)
    }
}
