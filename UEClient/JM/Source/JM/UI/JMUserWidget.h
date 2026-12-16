#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "JMUserWidget.generated.h"

// 프로젝트 UI 위젯의 공통 부모(D-270): 처음 만들어질 때 트리의 글자에 공용 글꼴(UIStyleTable)을 입힌다.
// 위젯 컴포넌트로 만든 위젯(이름표)은 NativeOnInitialized가 불리지 않으므로 직접 JMUIStyle을 부른다.
UCLASS(Abstract)
class JM_API UJMUserWidget : public UUserWidget
{
	GENERATED_BODY()
public:
	// 창 열림 페이드(UI11): 투명에서 OpenFadeSeconds 동안 나타난다. UJMUIManager가 창을 보이게 할 때 부른다
	void PlayOpenFade();

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	// 게임 화면 위에 바로 놓인 글자(HUD·채팅)는 진한 그림자(Text_ShadowStrong) — 창 안 글자는 옅은 그림자(Text_Shadow)
	virtual bool UseStrongShadow() const { return false; }

private:
	static constexpr float OpenFadeSeconds = 0.1f;
	float FadeElapsed = -1.f;	// 음수 = 페이드 없음
};
