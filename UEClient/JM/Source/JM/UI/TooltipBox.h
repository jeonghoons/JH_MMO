#pragma once

#include "CoreMinimal.h"
#include "UI/JMUserWidget.h"
#include "TooltipBox.generated.h"

// 공통 툴팁 상자(UI9, D-366) — WBP_Tooltip(부모 이 클래스): Panel(창 바탕) > TxtTitle·TxtBody·TxtSub.
// 쓰는 쪽은 위젯의 SetToolTip(이 위젯)으로 붙이고 SetContent로 채운다. 빈 줄은 숨긴다. (아이템 툴팁 적용은 UI11)
UCLASS()
class JM_API UTooltipBox : public UJMUserWidget
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category = "Tooltip")
	void SetContent(const FText& InTitle, const FText& InBody, const FText& InSub);

protected:
	virtual void NativeOnInitialized() override;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<class UTextBlock> TxtTitle;
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<class UTextBlock> TxtBody;
	// 보조 줄(흐린 색·작은 글)
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<class UTextBlock> TxtSub;
};
