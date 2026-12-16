#pragma once

#include "CoreMinimal.h"
#include "UI/JMUserWidget.h"
#include "ListRow.generated.h"

DECLARE_DELEGATE_OneParam(FOnListRowClicked, int32 /*Index*/);

// 공통 목록 줄(UI9, D-366) — WBP_ListRow(부모 이 클래스): RowButton(버튼) > TxtLabel(글자).
// 버튼 이름이 Btn으로 시작하지 않는 것은 일부러다 — 공용 버튼 틀(ApplyTree) 대신 줄 바탕색(Row·Row_Selected 토큰)을 쓴다.
// 창은 줄을 RowClass(WBP_ListRow)로 만들어 목록 패널에 넣고 Setup → SetRow로 채운다. 줄 번호는 클릭 때 OnRowClicked로 돌려준다.
UCLASS()
class JM_API UListRow : public UJMUserWidget
{
	GENERATED_BODY()

public:
	void Setup(int32 InIndex) { Index = InIndex; }
	void SetRow(const FString& Text, bool bSelected, const FLinearColor& TextColor);
	// 누를 수 없는 줄(파티원 목록 등): 바탕 없이 글자만, 클릭을 받지 않는다
	void SetClickable(bool bInClickable);

	FOnListRowClicked OnRowClicked;

	// 개발 확인용(에디터 MCP — 마우스 없이 줄을 누른다)
	UFUNCTION(BlueprintCallable, Category = "ListRow")
	void Click() { HandleClicked(); }

protected:
	virtual void NativeOnInitialized() override;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<class UButton> RowButton;
	UPROPERTY(meta = (BindWidget))
	TObjectPtr<class UTextBlock> TxtLabel;

private:
	UFUNCTION()
	void HandleClicked();
	void UpdateBackground();

	int32 Index = 0;
	bool bClickable = true;
	bool bSelected = false;
};
