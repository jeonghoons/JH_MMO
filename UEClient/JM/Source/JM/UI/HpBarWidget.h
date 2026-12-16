#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "UI/JMUserWidget.h"
#include "UI/BarTrail.h"
#include "HpBarWidget.generated.h"

class UProgressBar;

UCLASS()
class JM_API UHpBarWidget : public UJMUserWidget
{
    GENERATED_BODY()

public:
    void UpdateHp(float CurrentHp, float MaxHp);

protected:
    // 몬스터 머리 위 HP 바(UI11 U5): 틀(BarFrame) + 지연 바(FBarTrail — 내 HP 바와 같은 부품).
    // 위젯 컴포넌트가 만든 위젯은 NativeOnInitialized가 불리지 않으므로 Initialize에서 꾸민다(Q1 함정)
    virtual bool Initialize() override;
    virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

    UPROPERTY(meta = (BindWidget))
    UProgressBar* HpProgressBar;

private:
    FBarTrail HpTrail;
};
