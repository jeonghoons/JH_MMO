#pragma once

#include "CoreMinimal.h"
#include "Player/JMPlayer.h"
#include "Data/MonsterSkillTableRow.h"
#include "TestPlayer.generated.h"

struct FInputActionValue;
class USpringArmComponent;
class UCameraComponent;
class UInputAction;
class UInputMappingContext;
class UAnimMontage;

// 서버 없는 테스트 레벨(/Game/Maps/TestLevel) 전용 플레이어(DECISIONS 2026-11-09 "테스트 레벨").
// 외형·애니메이션은 실제 게임과 같은 경로(UEquipmentComponent → BodyTable·ItemTable·WeaponTypeTable, ABP_PlayerBase)를 쓰고,
// 패킷을 보내지 않으며 공격은 로컬에서 몽타주만 재생한다. 판정·스탯은 없다(서버 권위 기능은 실제 게임에서 확인).
// BP_TestPlayer(/Game/_Core/Blueprints/Test)가 입력 에셋과 기본 장비를 채운다(jm_kit.testbed).
UCLASS()
class JM_API ATestPlayer : public AJMPlayer
{
	GENERATED_BODY()

public:
	ATestPlayer();

	// 콘솔: TestEquip <part 1~7> <itemId> — 로컬에서만 장비를 바꾼다(itemId 0 = 해제, 스탯 변화 없음)
	UFUNCTION(Exec)
	void TestEquip(int32 Part, int32 ItemId);

	// 콘솔: TestFx <이펙트 이름> — /Game/FX/<분류>/ 의 파티클을 몸 메시에 붙여 재생한다(본 이미터 확인용, 예: TestFx P_Life_Death). Hit 분류는 게임처럼 몸 가운데에서 재생한다.
	// TestFx stop = 이 명령으로 띄운 이펙트를 모두 끈다(반복 이펙트용)
	UFUNCTION(Exec)
	void TestFx(const FString& Name);

	// 콘솔: TestSkill <칸 1~5> [이펙트 경로|-] [투사체 메시 경로|-] — 든 무기의 스킬을 몽타주와 이펙트까지 실제 게임과 같은 경로(UJMFxManager::SpawnSkillFx)로 재생한다.
	// 경로를 주면 표 값 대신 그 에셋을 배율 1로 쓴다(표를 바꾸지 않고 새 이펙트 확인, Cascade·나이아가라 모두). 이펙트만 바꾸면 표의 투사체 메시는 빼고, "-"는 비움이다.
	UFUNCTION(Exec)
	void TestSkill(int32 Slot, const FString& FxPath = TEXT(""), const FString& MeshPath = TEXT(""));

	// 콘솔: TestMonster <몬스터 종류 1001~> <동작> [값] — 서버 없이 몬스터 외형·동작을 본다(GP1 몬스터 외형, 2026-12-15).
	// 가짜 ObjectInfo로 BP_Npc를 만들어 실제 게임과 같은 경로(SetPlayerData → ApplyMonsterAppearance)를 탄다.
	// 동작: spawn [배율](내 앞 3m부터 앞으로 2.5m씩 한 줄, 배율 0 = 표 값) / attack(MonsterTable.SkillId의 몽타주) / hit / dead / move <cm/s>(앞으로 외삽 이동) / stop / scale <배율>(크기 비교용) / clear.
	// 보스 패턴 미리보기(ED4): pattern <MonsterSkillTable 행 | 0 = 지금 단계 행 전부를 차례로> / phase <단계>(MonsterPhaseTable 알림 + 진입 스킬) /
	// reset(처음 자리로, 경고·예약 취소). 대상은 나(시험 폰)이고 경고 칸은 서버 규칙으로 만들어 실제 게임과 같은 연출(ShowTelegraph·BeginDash·몽타주 지연)로 튼다.
	// 종류 0 = 이 명령으로 만든 몬스터 전부(spawn 제외).
	UFUNCTION(Exec)
	void TestMonster(int32 TemplateId, const FString& Action, float Value = 0.f);

	// 콘솔: TestDeath <동작> [초] — 서버 없이 내 캐릭터의 사망·부활 연출을 본다(GP8 부활 뒤 무기 위치, 2026-12-16).
	// 실제 게임과 같은 OnDead·OnRevive를 부른다. 동작: attack <초>(기본 공격 뒤 그 초에 사망 — 넣기 동작 도중 사망 재현) / dead / revive(제자리, HP 최대)
	UFUNCTION(Exec)
	void TestDeath(const FString& Action, float Value = 0.f);

	virtual void Tick(float DeltaSeconds) override;

protected:
	// 자동 확인 스크립트(입력 없이 PIE에서 장면을 만들어 찍기 위한 것). "초:명령 인자;초:명령 인자;..." 형식.
	// 명령: attack / skill1 / equip <part> <item> / fx <이름|stop> / face <0|1> / move <앞뒤> <좌우> /
	//       cam <캐릭터 기준 yaw> <pitch> <거리> [피벗 높이] / pause /
	//       monster <종류> <동작> [값](TestMonster) / slomo <배율> / shot <이름>(Saved/Screenshots에 저장)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Test")
	FString AutoScript;

	void RunAutoCommand(const FString& Command);
	FVector2D AutoMoveInput = FVector2D::ZeroVector;

	virtual void BeginPlay() override;
	virtual void PossessedBy(AController* NewController) override;
	virtual void SetupPlayerInputComponent(UInputComponent* PlayerInputComponent) override;

	void Move(const FInputActionValue& Value);
	void Look(const FInputActionValue& Value);
	void OnAttackInput();
	// 숫자키 칸(1~5 = SkillTable Slot, SK2 D-278): 조준 단계가 있으면 조준 켜기/끄기, 없으면 바로 재생
	void OnSkillSlotInput(int32 Slot);
	void PlaySkillSlot(int32 Slot);
	int32 TestAimingSlot = 0;   // 조준 중인 칸(좌클릭이 이 칸을 확정)

	// 체형(1 MALE, 2 FEMALE)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Test")
	int32 TestPlayerType = 1;

	// 시작 장비(인덱스 = EquipPart - 1, 빈 슬롯 0). ItemTable ID
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Test")
	TArray<int32> TestItems;

	// 지정하면 좌클릭(슬롯 0)에 SkillTable 몽타주 대신 이 몽타주를 재생한다(새 몽타주를 테이블 변경 없이 확인)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Test")
	TObjectPtr<UAnimMontage> AttackMontageOverride;

	// 공격할 때 카메라 방향으로 돌리고 타격 시점까지 방향을 고정한다(실제 게임의 대상 방향 고정을 흉내)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Test")
	bool bFaceCameraOnAttack = true;

	UPROPERTY(EditAnywhere, Category = "Input")
	TObjectPtr<UInputMappingContext> DefaultMappingContext;
	UPROPERTY(EditAnywhere, Category = "Input")
	TObjectPtr<UInputAction> MoveAction;
	UPROPERTY(EditAnywhere, Category = "Input")
	TObjectPtr<UInputAction> LookAction;
	UPROPERTY(EditAnywhere, Category = "Input")
	TObjectPtr<UInputAction> MouseLookAction;
	UPROPERTY(EditAnywhere, Category = "Input")
	TObjectPtr<UInputAction> AttackAction;
	UPROPERTY(EditAnywhere, Category = "Input")
	TObjectPtr<UInputAction> Skill1Action;
	UPROPERTY(EditAnywhere, Category = "Input")
	TObjectPtr<UInputAction> Skill2Action;   // 숫자키 2(IA_QuickSlot2) — SK2 스킬2

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<USpringArmComponent> CameraBoom;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UCameraComponent> FollowCamera;

	// TestFx로 띄운 이펙트(stop 때 끔)
	TArray<TWeakObjectPtr<class UFXSystemComponent>> TestFxComponents;
	// TestMonster로 만든 몬스터
	TArray<TWeakObjectPtr<class ANpcCharacter>> TestMonsters;
	// 가짜 ObjectInfo id가 겹치지 않게 늘기만 하는 번호
	int32 TestMonsterSerial = 0;

	// 보스 패턴 미리보기(ED4) — TestMonster로 만든 몬스터별 상태(키 = 가짜 ObjectInfo id)
	struct FPatternPreview
	{
		Protocol::PositionInfo Start;   // spawn 자리(서버처럼 z = 지면) — reset이 돌아갈 곳
		int32 Phase = 0;                // 지금 단계(MonsterPhaseTable이 있으면 1부터)
		int32 Epoch = 0;                // 새 명령·reset·clear 때 올린다 — 앞 명령이 걸어 둔 타이머는 값이 다르면 아무것도 하지 않는다
	};
	TMap<int32, FPatternPreview> PatternPreviews;

	// 행 하나를 재생하고 RepeatLeft가 남으면 서버 CastPatternRow처럼 행동 잠금 + RepeatGapMs 뒤 다시 겨눠 쓴다
	void PlayPatternRow(class ANpcCharacter* Npc, int32 RowId, int32 RepeatLeft, int32 Epoch);
	// 경고 없는 공격 한 번: 몽타주와 스킬 이펙트(투사체)를 게임과 같은 함수로 재생한다
	void PlayPreviewAttack(class ANpcCharacter* Npc, const struct FSkillTableRow* Skill);
	// 스킬 한 번(경고 칸·돌진·몽타주 지연). 서버 행동 잠금(초)을 돌려준다(Character::BeginCast 규칙), 실패하면 0
	float PlayPatternSkill(class ANpcCharacter* Npc, int32 SkillId, EMonsterSkillAim Aim, int32 TargetCount, int32 Epoch, const FString& Label);
	// 서버 RoomCombat::BuildTelegraph + Monster::BuildPatternPoints 규칙으로 경고 칸을 만든다(대상 = 나)
	bool BuildPreviewTelegraph(const class ANpcCharacter* Npc, const struct FSkillTableRow& Skill, EMonsterSkillAim Aim, int32 TargetCount, float AimYaw, struct FMonsterTelegraphInfo& Out) const;
	// 단계 전환: 알림 문구 + 진입 스킬(그 단계의 같은 스킬 행이 있으면 그 조준·반복, 없으면 내 자리 중심 — 서버 Monster::TryPatternSkill 1))
	void PreviewPhase(class ANpcCharacter* Npc, int32 Phase);
	// pattern 0: 지금 단계(+ 단계 0)의 행을 Index부터 하나씩, 앞 행(반복 포함)이 끝나면 다음 행
	void PreviewRowsInOrder(class ANpcCharacter* Npc, int32 Index, int32 Epoch);
	bool IsPreviewCurrent(const class ANpcCharacter* Npc, int32 Epoch) const;
	// 처음 자리·방향으로 순간이동하고 경고 칸·몽타주를 지운다(reset, pattern 0의 행마다)
	void ResetPreviewPosition(class ANpcCharacter* Npc);
	// TestDeath attack의 사망 예약
	FTimerHandle TestDeathTimer;

	float LookSensitivityYaw = 1.f;
	float LookSensitivityPitch = 1.f;
};
