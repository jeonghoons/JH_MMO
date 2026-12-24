// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "JMPlayerController.generated.h"

/**
 *
 */
UCLASS()
class JM_API AJMPlayerController : public APlayerController
{
	GENERATED_BODY()

public:
	AJMPlayerController();

protected:
	virtual void BeginPlay() override;
	virtual void SetupInputComponent() override;

	// 조작(UI6, D-274): Ctrl = 커서 모드 켜고 끄기(UJMUIManager), Left Alt를 누르는 동안 = 둘러보기(카메라만 돌고 이동 방향 고정),
	// Esc = 플레이어 메뉴 닫기, 마우스 휠 = 카메라 거리(커서가 보이면 무시).
	void OnCursorModeToggle();
	void OnFreeLookPressed();
	void OnFreeLookReleased();
	void OnEscapePressed();
	void OnZoomIn();
	void OnZoomOut();

public:
    UFUNCTION(BlueprintCallable, Category = "UI")
    void OnChatKeyPressed();

    // 개발용 콘솔 명령(Give·Equip·Shop*·Auction*·Quest*·Party*·CursorMode …)은 Debug/JMCheatManager.h(CheatClass)에 있다(CC7, D-328).

protected:
    UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "UI")
    TSubclassOf<class UUserWidget> ChatWidgetClass;

    // Crosshair shown at the screen center. Set this in BP_JMPlayerController (e.g. WBP_Crosshair).
    UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "UI")
    TSubclassOf<class UUserWidget> CrosshairWidgetClass;
};
