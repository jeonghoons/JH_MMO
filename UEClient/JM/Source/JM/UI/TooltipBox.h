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
	// 아이템 툴팁(UI11 U2): 제목 = 이름(등급 색), 본문 = 종류·능력치·필요 레벨, 보조 줄 = 수량(또는 상점 구매가)·판매가. 값은 ItemTable(표시용 — 권위는 서버)
	// BuyPrice > 0 = 상점 품목(수량 대신 "구매 N G")
	void SetItem(const struct FItemTableRow& Row, int64 Count, int64 BuyPrice = 0);
	// 화면에 띄운다: Avoid(보통 창 틀)의 오른쪽 바깥, 화면을 넘으면 왼쪽 바깥에 두고 세로는 Anchor(칸) 위쪽에 맞춘다.
	// Anchor에서 커서가 떠나거나 Anchor가 사라지면 스스로 내려간다(창이 닫힐 때도)
	void ShowBeside(class UWidget* Anchor, class UWidget* Avoid);
	void Hide();

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

	TWeakObjectPtr<class UWidget> AnchorWidget;
	TWeakObjectPtr<class UWidget> AvoidWidget;
	// 칸이 든 창 — 창이 접히면(칸 자신의 보이기 상태는 그대로) 내려간다
	TWeakObjectPtr<class UUserWidget> OwnerWindow;
	void PlaceBeside();

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<class UTextBlock> TxtTitle;
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<class UTextBlock> TxtBody;
	// 보조 줄(흐린 색·작은 글)
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<class UTextBlock> TxtSub;
};
