#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "JMFxManager.generated.h"

class AJMCharacterBase;
class AActor;
class UFXSystemComponent;
class UJMObjectManager;
class UWorld;
struct FSkillTableRow;
struct FMonsterTelegraphInfo;
class ATelegraphDecal;

// 전투 스킬과 상관없이 캐릭터 몸 둘레에 한 번 나는 이펙트. 사망에는 내지 않는다(Docs/Art/ArtConcept.md)
enum class EJMLifeFx : uint8
{
	LevelUp,
	Revive,
	HealHp,
	HealMp,
	Count
};

// 관통 투사체의 발사 상태(GP7): 타격 시점 타이머의 발사 람다와 UJMFxManager의 명중 세기가 함께 본다.
struct FProjectileLaunchGate
{
	bool bSkip = false;       // 발사 전에 서버 명중을 다 받았다 → 발사하지 않는다
	bool bLaunched = false;   // 발사했다(그 뒤 연출 액터가 없어지면 비행이 끝난 것)
};

// 전투 연출(스킬·피격 이펙트, 투사체 연출) 재생 (CC12, D-340).
// 판정·피해는 서버가 하고(D-002) 여기는 보이기만 한다. 캐릭터 상태(몽타주·방향·시전 확정)는 UJMObjectManager·UMyCastComponent가 맡고,
// 시전·피격을 받으면 UJMObjectManager가 여기로 알린다. 대상·공격자 액터는 UJMObjectManager의 조회 함수로 찾는다.
UCLASS()
class JM_API UJMFxManager : public UGameInstanceSubsystem
{
	GENERATED_BODY()
public:
	// 시전 알림(SC_PLAYER_ATTACK·SC_MONSTER_ATTACK마다, 시전자가 안 보이거나 내 시전을 확정만 할 때도): 피격 이펙트 대신 고르기용 스킬을 적는다.
	void NoteAttack(int32 AttackerId, int32 SkillId);
	// 서버 값으로 시전 연출을 재생한다. 맞힐 수가 정해진 관통 투사체(MaxTargets > 0)는 피격마다 세어 멈출 수 있게 등록한다.
	void PlayAttackFx(AJMCharacterBase* Attacker, int32 AttackerId, int32 SkillId, const FSkillTableRow& Skill, int32 TargetId, float AimYaw, float AimX, float AimY);
	// 피격 알림(SC_DAMAGE): 피해를 낸 스킬(SkillId, D-359 — 0이면 공격자의 마지막 시전)의 피격 이펙트를 재생하고,
	// 그 공격자의 같은 스킬 투사체 중 가장 먼저 쏜 것의 남은 명중 수를 줄여 다 채우면 멈춘다(아직 발사 전이면 발사하지 않게 표시).
	void OnHit(int32 AttackerId, int32 SkillId, AJMCharacterBase* Target);
	// 레벨업·부활·물약: 캐릭터 발밑에 붙여 한 번 재생한다. 서버 알림을 받은 UJMObjectManager가 부른다.
	void PlayLifeFx(EJMLifeFx Kind, AJMCharacterBase* Character);
	// 그 이펙트의 경로. 첫 재생 때 끊기지 않게 UJMDataManager가 미리 로드한다
	static FSoftObjectPath GetLifeFxPath(EJMLifeFx Kind);
	// Room이 바뀌거나 오브젝트를 모두 비울 때 옛 공격자의 기록과 경고 표시를 버린다(UJMObjectManager::ClearObjects·HandleRoomChange가 부른다).
	void Clear();
	// 몬스터 경고 패턴(보스 전투, D-338): 경고 칸을 바닥에 그린다. 원은 지점마다, 돌진은 서버가 마지막으로 보낸 시전자 위치에서 끝점까지. 바닥 높이는 지점마다 아래로 찾는다
	// Skill에 이펙트가 있으면 경고가 끝나는 순간 함께 재생한다(null이면 경고만).
	void ShowTelegraph(int32 AttackerId, AJMCharacterBase* Attacker, const FMonsterTelegraphInfo& Telegraph, const FSkillTableRow* Skill);
	// 시전자가 죽거나 시야에서 사라지면 그 경고를 지운다(서버도 판정하지 않음)
	void CancelTelegraphs(int32 AttackerId);
	// 바닥 표시 데칼(몬스터 경고·내 범위 표시)이 캐릭터 몸에 칠해지지 않게 한다. 장비 메시는 장착 때, 새 캐릭터는 스폰 때 생기므로 표시할 때마다 부른다
	static void StopCharactersReceivingDecals(UWorld* World);

	// SkillTable의 Fx를 HitShape에 맞춰 재생한다. 장판은 조준 지점에 DurationMs 동안, 부채꼴·직선은 타격 시점에 시전자 발밑에서 1회,
	// 투사체는 타격 시점(HitDelayMs = 시위를 놓는 순간)에 화살 연출(AProjectileFx)을 TargetId 쪽으로 ProjSpeed로 날린다(D-254 — 판정은 서버). ProjMesh가 있으면 함께 싣는다.
	// OutComp·OutTimer(CP1): 내 캐릭터가 먼저 시작한 이펙트를 거부 때 지울 수 있게 장판 컴포넌트와 타이머(장판 끄기 또는 타격 시점 대기)를 돌려준다.
	// 느린 관통 투사체(Pierce, SK2 D-278)는 대상 없이 AimYaw 방향으로 Range까지 날리고 ProjMesh가 있으면 함께 싣는다.
	// OutProjectile: 타격 시점에 만든 투사체 연출 액터를 담는다(거부 때 지움 — 타이머가 이미 돈 뒤의 거부 대비).
	// LaunchGate(관통 투사체): 타격 시점에 bSkip이면 이미 다 맞은 것이라 발사하지 않고, 발사하면 bLaunched를 세운다(GP7).
	// 내 시전(UMyCastComponent)은 입력 때 이 함수를 바로 부른다(CP1).
	void SpawnSkillFx(AJMCharacterBase* Attacker, const FSkillTableRow& Skill, int32 TargetId, float AimYaw, float AimX, float AimY,
		TWeakObjectPtr<UFXSystemComponent>* OutComp = nullptr, FTimerHandle* OutTimer = nullptr,
		TSharedPtr<TWeakObjectPtr<AActor>> OutProjectile = nullptr, TSharedPtr<FProjectileLaunchGate> LaunchGate = nullptr);

private:
	const UJMObjectManager* GetObjectManager() const;
	void SpawnHitFx(int32 AttackerId, int32 SkillId, AJMCharacterBase* Target);

	// 피격 이펙트 대신 고르기(D-254): SC_DAMAGE.skill_id가 0일 때만 쓰는 공격자별 마지막 SC_PLAYER_ATTACK·SC_MONSTER_ATTACK 스킬(공격자 id → 스킬 id, D-359).
	// 몬스터 스킬(9xxx)은 SkillTable에 없을 수 있어 그때는 재생하지 않는다. Room이 바뀌면 비운다.
	TMap<int32, int32> LastAttackSkill;

	// 맞힐 수가 정해진 관통 투사체(SkillTable.MaxTargets > 0, 몬스터 돌 던지기 — D-334)의 연출: 공격자 id → (연출 액터, 남은 명중 수).
	// 서버 판정은 앞사람에서 멈추지만 연출은 끝점까지 날아가므로, 그 공격자의 같은 스킬 SC_DAMAGE가 올 때마다 세어 다 채우면 멈춘다.
	// 공격자마다 쏜 순서대로 둔다(GP7): 앞 돌이 날아가는 중에 다음 시전이 와도 앞 돌의 명중은 앞 돌이 받는다. 비행이 끝난 것은 지운다.
	// 발사(타격 시점 타이머) 전에 다 채우면 LaunchGate.bSkip을 세워 발사하지 않게 한다(가까운 거리 + 프레임 끊김). Room이 바뀌면 비운다.
	struct FStopOnHitProjectile
	{
		TSharedPtr<TWeakObjectPtr<AActor>> Actor;
		TSharedPtr<FProjectileLaunchGate> Gate;
		TWeakObjectPtr<UObject> Caster;   // 발사 전에 시전자 액터가 사라지면(시야 이탈 등) 타이머가 돌지 않으므로 끝난 것으로 본다
		int32 SkillId = 0;
		int32 RemainHits = 0;
		bool IsFinished() const;   // 발사 뒤 비행이 끝났거나(액터 없음·AProjectileFx::IsFinished) 발사 전 시전자가 사라짐
	};
	TMap<int32, TArray<FStopOnHitProjectile>> StopOnHitProjectiles;

	// 그리는 중인 경고(공격자 id → 표시 액터). 액터는 스스로 사라지므로 약한 참조로 둔다
	TMap<int32, TArray<TWeakObjectPtr<ATelegraphDecal>>> Telegraphs;
	UPROPERTY() TObjectPtr<class UMaterialInterface> TelegraphMaterial;
};
