# 캐릭터와 장비

플레이어 캐릭터의 구성(체형·능력·이름)과 장비 슬롯·장착 규칙을 다룹니다.

장착 검증과 방송은 [Server/ItemsTrade.md](../Server/ItemsTrade.md#장착), 외형 조립과 장비 표시는 [Client/CharacterEquipment.md](../Client/CharacterEquipment.md), 아이템과 인벤토리 규칙은 [ItemsTrade.md](ItemsTrade.md)에 있습니다.

장비 제작·보정은 [Art/VarcoArmor.md](../Art/VarcoArmor.md), 아트 기준은 [Art/ArtConcept.md](../Art/ArtConcept.md)에 있습니다.

## 캐릭터 구성

- 체형은 `PlayerType` MALE(1)·FEMALE(2) 둘이고 가입 때 정하면 바꿀 수 없습니다. 직업은 없습니다. 몸은 `BodyTable`의 체형별 CoreC 전신이고, 두 체형이 매니퀸 동작(`ABP_PlayerBase`)을 함께 씁니다.
- 캐릭터 능력은 기본 스탯(`PlayerStatTable`, 레벨별·체형 공용)과 장비 보너스의 합이고, 쓸 수 있는 스킬은 장착 무기 타입이 정합니다.
- 모듈형 장비 구조는 플레이어에만 씁니다. 몬스터와 마을 NPC는 통짜 메시입니다.
- 캐릭터 이름은 로그인 ID를 그대로 씁니다.

## 장비 슬롯

- 장비 슬롯은 머리·상의·하의·장갑·신발·무기·보조손 7개입니다. 슬롯 번호(`EquipPart`)와 장비 `itemId`의 관계는 [DataTables.md](DataTables.md#itemtable)에 있습니다.
- `ObjectInfo.equip_items`는 항상 7칸이고 인덱스는 `EquipPart` - 1, 빈 슬롯은 0입니다.
- 보조손(방패)은 한손검(`WeaponType` `Sword`)을 든 상태에서만 착용할 수 있고 아니면 `EQUIP_RESULT_NEED_SWORD`로 거부합니다. 무기를 바꿀 때 방패를 함께 내리는 처리는 [Server/ItemsTrade.md](../Server/ItemsTrade.md#방패)에 있습니다.
- 맨손(무기 칸이 빈 상태)은 `ItemTable` 행이 없고 외형 변화도 없습니다. 무기 슬롯이 비면 무기 타입이 `Unarmed`입니다.

## 가리는 범위

- 부위마다 실제로 가리는 몸 범위를 아이템별로 정합니다(`ItemTable.Mask`). 긴 소매는 팔과 몸통, 민소매 흉갑은 몸통만 가립니다.
