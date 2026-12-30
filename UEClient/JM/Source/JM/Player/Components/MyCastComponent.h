#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "MyCastComponent.generated.h"

class AJMMyPlayer;
struct FMovementTableRow;
struct FSkillTableRow;

// 내 시전·조준(CC9 D-327): 선반영과 롤백(CP1 D-211~D-213), 크로스헤어 조준, 스킬 쿨타임, 이동 잠금, 바닥 범위 표시(SK2 D-278), 개발용 통계.
// AJMMyPlayer가 만들고, Tick은 켜지 않고 AJMMyPlayer::Tick이 TickAim·TickDevAutoAttack을 부른다. 범위 표시 데칼과 머티리얼은 액터의 것을 쓴다.
// **내 시전에 먼저 보이는 것을 추가하면 UndoPendingCast에 되돌리는 코드를 함께 넣는다.**
UCLASS(ClassGroup = (JM))
class JM_API UMyCastComponent : public UActorComponent
{
	GENERATED_BODY()
public:
	UMyCastComponent();

	// MovementTable 값(AJMMyPlayer::PossessedBy)
	void Configure(const FMovementTableRow& Row);

	// 조준 중이면 크로스헤어 방향으로 범위 표시를 다시 놓고 최대 유지 시간을 넘기면 끈다. 시전 후 채움 표시도 여기서 진행한다.
	void TickAim();
	// 개발용 자동 공격(D-213): 시전할 수 있게 되는 첫 프레임에 누른 것처럼 시전한다.
	void TickDevAutoAttack();

	// 시전(좌클릭·조준 확정·조준 단계 없는 스킬). 로컬 사전 검사를 통과하면 보내고 바로 몽타주·이펙트·쿨타임·잠금을 시작한다.
	void CastSkillSlot(int32 Slot);
	// 조준 켜기/끄기. 켜기는 쿨타임·사망·빈도·AimMaxMs를 로컬에서 먼저 본다. bSendOff = 서버에 끄기를 보낼지(확정 공격은 서버가 해제하므로 false)
	void BeginLocalAim(int32 Slot);
	void EndLocalAim(bool bSendOff);
	bool IsAiming() const { return bAiming; }
	int32 GetAimingSlot() const { return AimingSlot; }

	// 이동 잠금(D-199): 시전부터 휘두르기 끝(SkillTable.MoveLockMs)까지 이동 입력을 받지 않는다. 서버도 같은 시간 동안 이동을 거부한다.
	bool IsMoveLocked() const;
	// 내 시전 동작이 끝나지 않았는가(이동 잠금 포함). 서버가 시전 중에 거부하는 요청(포털)을 보내기 전에 본다
	bool IsCasting() const;

	// 서버 응답(AJMMyPlayer의 같은 이름 함수가 넘김 — 설명은 그쪽)
	bool ConfirmCast(uint32 Seq, int32 SkillId, float AimX, float AimY);
	void RollbackCast(uint32 Seq, int32 Result, int32 RemainMs);
	void OnServerAimOff(uint32 Seq);
	void NoteSkillCooldown(int32 SkillId, int32 CooldownMs);
	// 그 스킬의 남은 쿨타임(ms, 없으면 0)
	int32 GetSkillCooldownRemainMs(int32 SkillId) const;
	void DevAutoAttack(int32 Count, int32 Slot);
	FString DevAttackStats(bool bReset);
	// 개발용 조준 점검(GP6): 시야 안 몬스터마다 거리·클라이언트 기준·서버 허용 거리, 그리고 Slot 시전이 지금 고를 대상 id
	FString DevAimProbe(int32 Slot) const;

	// 대상 지정 스킬이 이 몬스터를 대상으로 잡는 최대 중심 거리(XY) = 사거리 + 몸 반경(GP6, D-347).
	// 서버는 여기에 사거리 10% 여유를 더 둔다(RoomCombat::CastSkill) — 클라이언트에는 여유를 두지 않는다.
	static float AimRangeCm(const FSkillTableRow& Skill, const class ANpcCharacter& Target);

	// Room 변경(SC_ROOM_CHANGE): 응답 대기 중인 시전·조준·잠금·범위 표시·자동 공격을 정리한다.
	void ResetForRoomChange();
	// 레벨 전환 너머로 이어지는 값(요청 순번·쿨타임). NumQuickSlots = HUD 쿨타임 표시를 다시 맞출 액티브 칸 수
	void GetTravelState(uint32& OutAttackSeq, uint32& OutAimSeq, TMap<int32, double>& OutSkillCooldownEnd) const;
	void ApplyTravelState(uint32 InAttackSeq, uint32 InAimSeq, const TMap<int32, double>& InSkillCooldownEnd, int32 NumQuickSlots);

private:
	AJMMyPlayer* GetMyPlayer() const;

	// 크로스헤어(화면 중앙) 기준 조준 결과
	struct FAimResult
	{
		bool bValid = false;
		bool bBlockedByWall = false;     // Targeted: 겨눈 몬스터가 모두 벽에 가려져 대상이 없다
		float Yaw = 0.f;                 // 시전 방향(deg)
		int32 TargetId = 0;              // Targeted: 서버 오브젝트 id
		FVector2D Point = FVector2D::ZeroVector; // 지면 지정 스킬의 목표 지점
	};

	const FSkillTableRow* FindMySkill(int32 Slot) const;
	// 내 캐릭터에서 Npc까지 지형·건물·벽이 막는가(몸 가운데와 머리가 모두 가려졌을 때).
	// 대상 지정 공격은 서버가 사거리만 보므로 벽은 여기서만 거른다
	bool IsBlockedByWall(const ANpcCharacter& Npc) const;
	void ShowBlockedNotice() const;
	bool ComputeAim(const FSkillTableRow& Skill, FAimResult& Out) const;
	// 범위 표시(D-199 → SK2 데칼, D-278). FillSec < 0 = 조준 중 테두리(매 틱 다시 놓음), 0 이상 = 시전 후 그 시간 동안 채움.
	// 대상 지정(Targeted)·투사체(Projectile)는 표시하지 않는다.
	void ShowSkillIndicator(const FSkillTableRow& Skill, const FAimResult& Aim, float FillSec);
	void HideSkillIndicator();
	void TickSkillIndicator();

	// 지금 로컬 기준으로 시전을 보낼 수 있는가: 생존·앞 동작 끝·쿨타임·응답 대기 없음. 서버만 아는 것(피격 경직·무기 교체 잠금)은 거부로 온다.
	bool CanCastLocally(int32 SkillId);
	// 먼저 시작한 것을 되돌린다(몽타주·이펙트·쿨타임 표시·이동 잠금·방향 고정·범위 표시).
	void UndoPendingCast();
	// 쿨타임 끝 시각(FPlatformTime::Seconds)을 정하고 HUD 칸을 맞춘다. 이미 지난 시각이면 쿨타임을 지운다
	void SetSkillCooldownEnd(int32 SkillId, int32 Slot, double EndSec);
	// HUD 쿨타임 표시는 UJMObjectManager::OnMyCooldown으로 알린다(위젯을 직접 찾지 않음)
	class UJMObjectManager* GetObjectManager() const;

	UPROPERTY(Transient)
	TObjectPtr<class UMaterialInstanceDynamic> SkillIndicatorMID;
	double IndicatorFillStart = 0.0;   // 시전 후 채움 시작·끝(월드 초). 끝이 지나면 숨김
	double IndicatorFillEnd = 0.0;
	bool bIndicatorFilling = false;
	double NextDecalSweepTime = 0.0;   // 조준 중 캐릭터의 데칼 받기를 다시 끌 시각(월드 초)

	bool bAiming = false;
	int32 AimingSlot = 0;
	uint32 AimSeq = 0;                 // CS_SKILL_AIM을 보낼 때마다 +1
	double AimStartTime = 0.0;         // FPlatformTime::Seconds
	double LastAimOnTime = -1.0e9;
	int32 AimMaxMs = 0;                // 지금 조준 스킬의 최대 유지 시간. 지나면 로컬에서 취소를 보낸다
	float AimMinInterval = 0.2f;       // MovementTable.ServerAimMinIntervalMs
	float AimAssistRadiusCm = 80.f;    // MovementTable. 크로스헤어가 정확히 맞지 않아도 대상이 잡히는 허용 반경
	TMap<int32, double> SkillCooldownEnd;   // 스킬 ID → 쿨타임 끝 시각(FPlatformTime::Seconds)

	// LocalActionUntil = 내가 보낸 시전의 동작이 끝나는 시각(월드 초). 그 전에 누른 공격은 서버가 받지 않으므로 잠금·범위 표시를 다시 걸지 않는다.
	double MoveLockUntil = 0.0;
	double LocalActionUntil = 0.0;

	// 응답을 기다리는 내 시전(CP1). 한 번에 하나: 응답 전에는 다음 시전을 보내지 않는다(PendingCastTimeoutSec이 지나면 풀림).
	struct FPendingCast
	{
		bool bActive = false;
		uint32 Seq = 0;
		int32 SkillId = 0;
		int32 Slot = 0;
		double StartTime = 0.0;            // 월드 초
		double PrevCooldownEnd = 0.0;      // 시전 전의 SkillCooldownEnd 값(없었으면 0)
		double PrevLocalActionUntil = 0.0;
		double PrevMoveLockUntil = 0.0;
		TWeakObjectPtr<class UAnimMontage> Montage;                  // 먼저 재생한 몽타주
		TWeakObjectPtr<class UFXSystemComponent> FxComp;       // 먼저 만든 장판 이펙트
		FTimerHandle FxTimer;                                        // 장판 끄기 또는 타격 시점 이펙트 대기
		TSharedPtr<TWeakObjectPtr<class AActor>> Projectile;          // 타격 시점에 날린 투사체 연출(거부 때 지움 — SK2)
	};
	FPendingCast PendingCast;

	// 응답이 없어 대기를 푼 시전 중 쿨타임이 아직 남은 것. 뒤늦게 거부가 오면(또는 응답 없이 Room이 바뀌면) 그 시전이 건 쿨타임만 푼다.
	// 몽타주·잠금은 이미 끝났고 다음 시전의 것일 수 있어 건드리지 않는다
	struct FUnansweredCast
	{
		uint32 Seq = 0;
		int32 SkillId = 0;
		int32 Slot = 0;
		double CooldownEnd = 0.0;   // 이 시전이 건 끝 시각. 지금 값과 다르면 다른 것이 정한 쿨타임이다
	};
	TArray<FUnansweredCast> UnansweredCasts;
	void NoteUnansweredCast();
	void ReleaseUnansweredCooldown(const FUnansweredCast& Cast, int32 RemainMs);
	uint32 AttackSeq = 0;              // CS_ATTACK을 보낼 때마다 +1

	// 개발용 통계·자동 공격
	int32 DevAutoRemain = 0;
	int32 DevAutoSlot = 0;
	int32 StatCastSent = 0, StatCastConfirmed = 0, StatCastRejected = 0, StatCastTimeout = 0;
	int32 StatCastRejectedBy[16] = {};
};
