#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "MyInteractionComponent.generated.h"

class AJMMyPlayer;
struct FMovementTableRow;

// 커서 모드 상호작용 대상(UI6, D-274)
enum class EJMPickKind : uint8 { None, Npc, Player, Portal };
struct FJMPickResult
{
	EJMPickKind Kind = EJMPickKind::None;
	int32 Id = 0;       // NPC·플레이어 = 오브젝트 id, 포털 = 포털 id
};

// 내 상호작용(CC9 D-327): F 키 안내·줍기·NPC·포털(A6.2·L4·L5·Q1), 커서 모드 피킹·플레이어 메뉴·직선 자동 걷기·커서 모양(UI6 D-274).
// AJMMyPlayer가 만들고, Tick은 켜지 않고 AJMMyPlayer::Tick이 TickInteraction을 부른다.
// **자동 걷기를 멈춰야 하는 새 상태를 추가하면 StopAutoWalk를 부른다.**
UCLASS(ClassGroup = (JM))
class JM_API UMyInteractionComponent : public UActorComponent
{
	GENERATED_BODY()
public:
	UMyInteractionComponent();

	// MovementTable 값(AJMMyPlayer::PossessedBy)
	void Configure(const FMovementTableRow& Row);

	// F 안내(0.1초마다)·커서 모양(0.1초마다)·자동 걷기
	void TickInteraction(float DeltaTime);

	// F 키(A6.2·L4·L5): NPC → 포털 → 바닥 드랍 순으로 지금 안내 중인 것에 상호작용한다. 결과는 서버 패킷으로 온다.
	void Interact();
	// NPC 상호작용(F 키·자동 걷기 도착이 함께 씀): 경매·퀘스트·상점 창을 연다. 이미 열려 있으면 bToggle일 때 닫는다(F 키). 하는 일이 없는 NPC면 false
	bool InteractWithNpc(int32 NpcId, bool bToggle = true);

	// 화면 좌표(뷰포트 픽셀)에 가장 가까운 NPC(하는 일이 있는)·다른 플레이어(살아 있는)·포털. 몸(발~머리)을 화면에 투영한 선분과의 거리로 고른다.
	FJMPickResult PickAtScreen(const FVector2D& ScreenPos) const;
	// 커서가 보일 때 월드를 클릭했다(창 위 클릭은 UI가 먼저 받는다). 우클릭 = 대상에 상호작용(NPC·포털 자동 걷기, 플레이어 메뉴),
	// 대상이 없거나 좌클릭이면 플레이어 메뉴를 닫고 창이 없으면 커서 모드를 끈다.
	void HandleCursorClick(bool bRightButton, const FVector2D& ScreenPos);
	void ClosePlayerMenu();

	// 자동 걷기 멈춤(방향키·공격·스킬·사망·순간이동·Room 이동·레벨 전환). Reason이 있으면 멈춘 이유를 알림 줄로
	void StopAutoWalk(const TCHAR* Reason = nullptr);
	bool IsAutoWalking() const { return AutoWalk.Kind != EJMPickKind::None; }

	// Room 변경(SC_ROOM_CHANGE): 자동 걷기·플레이어 메뉴·상호작용 대상(드랍·NPC·포털)은 옛 Room의 것이므로 지우고 안내 문구도 지운다.
	void ResetForRoomChange();

	// 개발용(InteractShow): 커서 모드·둘러보기·자동 걷기·마우스 아래 대상을 글로
	FString DevInteractState() const;

private:
	AJMMyPlayer* GetMyPlayer() const;
	class UJMUIManager* GetUIManager() const;

	// 줍기 안내(HUD)를 지금 가까운 드랍·NPC·포털에 맞춘다. 대상이 바뀔 때만 HUD를 고친다.
	void UpdateInteractPrompt();
	void OpenPlayerMenu(int32 PlayerId);
	void StartAutoWalk(EJMPickKind Kind, int32 Id);
	void TickAutoWalk();
	void UpdateHoverCursor();

	// 줍기 안내 대상(가장 가까운 드랍)과 다음 검사까지 남은 시간
	TWeakObjectPtr<class ADropItemActor> InteractTarget;
	float InteractCheckTimer = 0.f;
	bool bInteractPromptShown = false;
	// 안내 중인 상점 NPC의 오브젝트 id(0 = 없음). 드랍과 NPC 중 가까운 쪽 하나만 안내한다 (L4)
	int32 InteractNpcId = 0;
	// 안내 중인 포털 id(0 = 없음). 드랍·NPC가 없을 때만 안내한다 (L5)
	int32 InteractPortalId = 0;

	// 직선 자동 걷기: 대상(NPC·포털)과 시작 시각, 막힘 판정용 마지막 기준 위치·시각
	struct FAutoWalk
	{
		EJMPickKind Kind = EJMPickKind::None;
		int32 Id = 0;
		double StartTime = 0.0;          // 월드 초
		double CheckTime = 0.0;
		FVector CheckLocation = FVector::ZeroVector;
	};
	FAutoWalk AutoWalk;
	// 커서 모양 갱신 주기
	float CursorPickTimer = 0.f;
	// MovementTable
	float AutoWalkTimeoutSec = 10.f;
	float AutoWalkStuckSec = 1.f;
	float PickMaxDistCm = 3000.f;
	float PickScreenRadiusPx = 40.f;
};
