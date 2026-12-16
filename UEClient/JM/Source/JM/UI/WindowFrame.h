#pragma once

#include "CoreMinimal.h"
#include "UI/JMUserWidget.h"
#include "WindowFrame.generated.h"

DECLARE_MULTICAST_DELEGATE(FOnWindowFrameClose);

// 공통 창 틀(UI9, D-366) — WBP_Window(부모 이 클래스). 각 창 WBP는 이 틀을 이름 "Frame"으로 하나 넣고 내용을 Content 칸(NamedSlot)에 둔다.
//   Panel(창 바탕 Border, 공용 브러시) > [TitleBar(SizeBox — TxtTitle·BtnClose) + Content(NamedSlot)]
// - 제목: Title 속성(창 WBP에서 지정) 또는 SetTitle. 크기·여백·제목줄 높이는 UIStyleTable 토큰
// - 닫기: BtnClose → OnCloseClicked. 창이 NativeConstruct에서 자기 닫기 함수에 연결한다(창마다 닫는 길이 다름 — 매니저 Close·ToggleWidget)
// - 끌기: 제목줄을 왼쪽 버튼으로 끌면 틀(과 내용)이 RenderTranslation으로 움직인다. 창 바깥 화면(부모 위젯) 안으로 고정하고,
//   옮긴 거리는 UJMUIManager에 창 클래스 이름으로 저장해 레벨 전환으로 다시 만들어져도 유지한다(접속 중만).
//   창·틀 크기나 배치 기준점이 바뀌어도(첫 배치·해상도 변경·내용 변화) 매 틱 범위를 확인해 다시 고정한다 — 제목줄이 화면 밖에 남아 되돌릴 수 없게 되는 것을 막음
UCLASS()
class JM_API UWindowFrame : public UJMUserWidget
{
	GENERATED_BODY()

public:
	void SetTitle(const FText& InTitle);
	// 닫기 X를 숨긴다(거래 창처럼 닫기 대신 창 안의 취소·거절로만 끝나는 창, UI11)
	void SetCloseVisible(bool bVisible);

	FOnWindowFrameClose OnCloseClicked;

	// 개발 확인용(에디터 MCP — 마우스 없이 끌기·닫기를 부른다). 옮긴 뒤 고정까지 적용한다
	UFUNCTION(BlueprintCallable, Category = "Window")
	void MoveBy(FVector2D Delta);
	UFUNCTION(BlueprintCallable, Category = "Window")
	void CloseByButton();

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	virtual FReply NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual FReply NativeOnMouseMove(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual FReply NativeOnMouseButtonUp(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual void NativeOnMouseCaptureLost(const FCaptureLostEvent& CaptureLostEvent) override;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Window")
	FText Title;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<class UBorder> Panel;
	// 제목줄(끌기 영역). SizeBox면 높이를 TitleBarHeight 토큰으로 맞춘다
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<class UWidget> TitleBar;
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<class UTextBlock> TxtTitle;
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<class UButton> BtnClose;

private:
	UFUNCTION()
	void HandleCloseClicked();

	// 이 틀을 넣은 창 위젯(위치 저장 키·고정 범위)
	UUserWidget* GetOwnerWindow() const;
	// 옮긴 거리를 창 바깥 화면 안으로 자른다(배치가 아직 없으면 그대로)
	FVector2D ClampOffset(const FVector2D& Offset) const;
	void ApplyOffset(const FVector2D& Offset, bool bSave);

	bool bDragging = false;
	FVector2D DragStartScreen = FVector2D::ZeroVector;
	FVector2D DragStartOffset = FVector2D::ZeroVector;
};
