# 캐릭터 & 장비 설계 (매니퀸 모듈형)

플레이어 캐릭터의 구성과 장착 규칙입니다. 아트 기준은 [DESIGN_ART_CONCEPT.md](DESIGN_ART_CONCEPT.md), 아이템 인스턴스·인벤토리는 [DESIGN_ITEMS_TRADE.md](DESIGN_ITEMS_TRADE.md)에 있습니다.

## 캐릭터 = 체형 + 장비
- 플레이어는 **UE 매니퀸 공용 스켈레톤** 하나를 씁니다. 체형은 `PlayerType` MALE(1, Manny) / FEMALE(2, Quinn)이며 **가입 때 고정**합니다. 직업은 없습니다.
- 캐릭터의 능력은 **기본 스탯(PlayerStatTable — 레벨별, 체형 공용) + 장비 보너스**, 쓸 수 있는 스킬은 **장착 무기 타입**이 정합니다([DESIGN_COMBAT_SKILL.md](DESIGN_COMBAT_SKILL.md)).
- 이 문서의 모듈형 구조는 플레이어에만 적용합니다. 몬스터·마을 NPC는 통짜 메시입니다([DESIGN_ART_CONCEPT.md](DESIGN_ART_CONCEPT.md)).
- 캐릭터 이름은 로그인 ID를 그대로 씁니다.

## 슬롯 7개
| 슬롯 | 메시 | 붙는 곳 | 기본 숨김 부위 |
|---|---|---|---|
| 머리(Head) | 정적 | `head` 본 | hair |
| 상의(Top) | 스켈레탈 | Leader Pose | torso (+arms, 아이템별) |
| 하의(Bottom) | 스켈레탈 | Leader Pose | legs |
| 장갑(Gloves) | 스켈레탈 | Leader Pose | hands |
| 장화(Boots) | 스켈레탈 | Leader Pose | feet |
| 무기(Weapon) | 정적 | 손 소켓(전투) / 등 소켓(비전투) | — |
| 보조손(Offhand, 방패) | 정적 | `hand_l` 본(손등 쪽에 앞면, 팔뚝에 찬 자세) | — |

- `EquipPart` enum = HEAD 1 · TOP 2 · BOTTOM 3 · GLOVES 4 · BOOTS 5 · WEAPON 6 · OFFHAND 7(= itemId 첫째 자리). `ObjectInfo.equip_items`는 항상 7칸, 인덱스 = EquipPart − 1(빈 슬롯 0).
- 겹쳐 입기(상의 위 흉갑), 어깨·망토 슬롯은 후속입니다.
- **보조손(방패)**: 한손검(WeaponType `Sword`)을 든 상태에서만 착용합니다(아니면 `EQUIP_RESULT_NEED_SWORD`). 방패를 낀 채 무기를 다른 타입으로 바꾸면 서버가 보조손을 비우고 **보조손 해제 `SC_CHANGE_EQUIP`을 먼저, 무기 변경을 다음에** 방송합니다(두 패킷 모두 최종 스탯). 로그인 때 저장 값이 어긋나 있으면(검이 아닌데 방패) 보조손만 비웁니다. 막기 동작·판정은 없습니다. 클라는 방패가 있으면 `UJMAnimInstance.LeftArmOverrideAlpha` = 0(무기 레이어의 왼팔 = 방패 든 자세), 없으면 1(맨손 포즈로 덮기).

## 몸 = 키트 부위 + 장비가 덮는 영역 지우기
- 베이스 바디는 **Fab CoreCharacters 키트의 남/여 몸**(`Content/CoreC` — git 제외 외부 팩)이고, **키트가 나눠 둔 부위 메시를 그대로** 씁니다: Face·Eyes·Teeth·Hair·Torso(팔 포함)·Hands·Legs·Feet. 머티리얼은 키트 원본. 체형별 부위 메시 경로·숨김 규칙은 데이터(`BodyTable`)로 지정해 몸을 바꿔도 코드를 고치지 않습니다.
- **장비 메시는 키트 의상과 같은 뼈대**(본 89개·이름·순서·바인드 포즈)여야 합니다. 다르면 Leader Pose에서 팔·소매가 벌어집니다. 검사는 `jm_kit.skeleton_check`. 남녀 키트 스켈레톤은 본 순서도 달라서 장비 메시는 체형별로 따로 만듭니다.
- 캐릭터 구성(클라이언트):
  - **Leader = 보이는 몸**: 기본 `Mesh` = 키트 `Body_Combined`(얼굴 + 몸 섹션), 애니메이션 재생.
  - 눈·이·헤어 + 스켈레탈 슬롯 4개: Leader Pose로 Leader를 따라갑니다.
  - 정적 슬롯 3개(머리·무기·보조손): 본/소켓에 부착, 상대 변환은 데이터(`ItemTable.AttachSocket`·`AttachM/F`).
- **몸 마스킹**: 몸 부위를 숨기지 않고 장비가 덮는 영역만 지웁니다. 몸 머티리얼 `MI_Body_<M|F>`의 MID에 슬롯별 파라미터(상의 `HideTorso`·`HideArms`·`ArmKeepCm`, 하의 `HideLegs`·`LegKeepCm`, 신발 `HideFeet`)를 넣고, 아이템 데이터가 덮어쓸 수 있습니다. 여러 아이템의 마스크는 Hide*는 최댓값, KeepCm은 그 영역을 지운 아이템 값으로 합칩니다. 머리 장비의 `HideHair`면 헤어를 숨깁니다.
  - 손목·발목 근처는 남겨 옷 끝과 손·발 사이에 틈이 보이지 않게 합니다. 목·손목·발목 경계는 옷이 덮어야 합니다(칼라·소매·장갑·밑단·장화 겹침). 경계 수치는 체형마다 다릅니다.
  - 장착 목록이 바뀌면 마스크를 다시 계산합니다. 아무것도 안 입은 슬롯은 맨몸이 보입니다.
- 부위 컴포넌트는 리더 기준 bounds를 씁니다(`bUseBoundsFromLeaderPoseComponent`). 부위 메시 자체 bounds는 기준 자세라 팔을 뻗는 모션에서 잘못 컬링될 수 있습니다.
- 표시 방식은 `UEquipmentAppearance`(추상) 뒤에 있습니다(지금 `ULeaderPoseAppearance`). 메시 병합·Mutable로 바꿀 때는 이 클래스만 교체합니다(`AppearanceClass`).
- 늦게 끝난 옛 에셋 로드는 요청 번호로 버립니다. 방 입장 전에 체형 2개 + 장비 전체를 미리 로드합니다.

## 아이템 (ItemTable)
- 장비 아이템 한 행 = 슬롯, 등급, 티어, 스탯 보너스, 무기 타입(무기만), 외형 경로(클라 전용). 컬럼은 [DESIGN_DATA.md](DESIGN_DATA.md), 세트·능력치는 [DESIGN_BALANCE.md](DESIGN_BALANCE.md).
- 최종 스탯은 서버가 계산합니다.
- 맨손은 아이템 행이 없습니다. 무기 슬롯이 비면 무기 타입 = Unarmed입니다.
- 가입 시 기본 장비는 `ItemTable.Starter` = 1인 행이며 가입 트랜잭션에서 지급합니다.

## 장착 흐름 (서버 권위)
1. 클라이언트: `CS_CHANGE_EQUIP(part, item_db_id)`(내 인벤토리의 아이템, 0 = 해제).
2. 서버 검증: 형식(슬롯·보유·아이템 슬롯·방패는 한손검) → 상태(사망·시전·레벨) → 빈도(`ServerEquipMinIntervalMs`, 요청 시점) → 진행 중인 작업 → 빈 칸. 순서와 DB 처리의 상세는 [DESIGN_ITEMS_TRADE.md](DESIGN_ITEMS_TRADE.md).
3. **DB 성공 뒤** 메모리 반영: 장착 목록·최종 스탯 재계산. **무기 슬롯이 바뀌면(착용·해제 모두) `MovementTable.ServerWeaponSwapLockMs` 동안 행동 잠금**(공용 행동 잠금 재사용, 결과 적용 시점부터). 스왑 잠금 중에도 방어구 교체는 받습니다. 무기 장착이 DB에 가 있는 동안에는 그 플레이어의 시전 요청을 받지 않습니다. 스킬 쿨타임은 스킬별로 유지됩니다. 최대 HP가 줄면 현재 HP를 새 최대치로 자르고, 늘어도 회복하지 않습니다.
4. 서버 방송: `SC_CHANGE_EQUIP(objectId, part, itemId, 최종 스탯)`을 AOI 전체(본인 포함)에. 거부는 본인에게만 `SC_CHANGE_EQUIP_RESULT`. 처음 보이는 캐릭터는 `ObjectInfo.equip_items`(슬롯 순서)로 받습니다.
5. 클라이언트 반영: itemId로 ItemTable을 조회해 메시를 바꾸고 몸 마스크를 다시 계산합니다. 스탯은 받은 값을 그대로 씁니다.
