#pragma once

#include "CoreMinimal.h"
#include "Player/JMPlayer.h"
#include "Player/QuickSlot.h"
#include "Player/Components/MyInteractionComponent.h"
#include "JMMyPlayer.generated.h"

struct FInputActionValue;
class USpringArmComponent;
class UCameraComponent;
class UInputAction;
struct FSkillTableRow;

UCLASS()
class JM_API AJMMyPlayer : public AJMPlayer
{
	GENERATED_BODY()
public:
	AJMMyPlayer();

protected:
	virtual void BeginPlay() override;
	virtual void PossessedBy(AController* NewController) override;
	virtual void SetupPlayerInputComponent(class UInputComponent* PlayerInputComponent) override;
	virtual void Tick(float DeltaTime) override;
	void Move(const FInputActionValue& Value);
	void Look(const FInputActionValue& Value);
	void OnAttackInput();
	// 숫자키 N(Index = N-1): 칸 내용이 스킬이면 조준 진입(조준 중에 같은 칸이면 취소), 빈 칸은 무시
	void OnQuickSlotInput(int32 Index);
	void OnCancelAimInput();
	void OnInventoryInput();
	// F 키(A6.2·L4·L5): NPC·포털·바닥 드랍 상호작용(UMyInteractionComponent::Interact). 결과는 서버 패킷으로 온다.
	void OnInteractInput();
	// P 키(DG2): 파티 창 여닫기
	void OnPartyInput();
	// K 키(A6.3b, D-234): 경매 창을 조회 모드로 여닫는다(검색·구매·내 목록 보기). 등록·취소·수령은 경매 NPC 앞에서 F 키로 연다.
	void OnAuctionInput();
	void OnQuestInput();
	// 우클릭 입력(IA_CancelAim): 조준 중이면 취소, 커서가 보이면 커서 자리 상호작용(UI6, D-274)
	void OnRightClickInput();

public:
	// HUD 메뉴 버튼(UI8, D-277)이 단축키와 같은 처리를 부른다.
	// 개발용 콘솔 명령(A7.4 시연 자동 플레이, D-311 — UJMCheatManager의 Interact·QuickSlot)이 키 입력과 같은 처리를 부른다.
	void DevInteract() { OnInteractInput(); }
	void DevQuickSlot(int32 Index) { OnQuickSlotInput(Index); }
	void ToggleInventoryWindow() { OnInventoryInput(); }
	void ToggleQuestWindow() { OnQuestInput(); }
	void TogglePartyWindow() { OnPartyInput(); }
	void ToggleAuctionWindow() { OnAuctionInput(); }

	// ---- 커서 모드 상호작용(UI6, D-274) — UMyInteractionComponent(Interaction)로 넘긴다(설명은 그쪽) ----
	FPickResult PickAtScreen(const FVector2D& ScreenPos) const;
	void HandleCursorClick(bool bRightButton, const FVector2D& ScreenPos);
	void StopAutoWalk(const TCHAR* Reason = nullptr);
	bool IsAutoWalking() const;
	FString DevInteractState() const;
	// 둘러보기(Left Alt 누르는 동안): 이동 방향을 누른 순간의 카메라 방향으로 고정하고 카메라만 돈다.
	void SetFreeLook(bool bEnable);
	bool IsFreeLook() const { return bFreeLook; }

public:
	FORCEINLINE class USpringArmComponent* GetCameraBoom() const { return CameraBoom; }
	// 마우스 휠 한 칸(+1 = 멀리, -1 = 가까이). 커서가 보이는 동안에는 창 스크롤과 겹치지 않게 무시한다. 거리는 Tick이 부드럽게 따라간다
	void ZoomCamera(int32 Steps);

public:
	// 서버가 내 이동을 거부했을 때(SC_MOVE 보정) 서버 위치로 돌아가고, 이후 이동 패킷에 그 순번을 싣는다. (서버 권위 이동, S1)
	void ApplyServerCorrection(const Protocol::PositionInfo& ServerPos, uint32 Seq);

	// 스킬 조준(MC4.2d-1, DECISIONS 2026-11-09): 내 조준 상태는 로컬이 권위다. 서버가 본인에게 보낸 해제(거부·시간 초과)는
	// Seq가 지금 조준의 것일 때만 반영한다(늦게 온 옛 응답이 새 조준을 끄지 않게).
	void OnServerAimOff(uint32 Seq);
	// 내 무기가 바뀌면 조준을 끈다. 서버에도 끄기를 보낸다(서버가 이미 해제했으면 무시).
	void CancelLocalAim();
	// 서버가 적용한 스킬 쿨타임(SC_PLAYER_ATTACK.cooldown_ms)을 기록한다. 쿨타임 중에는 조준에 들어가지 않는다.
	void NoteSkillCooldown(int32 SkillId, int32 CooldownMs);
	int32 GetSkillCooldownRemainMs(int32 SkillId) const;
	virtual void OnDead() override;

	// 아래 시전·조준 함수는 UMyCastComponent(CastComp)로 넘긴다(CC9, D-327 — 부르는 쪽을 바꾸지 않으려고 액터에 남김).
	// 선반영(CP1, D-211·D-212): 내 스킬·공격은 CastSkillSlot이 입력 즉시 몽타주·이펙트·쿨타임을 시작하고 요청 순번을 붙여 보낸다.
	// ConfirmCast = 내 SC_PLAYER_ATTACK. true면 먼저 시작한 시전이므로 다시 재생하지 않는다. false = 순번 0이거나 서버가 다른 스킬로 확정(먼저 시작한 것은 되돌림).
	bool ConfirmCast(uint32 Seq, int32 SkillId, float AimX, float AimY);
	// RollbackCast = SC_ATTACK_RESULT(거부). 순번이 응답을 기다리는 시전과 같을 때만 몽타주·이펙트·쿨타임·잠금을 되돌린다.
	// Result = Protocol::AttackResult, RemainMs = ACTING·COOLDOWN일 때 서버 기준 남은 시간(로컬 시각을 거기에 맞춘다).
	void RollbackCast(uint32 Seq, int32 Result, int32 RemainMs);
	// 개발용(콘솔 AutoAttack·AttackStats): 시전할 수 있게 되는 첫 프레임마다 Slot을 Count번 시전한다 / 보낸·확정·거부 수를 글로 돌려준다.
	void DevAutoAttack(int32 Count, int32 Slot);
	FString DevAttackStats(bool bReset);
	// 개발용(콘솔 AimProbe·ApproachMonster, GP6): 조준 거리 점검 글 / 몬스터까지 정확한 XY 거리에 서기
	FString DevAimProbe(int32 Slot) const;
	void DevApproachMonster(int32 ObjectId, float DistCm, int32 CastSlot);
	// 내 부활(SC_REVIVE): 서버 위치로 옮기고 이후 이동에 실을 보정 순번을 받는다.
	void OnMyRevive(const Protocol::PositionInfo& Pos, int32 Hp, uint32 Seq);
	// 내 순간이동(SC_TELEPORT, L5 포털): 서버 위치로 옮기고 이후 이동에 실을 보정 순번을 받는다.
	void OnMyTeleport(const Protocol::PositionInfo& Pos, uint32 Seq);
	// 내 Room 변경(SC_ROOM_CHANGE, DG3b): 응답 대기 중인 시전·조준·잠금·상호작용 대상을 정리한다. 스킬 쿨타임 표시는 서버가 이어 가므로 그대로 둔다.
	// 죽은 상태에서 불러도 된다(부활 이동 — 뒤따르는 SC_REVIVE가 부활 창을 닫는다).
	void ResetForRoomChange();

	// 레벨이 바뀌는 Room 이동(SC_ROOM_CHANGE의 map_name이 다른 레벨, DG3c-2): 이 액터는 레벨과 함께 사라지고 새 레벨에서 다시 만들어진다.
	// 서버는 순번·쿨타임을 이어 가므로(되돌리지 않음) 카메라 거리와 함께 옛 액터에서 꺼내(GetTravelState) UJMObjectManager가 들고 있다가 새 액터에 넣는다(ApplyTravelState).
	// **레벨 전환 너머로 이어져야 하는 내 캐릭터 상태를 추가하면 이 두 함수와 UJMObjectManager::FRoomTravelCarry에 함께 넣는다.**
	void GetTravelState(uint32& OutAttackSeq, uint32& OutAimSeq, TMap<int32, double>& OutSkillCooldownEnd, float& OutCameraZoomCm) const;
	// InCorrectionSeq = SC_ROOM_CHANGE.correction_seq(서버는 순번이 다른 이동을 모두 버린다). HUD 쿨타임 표시도 남은 시간으로 다시 맞춘다.
	void ApplyTravelState(uint32 InCorrectionSeq, uint32 InAttackSeq, uint32 InAimSeq, const TMap<int32, double>& InSkillCooldownEnd, float InCameraZoomCm);
	// 레벨이 열리기를 기다리는 동안(서버는 로딩 대기 — 이동·공격·포털 요청을 버린다) 입력과 이동 패킷을 막는다. 되돌리지 않는다(액터가 곧 사라짐).
	void LockForLevelTravel();

	// 액티브 칸(D-148): 칸 수 = QuickSlotActions 수. 지금은 규칙 배치 — 칸 N = 현재 무기의 SkillTable 슬롯 N(없으면 빈 칸).
	// 무기가 바뀌면 다시 부른다(UJMObjectManager가 스폰·장비 변경 때 부르고 HUD에 넘긴다).
	void RebuildQuickSlots();
	const TArray<FQuickSlot>& GetQuickSlots() const { return QuickSlots; }

protected:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Input")
	class UInputMappingContext* DefaultMappingContext;

	UPROPERTY(EditAnywhere, Category = "Input")
	UInputAction* MoveAction;
	UPROPERTY(EditAnywhere, Category = "Input")
	UInputAction* LookAction;
	UPROPERTY(EditAnywhere, Category = "Input")
	UInputAction* MouseLookAction;

	// 전투 입력 (A2.2c): 좌클릭 = 일반공격/조준 스킬 확정, 숫자키 = 액티브 칸(스킬이면 조준 진입), 우클릭 = 조준 취소
	UPROPERTY(EditAnywhere, Category = "Input")
	UInputAction* AttackAction;
	// 액티브 칸 입력(D-148). 인덱스 0 = 숫자키 1(IA_Skill1), 1~4 = IA_QuickSlot2~5. 칸 수도 이 배열 길이로 정한다.
	UPROPERTY(EditAnywhere, Category = "Input")
	TArray<TObjectPtr<UInputAction>> QuickSlotActions;
	UPROPERTY(EditAnywhere, Category = "Input")
	UInputAction* CancelAimAction;
	// 인벤토리·장비창 여닫기(I 키, A6.1)
	UPROPERTY(EditAnywhere, Category = "Input")
	TObjectPtr<UInputAction> InventoryAction;
	// 상호작용(F 키, A6.2): 지금은 바닥 드랍 줍기
	UPROPERTY(EditAnywhere, Category = "Input")
	TObjectPtr<UInputAction> InteractAction;
	// 파티 창 여닫기(P 키, DG2). 거래 요청 T·파티 초대 G 키는 우클릭 플레이어 메뉴로 바뀌어 없앴다(UI6, D-274)
	UPROPERTY(EditAnywhere, Category = "Input")
	TObjectPtr<UInputAction> PartyAction;
	// 경매 창 여닫기(K 키, A6.3b)
	UPROPERTY(EditAnywhere, Category = "Input")
	TObjectPtr<UInputAction> AuctionAction;
	// 퀘스트 목록 여닫기(L 키, Q1)
	UPROPERTY(EditAnywhere, Category = "Input")
	TObjectPtr<UInputAction> QuestAction;

	// 둘러보기 중이면 이동 기준 방향(누른 순간의 카메라 yaw)
	bool bFreeLook = false;
	float FreeLookMoveYaw = 0.f;
	class UJMUIManager* GetUIManager() const;

protected:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components", meta = (AllowPrivateAccess = "true"))
	USpringArmComponent* CameraBoom;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components", meta = (AllowPrivateAccess = "true"))
	UCameraComponent* FollowCamera;

	// 바닥 범위 표시(SK2, D-278): 조준 중에는 하늘색 테두리, 시전 후에는 타격 순간까지 주황으로 차오른다. 내 시전에만 보인다.
	// 모양은 머티리얼(M_SkillIndicator)이 월드 위치와 파라미터(중심·Yaw·반쪽 크기·Shape·AngleDeg·Fill)로 계산한다 — 데칼 상자는 덮기만 한다.
	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<class UDecalComponent> SkillIndicator;
	UPROPERTY(EditDefaultsOnly, Category = "Skill")
	TSoftObjectPtr<class UMaterialInterface> SkillIndicatorMaterial;

protected:
	// 역할별 부품(CC9, D-327). Tick은 켜지 않고 이 액터의 Tick이 지금 순서대로 부른다.
	// 이동 패킷 송신·서버 보정 순번·이동 입력(DesiredInput)·레벨 전환 잠금
	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<class UMyMoveSyncComponent> MoveSync;
	friend class UMyMoveSyncComponent;
	// 시전 선반영·롤백·조준·쿨타임·이동 잠금·범위 표시(데칼과 머티리얼은 위의 SkillIndicator·SkillIndicatorMaterial)
	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<class UMyCastComponent> CastComp;
	friend class UMyCastComponent;
	// F 키 안내·NPC·포털·줍기, 커서 모드 피킹·플레이어 메뉴·자동 걷기·커서 모양
	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<class UMyInteractionComponent> Interaction;
	friend class UMyInteractionComponent;

	// MovementTable에서 읽은 마우스 감도 배율 (PossessedBy에서 설정)
	float LookSensitivityYaw = 1.f;
	float LookSensitivityPitch = 1.f;

	// 카메라 줌: CameraZoomCm = 목표 거리. 나머지는 MovementTable의 CameraZoom* 열(PossessedBy에서 설정, 여기 값은 테이블이 없을 때의 대비용)
	float CameraZoomCm = 450.f;
	float CameraZoomMinCm = 250.f;
	float CameraZoomMaxCm = 700.f;
	float CameraZoomStepCm = 50.f;
	float CameraZoomInterpSpeed = 10.f;

private:
	TArray<FQuickSlot> QuickSlots;
};
