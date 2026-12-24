#include "Player/JMPlayer.h"
#include "Game/JMGameInstance.h"
#include "Character/EquipmentComponent.h"
#include "Character/EquipmentAppearance.h"
#include "Managers/JMDataManager.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequence.h"
#include "Engine/SkeletalMesh.h"
#include "TimerManager.h"
#include "Data/SkillTableRow.h"

AJMPlayer::AJMPlayer()
{
	Equipment = CreateDefaultSubobject<UEquipmentComponent>(TEXT("Equipment"));
}

EWeaponType AJMPlayer::GetWeaponType() const
{
	const int32 WeaponIndex = static_cast<int32>(Protocol::EQUIP_PART_WEAPON) - 1;   // equip_items는 슬롯 순서(EquipPart - 1)
	const int32 WeaponId = WeaponIndex < ObjectInfo.equip_items_size() ? ObjectInfo.equip_items(WeaponIndex) : 0;
	if (WeaponId == 0) return EWeaponType::Unarmed;

	const UJMDataManager* DataManager = GetGameInstance() ? GetGameInstance()->GetSubsystem<UJMDataManager>() : nullptr;
	const FItemTableRow* Item = DataManager ? DataManager->FindItemById(WeaponId) : nullptr;
	return (Item && Item->WeaponType != EWeaponType::None) ? Item->WeaponType : EWeaponType::Unarmed;
}

bool AJMPlayer::HasOffhandItem() const
{
	const int32 Index = static_cast<int32>(Protocol::EQUIP_PART_OFFHAND) - 1;
	return Index < ObjectInfo.equip_items_size() && ObjectInfo.equip_items(Index) != 0;
}

void AJMPlayer::ApplyEquipChange(Protocol::EquipPart Part, int32 ItemId, const Protocol::StatInfo& Stat)
{
	const int32 Index = static_cast<int32>(Part) - 1;
	if (Index < 0 || Index >= EQUIP_SLOT_COUNT) return;
	while (ObjectInfo.equip_items_size() < EQUIP_SLOT_COUNT) ObjectInfo.add_equip_items(0);
	const int32 OldItemId = ObjectInfo.equip_items(Index);
	ObjectInfo.set_equip_items(Index, ItemId);

	// 무기가 바뀌면 새 무기는 등에 멘 상태로 시작한다(넣기 값은 외형 로드 뒤 SetSheatheData로 온다).
	// 같은 번호의 무기로 바꾸면 외형을 다시 로드하지 않아 SetSheatheData도 오지 않으므로 지금 자세를 그대로 둔다(등에 넣지 않는 무기가 등에 남는다).
	if (Part == Protocol::EQUIP_PART_WEAPON && OldItemId != ItemId) ResetWeaponToBack();

	ObjectInfo.mutable_stat()->CopyFrom(Stat);
	RefreshMoveSpeed();   // 스탯 × 조준 배율 (방어구 교체는 조준을 풀지 않는다)

	if (Equipment && !bFixedLook) Equipment->SetSlotItem(Index, ItemId);
}

void AJMPlayer::SetFixedLook(USkeletalMesh* LookMesh, UAnimSequence* IdleAnim)
{
	USkeletalMeshComponent* MeshComp = GetMesh();
	if (LookMesh == nullptr || IdleAnim == nullptr || MeshComp == nullptr) return;
	bFixedLook = true;
	MeshComp->SetSkeletalMesh(LookMesh);
	MeshComp->SetAnimationMode(EAnimationMode::AnimationSingleNode);
	MeshComp->PlayAnimation(IdleAnim, true);
}

float AJMPlayer::GetHeadTopOffset() const
{
	const USkeletalMeshComponent* MeshComp = GetMesh();
	const USkeletalMesh* LookMesh = (bFixedLook && MeshComp) ? MeshComp->GetSkeletalMeshAsset() : nullptr;
	if (LookMesh == nullptr) return GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	const FBoxSphereBounds Bounds = LookMesh->GetBounds();
	return MeshComp->GetRelativeLocation().Z + (Bounds.Origin.Z + Bounds.BoxExtent.Z) * MeshComp->GetRelativeScale3D().Z;
}

int32 AJMPlayer::GetWeaponStance() const
{
	if (IsSkillAiming()) return 2;
	return (!bCanSheathe || bWeaponDrawn) ? 1 : 0;
}

void AJMPlayer::SetSheatheData(bool bInCanSheathe, float DelaySec, UAnimMontage* Montage, float SwapSec)
{
	bCanSheathe = bInCanSheathe;
	SheatheDelaySec = DelaySec;
	SheatheMontage = Montage;
	SheatheSwapSec = SwapSec;
	// 넣을 수 없는 무기(SheatheDelaySec 0 또는 BackSocket 없음)는 항상 손에 든다.
	// 무기를 바꿀 때 ResetWeaponToBack이 등으로 옮겨 두므로 여기서 손으로 돌려야 한다(아이템에 BackSocket이 있으면 등에 남는 문제 — D-248 뒤 한손검).
	if (!bCanSheathe)
	{
		bWeaponDrawn = false;
		if (Equipment) Equipment->SetWeaponOnBack(false);
		return;
	}
	// 늘 손에 든 캐릭터(인벤토리 그림): 넣을 수 있는 무기도 손에 들고 넣기 타이머를 쓰지 않는다
	if (bAlwaysDrawn)
	{
		bWeaponDrawn = true;
		if (Equipment) Equipment->SetWeaponOnBack(false);
		return;
	}
	// 로드가 늦게 끝나는 사이 조준·공격으로 이미 꺼냈으면 그대로 둔다
	if (bCanSheathe && (bWeaponDrawn || IsSkillAiming()))
	{
		bWeaponDrawn = false;
		DrawWeapon();
		if (!IsSkillAiming()) RestartSheatheTimer();
	}
}

void AJMPlayer::SetSkillAiming(int32 SkillId)
{
	const bool bWasAiming = IsSkillAiming();
	Super::SetSkillAiming(SkillId);
	if (SkillId != 0)
	{
		DrawWeapon();
		GetWorldTimerManager().ClearTimer(SheatheTimer);
	}
	else if (bWasAiming && bWeaponDrawn)
	{
		RestartSheatheTimer();
	}
}

void AJMPlayer::OnAttack(const FSkillTableRow* Skill)
{
	DrawWeapon();   // 몽타주보다 먼저 손으로(꺼내는 모션 없이 — 서버 타격 시점을 늦추지 않는다)
	Super::OnAttack(Skill);
	if (!IsSkillAiming()) RestartSheatheTimer();
}

void AJMPlayer::OnDamaged(int32_t Damage, int32_t RemainHP)
{
	Super::OnDamaged(Damage, RemainHP);
	if (bWeaponDrawn && !IsSkillAiming()) RestartSheatheTimer();
}

void AJMPlayer::OnDead()
{
	Super::OnDead();   // 안에서 조준을 풀며 넣기 타이머를 다시 걸 수 있으므로 그 뒤에 지운다
	GetWorldTimerManager().ClearTimer(SheatheTimer);
	GetWorldTimerManager().ClearTimer(SheatheSwapTimer);
}

void AJMPlayer::OnRevive(const Protocol::PositionInfo& Pos, int32 Hp)
{
	Super::OnRevive(Pos, Hp);
	if (!bCanSheathe || bAlwaysDrawn) return;   // 넣을 수 없는 무기는 늘 손
	GetWorldTimerManager().ClearTimer(SheatheTimer);
	GetWorldTimerManager().ClearTimer(SheatheSwapTimer);
	if (SheatheMontage)
	{
		if (UAnimInstance* Anim = GetMesh() ? GetMesh()->GetAnimInstance() : nullptr)
			if (Anim->Montage_IsPlaying(SheatheMontage)) Anim->Montage_Stop(0.f, SheatheMontage);
	}
	bWeaponDrawn = false;
	if (Equipment) Equipment->SetWeaponOnBack(true);
}

void AJMPlayer::DrawWeapon()
{
	if (!bCanSheathe) return;
	GetWorldTimerManager().ClearTimer(SheatheSwapTimer);
	if (SheatheMontage)
	{
		if (UAnimInstance* Anim = GetMesh() ? GetMesh()->GetAnimInstance() : nullptr)
			if (Anim->Montage_IsPlaying(SheatheMontage)) Anim->Montage_Stop(0.1f, SheatheMontage);
	}
	if (bWeaponDrawn) return;
	bWeaponDrawn = true;
	if (Equipment) Equipment->SetWeaponOnBack(false);
}

void AJMPlayer::RestartSheatheTimer()
{
	if (!bCanSheathe || !bWeaponDrawn || SheatheDelaySec <= 0.f) return;
	GetWorldTimerManager().SetTimer(SheatheTimer, this, &AJMPlayer::BeginSheathe, SheatheDelaySec, false);
}

void AJMPlayer::SetAlwaysDrawn(bool bEnable)
{
	bAlwaysDrawn = bEnable;
	if (!bEnable) return;
	GetWorldTimerManager().ClearTimer(SheatheTimer);
	GetWorldTimerManager().ClearTimer(SheatheSwapTimer);
	// 넣기 값이 이미 와 있으면 바로 손으로(아직이면 SetSheatheData가 처리)
	if (bCanSheathe)
	{
		bWeaponDrawn = true;
		if (Equipment) Equipment->SetWeaponOnBack(false);
	}
}

void AJMPlayer::BeginSheathe()
{
	if (bAlwaysDrawn || !bWeaponDrawn || IsSkillAiming() || IsDeadActor()) return;
	UAnimInstance* Anim = (SheatheMontage && GetMesh()) ? GetMesh()->GetAnimInstance() : nullptr;
	if (Anim && Anim->Montage_Play(SheatheMontage) > 0.f && SheatheSwapSec > 0.f)
	{
		// 손이 등에 닿는 순간 소켓을 바꾼다(그 전에 공격·조준하면 DrawWeapon이 취소)
		GetWorldTimerManager().SetTimer(SheatheSwapTimer, this, &AJMPlayer::FinishSheathe, SheatheSwapSec, false);
		return;
	}
	FinishSheathe();
}

void AJMPlayer::FinishSheathe()
{
	if (bAlwaysDrawn || !bWeaponDrawn) return;
	bWeaponDrawn = false;
	if (Equipment) Equipment->SetWeaponOnBack(true);
}

void AJMPlayer::ResetWeaponToBack()
{
	GetWorldTimerManager().ClearTimer(SheatheTimer);
	GetWorldTimerManager().ClearTimer(SheatheSwapTimer);
	bWeaponDrawn = false;
	bCanSheathe = false;   // 새 무기의 값은 SetSheatheData가 다시 채운다
	if (bAlwaysDrawn) return;   // 늘 손에 든 캐릭터는 등으로 옮기지 않는다(새 무기 로드 뒤 SetSheatheData가 손으로)
	if (Equipment) Equipment->SetWeaponOnBack(true);
}

void AJMPlayer::SetPlayerData(const Protocol::ObjectInfo& ObjInfo)
{
	Super::SetPlayerData(ObjInfo);
	// 인벤토리 미리보기(늘 손에 든 Idle)는 Tick이 꺼져 있어 속도가 0으로 돌아오지 않는다 — 받은 속도를 버린다(FP1)
	if (bAlwaysDrawn)
	{
		DestPosition.set_v_x(0.f);
		DestPosition.set_v_y(0.f);
		DestPosition.set_v_z(0.f);
	}
	RefreshEquipment();
}

void AJMPlayer::RefreshEquipment()
{
	if (Equipment == nullptr || bFixedLook) return;
	// equip_items는 슬롯 순서(EquipPart - 1), 빈 슬롯 0. 체형은 가입 때 고정(1 MALE, 2 FEMALE)
	TArray<int32> Items;
	for (int32 i = 0; i < ObjectInfo.equip_items_size(); ++i) Items.Add(ObjectInfo.equip_items(i));
	Equipment->SetLoadout(static_cast<int32>(ObjectInfo.player_type()), Items);
}
