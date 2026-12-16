#pragma once

#include "CoreMinimal.h"
#include "UI/JMUserWidget.h"
#include "TabButton.generated.h"

DECLARE_DELEGATE_OneParam(FOnTabClicked, int32 /*Index*/);

// 공통 탭 버튼(UI9, D-366) — WBP_Tab(부모 이 클래스): BtnTab(공용 버튼 틀) > TxtLabel.
// 창은 탭마다 Setup(번호, 글)로 채우고 OnTabClicked를 받아 고른 탭만 SetSelected(true)로 둔다(고른 탭 글자 = Text_Highlight).
// 밑줄 탭(UI11, D-368 B안): 바탕 없음, 고른 탭 = 금 밑줄(TabSelected), 호버 = 옅은 밑줄(TabHover)
UCLASS()
class JM_API UTabButton : public UJMUserWidget
{
	GENERATED_BODY()

public:
	void Setup(int32 InIndex, const FText& Label);
	UFUNCTION(BlueprintCallable, Category = "Tab")
	void SetSelected(bool bInSelected);

	FOnTabClicked OnTabClicked;

protected:
	virtual void NativeOnInitialized() override;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<class UButton> BtnTab;
	UPROPERTY(meta = (BindWidget))
	TObjectPtr<class UTextBlock> TxtLabel;

private:
	UFUNCTION()
	void HandleClicked();

	int32 Index = 0;
	bool bSelected = false;
};
