#pragma once

#include "CoreMinimal.h"

class UProgressBar;
class UUserWidget;

// 지연 바(UI11): 값이 줄면 줄어든 만큼 밝은 바가 HoldSeconds 동안 남았다가 따라 줄어든다(HP 바 — 얼마나 맞았는지 보임). 늘면 바로 맞춘다.
// 쓰는 쪽: 위젯이 만들어질 때 Attach(위젯, 본 바) 한 번 → 값이 바뀔 때 SetPercent(본 바 대신) → 위젯 NativeTick에서 Tick.
// Attach는 본 바 바로 아래(같은 부모 패널의 앞 순서)에 지연 바를 하나 만들고, 본 바의 틀(바탕)은 지연 바로 옮긴다.
struct JM_API FBarTrail
{
	void Attach(UUserWidget* Owner, UProgressBar* MainBar);
	void SetPercent(float Percent);
	void Tick(float DeltaSeconds);

private:
	void Apply();

	TWeakObjectPtr<UProgressBar> Main;
	TWeakObjectPtr<UProgressBar> Trail;
	float Target = 1.f;		// 본 바 값
	float Shown = 1.f;		// 지연 바 값(Target 이상)
	float Hold = 0.f;		// 줄어들기 시작할 때까지 남은 초
	bool bHasValue = false;	// 첫 값은 지연 없이 맞춘다
	// UIStyleTable의 Bar_TrailHoldSec·Bar_TrailDrainPerSec(Attach가 읽음). 여기 값은 행이 없을 때의 대비용이다
	float HoldSeconds = 0.4f;
	float DrainPerSecond = 0.8f;	// 1초에 바 80%만큼 줄어듦
};
