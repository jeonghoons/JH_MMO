#pragma once

#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "ItemTableRow.generated.h"

// Common/DataTable/SkillTable.csv·ItemTable.csv 의 enum 값과 이름이 같아야 한다. (서버 ServerData.h 의 WeaponType / ItemSlot / ItemTier / ItemGrade / ItemUseEffect)

// 스킬이 종속되는 무기 타입. 플레이어는 장착 무기가 정하고(비면 Unarmed), None은 무기가 아닌 아이템에만 쓴다.
UENUM(BlueprintType)
enum class EWeaponType : uint8
{
	None,
	Unarmed,
	Sword,
	Bow,
	TwoHandSword,   // 4 = WeaponTypeTable 행 이름·스킬 ID 첫 자리(4001·4002, D-240·D-253). 방패 불가
	Monster         // 몬스터 스킬(9xxx)용 — WeaponTypeTable 행 없음. 숫자로 저장하는 곳이 없어 TwoHandSword 뒤로 밀려도 된다(에셋은 이름으로 저장)
};

// 장비 슬롯. 번호 = itemId 첫째 자리 = Protocol::EquipPart (MC3.2)
// None = 장착할 수 없는 아이템(소비 아이템, itemId 첫째 자리 8 — A3.2). 에디터 선택 목록에서만 숨긴다.
UENUM(BlueprintType)
enum class EEquipSlot : uint8
{
	None = 0 UMETA(Hidden),
	Head = 1,
	Top = 2,
	Bottom = 3,
	Gloves = 4,
	Boots = 5,
	Weapon = 6,
	Offhand = 7   // 보조손(방패). 한손검 전용 (MC4.2f)
};

// 장비 티어(외형 계열). 번호 = itemId 둘째 자리.
UENUM(BlueprintType)
enum class EItemTier : uint8
{
	None = 0 UMETA(Hidden),
	Cloth = 1,
	Leather = 2,
	Plate = 3,
	Ornate = 4   // 03등급 근위(IT3, D-251·D-253)
};

// 소비 아이템의 사용 효과 (A3.2). 효과 적용은 서버가 하고, 클라이언트는 표시(쓸 수 있는 아이템인지)에만 쓴다.
UENUM(BlueprintType)
enum class EItemUseEffect : uint8
{
	None,
	HealHp,  // UseValue만큼 HP 회복
	HealMp   // UseValue만큼 MP 회복(IT3, D-253)
};

// 등급. 데이터·아이콘 테두리에만 쓰고 외형은 티어가 정한다.
UENUM(BlueprintType)
enum class EItemGrade : uint8
{
	Common,
	Uncommon,
	Rare,
	Epic     // 03등급(IT3, D-251)
};

// 장비를 입었을 때 몸 섹션 마스크 머티리얼(MI_Body_<M|F>)에 넣는 파라미터. 이름 = 머티리얼 스칼라 파라미터 이름(jm_kit.body_mask.PARAMS).
// Hide* = 1이면 그 영역을 지운다, *KeepCm = 손목·발목에서 남기는 길이. 여러 아이템을 입으면 Hide*는 큰 값, KeepCm은 그 영역을 지운 아이템의 값.
USTRUCT(BlueprintType)
struct FBodyMaskParams
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly) float HideTorso = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float HideArms = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float ArmKeepCm = 8.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float HideLegs = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float LegKeepCm = 8.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float HideFeet = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float HideHands = 0.f;
};

// 특정 장갑과 무기 조합에만 적용하는 손 소켓 기준 보정. 등 부착은 그대로 둔다.
USTRUCT(BlueprintType)
struct FGloveGripOffset
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 WeaponId = 0;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FTransform OffsetM = FTransform::Identity;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FTransform OffsetF = FTransform::Identity;
};

// Common/DataTable/ItemTable.csv 의 한 행. 컬럼명은 CSV 헤더와 1:1이다.
// RowName = itemId 문자열(슬롯 1자리 + 티어 1자리 + 일련번호 2자리, 예: 6101 = 천 한손검, 8001 = HP 물약 — Slot·Tier None).
// 스탯 수치의 권위는 서버이며, 클라이언트는 외형·UI에만 쓴다.
// 외형 열은 jm_kit.item_table.export가 items.json·kit_profiles.json에서 생성한다.
USTRUCT(BlueprintType)
struct FItemTableRow : public FTableRowBase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly) EEquipSlot Slot = EEquipSlot::None;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) EItemGrade Grade = EItemGrade::Common;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) EItemTier Tier = EItemTier::None;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) EWeaponType WeaponType = EWeaponType::None;   // 무기만 Sword/Bow
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 BonusAttackDamage = 0;                  // 무기만 (표시용, 계산은 서버)
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 BonusMaxHp = 0;                         // 방어구만 (표시용, 계산은 서버)
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 BonusMaxMp = 0;                         // 투구만 (표시용, 계산은 서버 — IT3)
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 Starter = 0;                            // 1 = 가입 시 기본 장비 (지급은 서버, MC3.3)
	// A3.2 (Docs/Design/DataTables.md "사용과 판매") — 검사·적용은 서버, 클라이언트는 표시용
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 RequiredLevel = 1;                      // 장착(소비 아이템은 사용)에 필요한 레벨
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 MaxStack = 1;                           // 한 칸에 겹치는 최대 수량. 장비는 1
	UPROPERTY(EditAnywhere, BlueprintReadOnly) EItemUseEffect UseEffect = EItemUseEffect::None;   // 장비는 None
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 UseValue = 0;                           // HealHp 회복량
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 UseCooldownMs = 0;                      // 같은 아이템 종류의 재사용 시간
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 SellPrice = 0;                          // 상점에 팔 때 1개당 골드, 0 = 팔 수 없음 (L4 — 표시용, 금액 계산은 서버)

	// 이하 클라이언트 전용(서버 로더는 읽지 않음)
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FText DisplayName;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TSoftObjectPtr<UTexture2D> Icon;
	// 스켈레탈 슬롯(상의·하의·장갑·장화)의 체형별 메시. Leader Pose로 몸을 따라간다.
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TSoftObjectPtr<USkeletalMesh> MeshM;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TSoftObjectPtr<USkeletalMesh> MeshF;
	// 정적 슬롯(머리·무기)의 메시. 본/소켓에 붙인다(체형 공용).
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TSoftObjectPtr<UStaticMesh> StaticMesh;
	// 정적 슬롯이 붙는 본/소켓(머리 head, 한손검 hand_r, 활 hand_l)과 체형별 상대 변환. 스켈레탈 슬롯은 비어 있다.
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName AttachSocket;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FTransform AttachM;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FTransform AttachF;
	// 입었을 때 몸 마스크(슬롯 기본값 + 아이템 덮어쓰기를 합친 값)
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FBodyMaskParams Mask;
	// 1 = 헤어를 숨긴다(두건·투구)
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 HideHair = 0;
	// 무기를 등에 멜 때의 본/소켓과 체형별 상대 변환(MC4.2d-2, 생성 열). 비어 있으면 등에 메지 않는 무기(항상 손에 듦).
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName BackSocket;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FTransform BackM;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FTransform BackF;
	// 투구 전용 머리카락이 없으면 기존 HideHair 규칙을 따른다.
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TSoftObjectPtr<USkeletalMesh> HelmetHairM;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TSoftObjectPtr<USkeletalMesh> HelmetHairF;
	// 장갑을 벗거나 다른 상의를 입으면 상의 본래의 손목 노출 길이를 쓴다.
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 SleeveTopId = 0;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float SleeveKeepCm = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TArray<FGloveGripOffset> GripOffsets;
};
