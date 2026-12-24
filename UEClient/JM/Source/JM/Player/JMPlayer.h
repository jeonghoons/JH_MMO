#pragma once

#include "CoreMinimal.h"
#include "Character/JMCharacterBase.h"
#include "Data/ItemTableRow.h"
#include "JMPlayer.generated.h"

class UAnimMontage;
UCLASS()
class JM_API AJMPlayer : public AJMCharacterBase
{
	GENERATED_BODY()
public:
	AJMPlayer();
	virtual void SetPlayerData(const Protocol::ObjectInfo& ObjInfo) override;

protected:
	// 외형 = 체형 + 장착 목록(BodyTable·ItemTable, MC4.1)
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Equipment")
	TObjectPtr<class UEquipmentComponent> Equipment;

	void RefreshEquipment();

public:
	// 장착 무기의 타입(스킬 조회 키). 무기 슬롯이 비면 Unarmed. ObjectInfo.equip_items(서버 값)의 무기로 ItemTable을 조회한다.
	EWeaponType GetWeaponType() const;

	// SC_CHANGE_EQUIP 반영: 장착 목록과 서버가 계산한 최종 스탯을 그대로 넣고 외형을 바꾼다.
	void ApplyEquipChange(Protocol::EquipPart Part, int32 ItemId, const Protocol::StatInfo& Stat);

	// 무기 등에 메기(MC4.2d-2, DECISIONS 2026-11-09, 클라 연출 전용 — 모든 클라가 같은 이벤트로 각자 계산):
	// 공격(SC_PLAYER_ATTACK)·조준 시작 → 즉시 손, 조준 해제·공격 뒤(손에 든 동안 피격 포함) SheatheDelaySec이 지나면 넣기 동작 → SheatheSwapSec에 등.
	virtual int32 GetWeaponStance() const override;
	// ObjectInfo.equip_items의 보조손(EquipPart OFFHAND)이 비어 있지 않은가(서버 값 — 무기가 한손검이 아니면 서버가 비운다)
	virtual bool HasOffhandItem() const override;
	virtual void SetSheatheData(bool bInCanSheathe, float DelaySec, UAnimMontage* Montage, float SwapSec) override;
	virtual void SetSkillAiming(int32 SkillId) override;
	virtual void OnAttack(const struct FSkillTableRow* Skill) override;
	virtual void OnDamaged(int32_t Damage, int32_t RemainHP) override;
	// 사망: 넣기 타이머를 멈춰 죽은 몸의 무기를 옮기지 않는다. 부활: 넣을 수 있는 무기는 즉시 등(새로 생긴 관찰자 액터·재접속과 같은 자세, GP8 D-360)
	virtual void OnDead() override;
	virtual void OnRevive(const Protocol::PositionInfo& Pos, int32 Hp) override;
	// 늘 손에 든 상태(넣을 수 있는 무기도 등에 메지 않음) — 인벤토리 캐릭터 그림(UI5)이 무기별 손에 든 Idle을 보이도록 쓴다
	void SetAlwaysDrawn(bool bEnable);

	// 마을 NPC 통짜 외형(NpcTable.Mesh·IdleAnim, GP5 D-351): 본 메시를 그 메시로 바꾸고 대기 동작만 반복 재생한다.
	// 이후 서버의 체형·장착 외형(SetPlayerData·ApplyEquipChange)은 외형에 반영하지 않는다. SetPlayerData보다 먼저 부른다.
	// 메시·동작 중 하나라도 null이면 아무것도 바꾸지 않는다(모듈 외형 그대로).
	void SetFixedLook(class USkeletalMesh* LookMesh, class UAnimSequence* IdleAnim);
	// 액터 원점(캡슐 중심)에서 머리 꼭대기까지. 통짜 외형은 키가 저마다 달라 메시 바운드로, 아니면 캡슐 반높이로 잰다
	float GetHeadTopOffset() const;

protected:
	void DrawWeapon();
	void RestartSheatheTimer();
	void BeginSheathe();
	void FinishSheathe();
	void ResetWeaponToBack();

	bool bCanSheathe = false;
	bool bWeaponDrawn = false;
	bool bAlwaysDrawn = false;
	bool bFixedLook = false;
	float SheatheDelaySec = 0.f;
	float SheatheSwapSec = 0.f;
	UPROPERTY(Transient) TObjectPtr<UAnimMontage> SheatheMontage;
	FTimerHandle SheatheTimer;
	FTimerHandle SheatheSwapTimer;

};
