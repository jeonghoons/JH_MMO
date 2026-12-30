#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "Protocol/JMProtocol.h"
#include "JMCharacterBase.generated.h"

UCLASS()
class JM_API AJMCharacterBase : public ACharacter
{
	GENERATED_BODY()
public:
	AJMCharacterBase();

protected:
	virtual void PreInitializeComponents() override;
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaTime) override;

	// 원격 캐릭터: 서버 위치(DestPosition)로 보간하고 속도로 앞질러 간다. 원격 플레이어는 마지막 패킷 이후 RemoteExtrapolateMaxMs까지만.
	void ApplyNetworkMovement(float DeltaTime);

	void SyncTransformToInfo();

public:	
	const Protocol::ObjectInfo& GetObjectInfo() const { return ObjectInfo; }
	bool IsDeadActor() const { return bIsDead; }
	// 서버가 확정한 시전 방향(SC_PLAYER_ATTACK·SC_MONSTER_ATTACK의 aim_yaw)으로 즉시 돌린다.
	void FaceYaw(float Yaw);
	// 몬스터 돌진(보스 전투, D-338): DelaySec 뒤(경고가 끝나는 순간)부터 DurationSec 동안 그때 자리에서 End까지 곧게 따라간다.
	// 원격 보간의 속도 상한·순간이동 거리를 건너뛰기 위한 것이고, 끝나면 서버가 보낸 끝점 위치로 평소처럼 맞춘다
	void BeginDash(const FVector2D& End, float DelaySec, float DurationSec);
	// 서버가 판정 전에 그만둔 시전(SC_MONSTER_ATTACK_CANCEL): 공격 동작·돌진·방향 고정을 멈춘다
	void CancelAttack();
	// 시전 직후 Seconds 동안 이동 방향 회전을 끄고 현재 방향을 유지한다. 이동하며 시전해도 조준 방향이 바로 풀리지 않게 한다.
	void LockFacing(float Seconds);
	// 스킬의 타격 시점(HitDelayMs ÷ 재생 배율)까지 방향을 유지한다.
	void LockFacingForSkill(const struct FSkillTableRow& Skill);
	// 시전 애니메이션 재생 배율. 기본 공격(Slot 0, 또는 SkillTable에 없는 공격)은 서버 스탯 AttackSpeed, 스킬은 1.
	// 서버도 같은 배율로 행동 시간·판정 시점을 나눈다. (Docs/Server/Combat.md "이동 잠금")
	float GetAttackPlayRate(const struct FSkillTableRow* Skill) const;
	FVector GetDestVelocity() const { return FVector(DestPosition.v_x(), DestPosition.v_y(), DestPosition.v_z()); }

	void SetDestInfo(const Protocol::PositionInfo& PosInfo);

public:
	virtual void SetPlayerData(const Protocol::ObjectInfo& ObjInfo);
	virtual void OnDamaged(int32_t Damage, int32_t RemainHP);
	// 서버가 알려 준 HP를 그대로 반영한다(물약 회복 등 — 피격 연출 없음, A3.6)
	// 몬스터는 HP바를 갱신하려고 오버라이드한다(FP1 — SC_CHANGE_HP 회복이 HP바에 안 보이던 것)
	virtual void SetServerHp(int32 Hp) { ObjectInfo.mutable_stat()->set_hp(Hp); }
	// 성장·MP(A2.3b, D-254): 서버가 알려 준 값을 그대로 반영한다. 경험치는 내 캐릭터에만 온다(SC_GAIN_EXP·본인 SC_ADD_OBJECT)
	void SetServerMp(int32 Mp) { ObjectInfo.mutable_stat()->set_mp(Mp); }
	void SetServerExp(int64 Exp) { ObjectInfo.set_exp(Exp); }
	// 레벨업(SC_LEVEL_UP): 새 레벨과 최종 스탯(HP·MP 가득). 이동 속도는 레벨과 무관해 그대로다
	void ApplyServerLevel(int32 Level, const Protocol::StatInfo& Stat) { ObjectInfo.set_level(Level); ObjectInfo.mutable_stat()->CopyFrom(Stat); }
	virtual void OnDead();
	// 부활(SC_REVIVE, A2.4): 사망 상태·멈춘 사망 몽타주를 풀고 서버가 정한 위치로 순간이동, HP 반영.
	virtual void OnRevive(const Protocol::PositionInfo& Pos, int32 Hp);
	// 서버가 정한 자리로 보간 없이 옮긴다(부활·포털 SC_TELEPORT). 속도는 0에서 시작.
	void TeleportToServerPosition(const Protocol::PositionInfo& Pos);
	// 이미 죽은 캐릭터가 시야에 들어왔을 때(SC_ADD_OBJECT의 hp 0): 쓰러지는 과정 없이 바로 사망 자세로 둔다.
	// 사망 몽타주가 아직 로드되지 않았으면 SetReactionMontages에서 다시 시도한다.
	void EnterDeadPose();
	// Skill이 있고 Montage가 지정돼 있으면 그 몽타주를, 아니면 기본 공격 몽타주를 재생한다. (몬스터 스킬은 SkillTable에 없을 수 있음)
	virtual void OnAttack(const struct FSkillTableRow* Skill);

	UFUNCTION()
	void OnHitMontageEnded(UAnimMontage* Montage, bool bInterrupted);
	UFUNCTION()
	void OnDeathMontageEnded(UAnimMontage* Montage, bool bInterrupted);


	UFUNCTION(BlueprintCallable, Category = "Action")
	void PlayAttackAnim(float PlayRate = 1.f);

	// 스킬 조준 상태(MC4.2d-1). SkillId 0 = 끔. 원격 캐릭터는 SC_SKILL_AIM·스폰(ObjectInfo.aim_skill_id)·암묵 해제(SC_PLAYER_ATTACK·SC_DEAD·무기 교체)로,
	// 내 캐릭터는 로컬 입력(AJMMyPlayer)으로 정한다. 이동 속도에 SkillTable.AimMoveSpeedMul을 곱한다(서버 이동 예산과 같은 배율).
	virtual void SetSkillAiming(int32 SkillId);
	bool IsSkillAiming() const { return AimSkillId != 0; }
	int32 GetAimSkillId() const { return AimSkillId; }
	// MaxWalkSpeed = 서버 스탯 move_speed × 조준 배율. 스탯이 바뀌거나 조준이 바뀔 때 부른다.
	void RefreshMoveSpeed();

	// 무기 자세(MC4.2d-2, UJMAnimInstance.WeaponStance): 0 = 등에 멤(맨손 이동), 1 = 손에 듦, 2 = 스킬 조준. 등에 메지 않는 캐릭터는 1/2.
	virtual int32 GetWeaponStance() const { return IsSkillAiming() ? 2 : 1; }
	// 보조손(방패)을 들었는가(MC4.2f, UJMAnimInstance.LeftArmOverrideAlpha). 플레이어만 장비가 있다.
	virtual bool HasOffhandItem() const { return false; }
	// 서버 위치 z에 더할 높이. 플레이어는 캡슐 중심을 주고받아 0, 서버가 지면 높이를 주는 몬스터는 캡슐 반높이(FP1)
	virtual float GetServerZOffset() const { return 0.f; }
	// 서버 위치 At의 x·y에서 화면에 세울 발 높이. 기본은 서버 z 그대로, 몬스터는 클라이언트 지면에 맞춘다
	virtual float FindDisplayFeetZ(const FVector& At) { return At.Z; }

	// 관통 투사체 끝점(FP1): SC_PLAYER_ATTACK·SC_MONSTER_ATTACK의 aim 지점. 투사체 연출이 나갈 때 꺼내 쓴다(오래된 값은 버림)
	void SetPierceEnd(const FVector2D& End);
	bool ConsumePierceEnd(FVector2D& OutEnd);
	// 장착 무기의 넣기 값(UEquipmentComponent가 로드 뒤 호출). bCanSheathe가 false면 무기를 항상 손에 든다.
	virtual void SetSheatheData(bool bCanSheathe, float DelaySec, class UAnimMontage* Montage, float SwapSec) {}

	// 피격·사망 몽타주를 데이터(BodyTable)에서 넣는다(MC4.2, UEquipmentComponent가 로드 뒤 호출). nullptr면 그 몽타주를 재생하지 않는다.
	void SetReactionMontages(UAnimMontage* Hit, UAnimMontage* Dead);

	
protected:
	UPROPERTY(EditAnywhere) 
	class UAnimMontage* CurrentAttackMontage;

	UPROPERTY(EditAnywhere) 
	class UAnimMontage* CurrentHitMontage;

	UPROPERTY(EditAnywhere) 
	class UAnimMontage* CurrentDeadMontage;
	
	// 마지막으로 재생한 공격·스킬 몽타주(OnAttack·PlayAttackAnim). 재생 중이면 피격 몽타주를 생략한다(D-269).
	TWeakObjectPtr<class UAnimMontage> ActiveAttackMontage;
	// 공격·스킬 몽타주가 재생 중이고 블렌드 아웃 전인가
	bool IsAttackMontagePlaying() const;

	// 사망 몽타주의 마지막 포즈를 유지하기 위해, 몽타주가 끝나기 직전에 애니메이션을 멈춘다.
	FTimerHandle DeathFreezeTimer;
	// 사망 몽타주에서 멈출 위치(끝 - 자동 블렌드 아웃 - 여유). 몽타주가 없으면 0
	float GetDeathFreezePosition() const;
	bool bDeadPoseApplied = false;   // 사망 몽타주를 재생(또는 끝 자세로 고정)했는가

	FTimerHandle FacingLockTimer;
	bool bSavedOrientToMovement = false;
	void UnlockFacing();

	// 사망한 뒤에는 서버가 보내는 좌표로 보간하지 않는다. 서버 Z는 바닥 높이라서 따라가면 캡슐 중심이 바닥까지 내려와 몸이 땅에 박힌다.
	bool bIsDead = false;

	bool bHasPierceEnd = false;
	FVector2D PierceEnd = FVector2D::ZeroVector;
	double PierceEndTime = 0.0;

	int32 AimSkillId = 0;
	float AimSpeedMul = 1.f;
	// 직접 조종하는 캐릭터(내 캐릭터·테스트 플레이어)는 조준 중 카메라 방향을 본다(MC4.2d-2). 원격은 서버 yaw를 따른다.
	void ApplyAimRotationMode(bool bAim);
	bool bAimRotationActive = false;
	bool bAimSavedOrient = false;

protected:
	Protocol::ObjectInfo				ObjectInfo;
	Protocol::PositionInfo				DestPosition;

	// 원격 캐릭터 이동 동기화 수치(MovementTable 1001, BeginPlay에서 읽음). 여기 값은 테이블이 없을 때의 대비용이다.
	float RemoteInterpSpeed = 10.f;
	float RemoteSnapSec = 1.f;   // 이 시간만큼의 이동 거리보다 멀면 순간이동
	float RemoteExtrapolateMaxSec = 0.3f;
	double LastNetUpdateTime = 0.0;   // 마지막으로 서버 위치를 받은 시각(월드 시간)
	float RemoteCatchUpSpeedMul = 0.f;   // 따라잡기 속도 상한 배율(0 = 끔, MC4.1b)
	float RemoteTurnInterpSpeed = 10.f;

	// 돌진(BeginDash): 시작 시각 전에는 평소대로, 시작하면 DashFrom → DashTo를 시간 비율로
	bool bDashPending = false;
	bool bDashStarted = false;
	double DashStartTime = 0.0;
	double DashEndTime = 0.0;
	FVector DashFrom = FVector::ZeroVector;
	FVector2D DashTo = FVector2D::ZeroVector;

public:
	bool bIsMyPlayer = false;
};
