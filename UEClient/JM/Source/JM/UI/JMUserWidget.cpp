#include "UI/JMUserWidget.h"

#include "UI/UIStyle.h"

void UJMUserWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	JMUIStyle::ApplyTree(this, UseStrongShadow());
}

void UJMUserWidget::PlayOpenFade()
{
	FadeElapsed = 0.f;
	SetRenderOpacity(0.f);
}

void UJMUserWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	if (FadeElapsed < 0.f) return;
	FadeElapsed += InDeltaTime;
	const float Alpha = FMath::Clamp(FadeElapsed / OpenFadeSeconds, 0.f, 1.f);
	SetRenderOpacity(Alpha);
	if (Alpha >= 1.f) FadeElapsed = -1.f;
}
