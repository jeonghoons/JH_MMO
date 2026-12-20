# DESIGN_DATA

서버와 클라이언트가 함께 지키는 데이터 테이블 규약입니다. 열 목록은 CSV 머리를 보고, 이 문서에는 이름만으로 뜻이 분명하지 않은 열과 지켜야 하는 규칙만 둡니다.

## 원칙
- 스탯, 장비·무기, 스킬(쿨타임·시전 시간·판정 방식), 이동 수치, UI 정의는 DataTable로 관리하고 코드에 수치를 하드코딩하지 않습니다.
- **`Common/DataTable/*.csv`가 공용 기준**이고 서버와 UE가 같은 CSV를 읽습니다. **수치의 권위는 서버**이고, 클라이언트 DataTable은 연출·UI·애셋 참조용입니다.
- 수치 원본이 `Tools/Balance/balance.py`인 표·열은 그 스크립트를 고친 뒤 `python -I Tools/Balance/balance.py --write`(바뀔 줄만 보려면 `--diff`)로 CSV에 씁니다. CSV를 손으로 고치면 다음 `--write` 때 덮어써집니다. 근거는 [DESIGN_BALANCE.md](DESIGN_BALANCE.md).

## 파일 위치
| 종류 | 경로 | 역할 |
|---|---|---|
| CSV | `Common/DataTable/<Table>.csv` | 서버/UE가 읽는 기준 |
| xlsx | `Common/DataTable/<Table>.xlsx` | 편집용(선택, 지금은 없음). 만들면 CSV와 함께 유지 |
| DataTable 애셋 | `UEClient/JM/Content/Data/DT_<Table>.uasset` | UE에서 쓰는 형태 |
| Row 구조체 | `UEClient/JM/Source/JM/Data/<Table>Row.h` | CSV 열과 1:1 |

## 동기화 규칙
- **CSV가 항상 최신이어야 합니다.** xlsx나 DataTable을 고친 직후 CSV를 갱신하고, 나머지 한쪽도 맞춥니다.
- 한 테이블은 **한 번에 한 곳에서만** 편집합니다(양방향 병합 수단이 없음).
- xlsx 편집: `CSV UTF-8(쉼표로 분리)`로 CSV를 덮어쓴 뒤 UE에서 DataTable Reimport.
- DataTable 편집: Asset Actions → Export as CSV로 덮어쓰고 xlsx도 맞춥니다.
- **UE가 임포트하는 표의 CSV를 고치면 `reimport_csv`로 해당 `DT_<Table>`을 다시 채웁니다.** 빠뜨리면 클라이언트만 옛 값을 씁니다. enum 열에 새 값을 넣었으면 UE enum에 먼저 추가해야 임포트됩니다.
- 수치 변경은 **서버 재시작**으로 반영됩니다(핫 리로드 없음).
- Excel 임시 파일(`~$*.xlsx`)은 커밋하지 않습니다.

## CSV 규약
- 인코딩 UTF-8, 구분자 쉼표, 첫 행은 헤더. 값에 쉼표를 쓰지 않습니다(문구 열 포함).
- **키 열**: 첫 열 `Name`에 정수 ID를 씁니다. UE가 첫 열을 RowName으로 쓰므로 Row 구조체에는 `Id` 필드를 두지 않고, 조회는 `FName(FString::FromInt(Id))`.
- **ID 공간**: 테이블마다 독립이며 `1001`부터. 종류 구분이 필요하면 앞자리로 나눕니다(SkillTable·ItemTable). 예외: `QuestTable`(1부터, 진행 저장 키라 바꾸지 않음), `BodyTable`·`WeaponTypeTable`(enum 값).
- **열 이름**: PascalCase, Row 구조체 프로퍼티와 1:1. 단위는 접미사(`Sec`, `Ms`, `Cm`, `Deg`, `Pct`).
- **값 표기**: enum은 UENUM 항목명 문자열, 숫자 칸은 비우지 않고 `0`, bool은 `TRUE`/`FALSE`.
- **애셋 참조**: 전체 소프트 경로 문자열(C++은 `TSoftObjectPtr`/`TSoftClassPtr`). 서버는 애셋 참조 열을 읽지 않으므로 클라이언트 전용 열은 같은 표에 두고 서버 로더가 무시합니다. 클라이언트 전용 열은 보통 표의 뒤쪽에 둡니다.
- **ID 간 참조**: 다른 테이블의 정수 ID를 씁니다. 0 = 없음.
- **`.proto` enum과의 일치**: CSV enum 값이 `Enum.proto`의 enum과 겹치면(예: 무기 종류) 양쪽 이름을 같게 둡니다.

## 서버 로더
- 데이터 폴더 찾는 순서: 환경변수 `JH_DATA_DIR` → 서버 설정 `[Paths] DataTable`(기본 `../Common/DataTable`). 상대 경로의 기준은 Server 루트(exe 폴더의 두 단계 위)이고 작업 폴더와 무관합니다.
- **형식 오류·중복 키·범위 위반·없는 참조는 서버 시작을 중단**합니다(줄 번호 포함 메시지). 데이터 버그를 조용히 넘기지 않기 위함입니다. 다른 표를 참조하는 표는 그 표 뒤에 읽습니다.
- 예외: 맵 마커가 가리키는 몬스터·NPC 종류나 구역이 표에 없으면 그 마커만 건너뛰고 ERROR를 남깁니다(방은 실행 중에도 만들어지므로 중단하지 않음).

### 새 표를 추가할 때
1. `Common/DataTable/<이름>Table.csv` — 위 "CSV 규약".
2. 서버가 읽으면 `DataManager::Init()`에 추가하고 검증(형식·범위·다른 표 참조)을 넣습니다. 조회 함수는 `Get<이름>Data`.
3. UE가 읽으면 Row 구조체 `F<이름>TableRow`(`Id` 필드 없음) → `create_from_csv`로 `DT_<이름>Table` → `UJMDataSettings`에 경로(`DefaultGame.ini`) → 조회는 `UJMDataManager`. [UEClient/JM/CLAUDE.md](../UEClient/JM/CLAUDE.md)의 DataTable 표 목록에도 넣습니다.
4. 봇(`Tools/DummyClient/Data/BotData.cpp`)은 `SkillTable`·`NpcTable`·`EconomyTable`만 직접 읽습니다. 봇 행동에 필요할 때만 넣습니다.
5. 아래 "테이블 목록"에 행을 넣고, 뜻이 분명하지 않은 열이 있으면 표별 절을 씁니다.

## 조회 (UE)
- UE 조회는 `UJMDataManager`(GameInstanceSubsystem)를 통해서만 합니다. DataTable 애셋 경로는 코드에 쓰지 않고 `UDeveloperSettings`(`DefaultGame.ini`)에서 지정합니다.

## 테이블 목록
| 테이블 | 읽는 쪽 | 수치 원본 | 용도 |
|---|---|---|---|
| AccountTable | 서버·UE | CSV | 계정 입력 규칙·로그인 실패 잠금(한 행) |
| PlayerStatTable | 서버·UE | balance.py | 레벨별 기본 스탯(체형 공용) |
| ItemTable | 서버·UE | balance.py(수치 열) | 장비·소비·전리품 |
| SkillTable | 서버·UE | balance.py(수치·구조 열) + 몽타주(시각 열) | 플레이어·몬스터 스킬 |
| MonsterTable | 서버·UE | balance.py(수치 열) | 몬스터 종류별 스탯·행동·외형 |
| MonsterSkillTable | 서버 | balance.py | 몬스터가 기본 공격 말고 쓰는 스킬. 열은 [DESIGN_MONSTER_AI.md](DESIGN_MONSTER_AI.md) |
| MonsterPhaseTable | 서버·UE(문구만) | balance.py | 보스 단계 전환. 열은 [DESIGN_MONSTER_AI.md](DESIGN_MONSTER_AI.md) |
| DropTable | 서버 | balance.py | 몬스터별 드랍 |
| ShopTable | 서버 | balance.py | 상점 판매 품목·구매가 |
| QuestTable | 서버·UE | balance.py | 퀘스트 |
| SpawnTable | 서버 | CSV | 맵·구역별 스폰 |
| NpcTable | 서버(외형 열은 UE) | CSV | NPC 종류 |
| EconomyTable | 서버 | CSV | 인벤토리·드랍·거래·경매·상점·파티·회복 규칙(한 행) |
| WorldTable | 서버(UE는 개발 표시용만) | CSV | 맵별 시야(AOI)·부활·채널·던전 |
| MovementTable | 서버·UE | CSV | 이동·카메라·이동 검증(한 행) |
| BodyTable | UE | 생성 | 체형별 기준 캐릭터 구성 |
| WeaponTypeTable | UE | CSV | 무기 종류별 연출 |
| UIStyleTable | UE | CSV | UI 글꼴·스타일 토큰. 규칙은 [DESIGN_UI.md](DESIGN_UI.md) |

## 표별 규칙

### AccountTable
- `Name` 1001 한 행. 서버 상한: `IdMaxLen` ≤ 19(캐릭터 이름 버퍼 20), `PwMaxLen` ≤ 49.
- UE는 입력칸 글자 수와 가입 전 검사에만 쓰고, 잠금 열(`LoginFailLimit`·`LoginLockSec`)은 서버만 씁니다.

### PlayerStatTable
- 행 = 레벨. `Level`이 서버 조회 키(1 이상, 중복 불가)이고, 시작 레벨(1) 행이 없으면 시작 중단. 체형(MALE/FEMALE)은 외형만 다르고 스탯은 같습니다.
- `ExpToNext` 0 = 최대 레벨. 클라이언트는 HUD 경험치 바의 분모 `ExpToNext`만 읽고 스탯 값은 서버 `ObjectInfo.stat`을 씁니다.
- 가입 때 DB에 저장하는 Level·Hp도 이 표에서 가져옵니다(SQL에 수치를 쓰지 않음).
- 최종 스탯 = 기본 + 장비 보너스이며 서버가 계산합니다.
- `PlayerType`(`Enum.proto`)은 **플레이어 체형 전용**입니다(NONE/MALE/FEMALE). 몬스터는 `ObjectType`으로 구분하고 종류는 `ObjectInfo.template_id`로 보냅니다.

### SkillTable
- **ID는 4자리, 첫째 자리 = 무기 종류**(맨손 1, 한손검 2, 활 3, 양손검 4, 몬스터 9 — `WeaponTypeTable.Name`과 같음, 어긋나면 시작 중단).
- 플레이어 스킬의 서버 조회 키는 (`WeaponType`, `Slot`)이고 중복 불가. 클라이언트는 skillId가 아니라 슬롯을 보내고 서버가 현재 무기 종류로 해석합니다. 맨손 기본 공격(Unarmed, 슬롯 0) 행은 반드시 있어야 합니다.
- `Slot`: 0 = 기본 공격, 1~5 = 숫자키. 기본 공격만 `CooldownMs` 0이고 동작 시간·판정 시각·`MoveLockMs`가 `AttackSpeed`로 나뉩니다.
- `Monster` 스킬은 슬롯 색인에 넣지 않습니다. 기본 공격은 `MonsterTable.SkillId`로 찾고 `Slot` 0, 패턴 스킬은 `MonsterSkillTable`로 찾고 `Slot` 1입니다.
- `TargetingType`(`Targeted`/`NonTargeted`)은 `HitShape`(판정 모양)와 별개 축입니다. `HitShape`: `Sector`·`Line`·`Projectile`·`Zone`·`Pierce`(느린 관통 투사체, NonTargeted 필수, `Range`·`Width`·`ProjSpeed` > 0), 몬스터 전용 `Circle`·`Dash`.
- `CastRange`: Targeted는 대상까지, Zone은 놓을 지점까지 최대 거리.
- `DurationMs`/`TickMs`(Zone): 지속 시간 / 한 대상에게 피해를 주는 최소 간격(진입 즉시 피해 후 `TickMs`마다).
- `AimMoveSpeedMul`(조준 중 이동 속도 배율, 0 < 값 ≤ 1)·`AimMaxMs`(조준 최대 유지, 0 = 조준 없는 스킬 — 기본 공격은 반드시 0).
- `MoveLockMs`: 시전부터 이동·몸 방향을 잠그는 시간(= 휘두르기가 끝나는 시각), `0 ≤ MoveLockMs ≤ AnimMs`, 0 = 잠그지 않음.
- `AttackScale`: 피해 공식에서 공격력 반영 %(공식은 [DESIGN_COMBAT_SKILL.md](DESIGN_COMBAT_SKILL.md)).
- `MaxTargets`(0 = 제한 없음): 0이 아니면 `Pierce`여야 하고, 관통 투사체가 앞에 있는 대상부터 이만큼 맞히면 멈춥니다. 클라이언트는 그 공격자의 `SC_DAMAGE`를 세어 연출을 멈춥니다.
- `ProjStartFwdCm`: 관통 투사체 출발점 = 시전자 중심 + 앞으로 이만큼. **서버와 클라이언트가 함께 읽습니다.**
- `TelegraphMs`(몬스터 경고 시간): [DESIGN_MONSTER_AI.md](DESIGN_MONSTER_AI.md).
- **시각 열은 몽타주에서 뽑습니다**: `Montage`가 있는 행의 `AnimMs`(몽타주 1회 길이)·`HitDelayMs`(Skill Hit 노티파이)·`MoveLockMs`(Swing End 노티파이)는 `Common/DataTable/ExportSkillTiming.bat`이 씁니다(에디터를 닫고 실행, 노티파이가 없으면 기존 값 유지). 노티파이를 옮기면 이 배치 → `reimport_csv` → 서버 재시작. `Montage`가 빈 행은 직접 관리합니다.
- 클라이언트 전용 열(서버 로더 무시): `Fx`·`FxBaseRadius`·`HitFx`·`Montage`·`Icon`·`ProjMesh`·`ProjMeshScale`·`ProjStartScale`·`ProjGrowMs`.

### MonsterTable
- `Name` = 몬스터 종류 ID = 스폰 마커의 `monsterTemplateId` = `ObjectInfo.template_id`. 1001 미만은 시작 중단(옛 PlayerType 값을 막기 위함).
- `DisplayName`: 화면 이름. 서버는 읽지 않고, 이름표·마커 미리보기가 씁니다. 퀘스트 문구와 같은 이름을 씁니다.
- `SkillId`: 기본 공격 스킬(`WeaponType` `Monster`, `Slot` 0). 몬스터 피해는 플레이어와 같은 공식이고 공격력은 `AttackDamage` 고정입니다. 몬스터 세기는 이 공격력으로 조절합니다.
- `DeathRemoveDelaySec`(시체를 남기는 시간, `≤ RespawnSec`, 사망 연출 길이에 맞춤), `HitStunMs`(피격 후 행동이 막히는 시간, 피격 모션 길이에 맞춤).
- `WanderRadiusCm`: 대기 중 홈(실제 스폰된 자리)에서 이 반경 안을 배회.
- `AggroRangeCm`: 인식 범위, 0 = 비선공(맞아야 추격). 맞으면 선공·비선공 모두 거리와 무관하게 공격자를 추격합니다.
- `LeashRangeCm`: 홈 기준 추격 제한(0 초과, `WanderRadiusCm` 이상). 넘으면 추격을 포기하고 홈으로 걸어갑니다.
- `ReturnMode`: 0 = 걸어서 복귀·피해 받음·HP 유지, 1 = 복귀 중 피해 무시 + 홈 도착 시 HP 전량 회복.
- `Scale`: 크기 배율(0.3~3). 클라이언트가 액터 전체(캡슐·메시·HP 막대 위치)에 곱합니다.
- `BodyRadiusCm`: 몸 반경. 서버가 이 몬스터를 맞히는 판정에 더합니다(기준 캡슐 반경 42cm × `Scale`). 플레이어는 0(중심점).
- `Level`: 이름표 표시용, 서버 판정에 쓰지 않습니다.
- `CallRadiusCm`(무리 호출 반경, 0 = 부르지 않음)·`KeepRangeCm`(원거리형이 유지하는 최소 거리, 0 = 근접형, 기본 공격 사거리보다 작아야 함). 동작은 [DESIGN_MONSTER_AI.md](DESIGN_MONSTER_AI.md).
- 클라이언트 전용 외형 열: `Mesh`, `AnimClass`(애님 블루프린트 클래스 경로 `..._C`), `Locomotion`(1D 블렌드스페이스, 축 = 크기 1 기준 자연 속도), `HitMontage`·`DeathMontage`(사망은 Auto Blend Out 끔), `WeaponMesh`(메시 소켓 `WeaponSocket`에 붙임). `AnimClass`가 비면 메시만 바꾸고, 있으면 캡슐을 메시 키에 맞춥니다(반경 = `BodyRadiusCm` / `Scale`).
- 서버가 주는 몬스터 z는 지면(내비메시) 높이이므로 클라이언트가 캡슐 반높이(크기 배율 반영)를 더해 따라갑니다. 더하지 않으면 원격 보간과 이동 컴포넌트가 높이를 두고 다퉈 서 있는 몬스터가 떱니다.

### ItemTable
- **itemId = 4자리 `[슬롯][티어][일련번호 01~99]`**. 슬롯: Head 1·Top 2·Bottom 3·Gloves 4·Boots 5·Weapon 6·Offhand 7(`EquipPart` 번호와 같음). 티어(= 등급 + 1): Cloth 1·Leather 2·Plate 3·Ornate 4. 무기 일련번호: 01 한손검, 02 활, 03 양손검. 장착할 수 없는 아이템은 `80xx`(01~49 소비, 51~99 전리품). 규칙에 어긋나면 시작 중단.
- `Grade`(Common/Uncommon/Rare/Epic)는 아이콘 테두리 색, `Tier`(Cloth/Leather/Plate/Ornate)는 ID 둘째 자리와 맞춥니다.
- `Offhand` = 방패. 맨손은 행이 없습니다(무기 슬롯 비어 있음 = Unarmed).
- `WeaponType`: 무기만 값이 있고 나머지 `None`. 보너스: `BonusAttackDamage`는 무기·장갑만, `BonusMaxMp`는 투구만, 음수 불가.
- `Starter`: 1 = 가입 시 기본 장비(슬롯당 최대 1개, 기본 보조손이 있으면 기본 무기는 한손검). 마이그레이션 SQL `Server/Database/migrations/0002_2026-11-07_mc33_equip.sql`의 목록과 같아야 합니다.
- `RequiredLevel`: 장착·사용 레벨(지금 모두 1).
- **장착할 수 없는 아이템**: `Slot` `None` + `Tier` `None`(항상 함께). 장비는 `MaxStack` 1·`UseEffect` `None`. 소비 아이템은 `UseEffect`(`HealHp`/`HealMp`)와 `UseValue` > 0, 전리품은 `UseEffect` `None`·`UseValue`·`UseCooldownMs` 0. 어기면 시작 중단.
- `SellPrice`: 상점에 팔 때 1개당 골드, 0 = 팔 수 없음.
- 클라이언트 전용 열: `DisplayName`, `Icon`, `MeshM`/`MeshF`(스켈레탈 슬롯의 체형별 메시), `StaticMesh`(머리·무기·보조손), `AttachSocket`·`AttachM`/`AttachF`(붙는 본과 체형별 상대 변환), `Mask`(입었을 때 몸 마스크 파라미터), `HideHair`(1 = 헤어 숨김), `BackSocket`·`BackM`·`BackF`(무기를 등에 멜 때의 본과 변환, 비면 등에 메지 않음).
- 투구의 `HelmetHairM`과 `HelmetHairF`는 체형별 전용 헤어다. 비어 있거나 로드에 실패하면 `HideHair`를 따른다. 장갑의 `SleeveTopId`가 착용한 상의 ID이고 팔을 숨길 때만 `SleeveKeepCm`을 적용한다. 대상이 없으면 ID는 0이다.
- 장갑의 `GripOffsets`는 무기 ID인 `WeaponId`와 남녀 손 부착 보정 `OffsetM`, `OffsetF`의 배열이다. 일치하는 항목이 없으면 원래 장착 변환을 쓴다. 등과 방패에는 적용하지 않는다. 이 값들은 클라이언트 전용이다.
- [장비 설정](../UEClient/JM/Content/Python/jm_kit/items.json)의 `row_id`는 기존 행의 슬롯을 확인한 뒤 새 메시로 교체할 때 쓴다. 미지정 행은 기존 메시 경로로 찾는다. 외형 열은 `item_table_export`로 생성하고 `DT_ItemTable`을 재임포트한다. 소비 아이템은 빈 외형 열에 기본값을 채운다.

### DropTable
- 처치 때 그 몬스터의 모든 행을 **각각 독립으로** 굴립니다. `DropRate`는 만분율(1~10000 난수가 이하면 나옴), 수량은 `MinCount`~`MaxCount` 균등.
- `ItemId` 0 = 골드. 아이템 수량은 `ItemTable.MaxStack` 이하, 골드는 `EconomyTable.GoldMax` 이하. (`MonsterId`, `ItemId`) 중복 불가.
- 빈도 확인: `GameServer.exe --roll-drops <횟수>` — DataTable만 읽고 몬스터마다 굴린 결과(행별 비율·평균 수량)를 로그에 남긴 뒤 종료합니다(DB·포트를 열지 않음). 값을 바꾼 사본은 `JH_DATA_DIR`로 지정합니다.

### ShopTable
- 한 행 = 상점 하나가 파는 품목 하나. 품목을 늘릴 때는 행만 추가합니다. (`ShopId`, `ItemId`) 중복 불가.
- `BuyPrice`는 그 아이템의 `SellPrice` 이상이어야 합니다(사서 되팔아 골드가 늘지 않게).
- 구매가는 `SC_SHOP_OPEN`으로 클라이언트에 전달하고 UE는 임포트하지 않습니다.

### QuestTable
- 한 행 = 퀘스트 하나. 한 번만 할 수 있고 순서가 없습니다.

| 열 | 뜻 | 서버 로더 검사 |
|---|---|---|
| `NpcId` | 주고 완료를 받는 NPC | `NpcTable`에 있고 상점·경매 NPC가 아님 |
| `Kind` | `Kill`(처치) / `Collect`(수집 — 완료할 때 회수) | 둘 중 하나 |
| `TargetId` | `Kill` = `MonsterTable` ID, `Collect` = `ItemTable` ID | 그 테이블에 있음 |
| `Count` | 처치 수 / 제출 수 | 1 이상. `Collect`는 `MaxStack` × `InventorySlots` 이하 |
| `RecommendLevel` | 권장 레벨(안내용 — 수락을 막지 않음) | 1 ~ 최대 레벨 |
| `RewardItemId`·`RewardItemCount` | 보상 아이템(없으면 둘 다 0) | 수량 1 ~ 그 아이템의 `MaxStack` |
| `DisplayName`·`Description` | 클라이언트 표시 | 서버는 값을 읽지 않음 |

- 이 표가 가리키는 NPC가 **퀘스트 NPC**입니다(`ObjectInfo.npc_kind` = `NPC_KIND_QUEST`). `NpcTable`에 따로 열을 두지 않습니다.

### NpcTable
- `Name` = NPC 종류 ID = `Npc` 마커의 `npcTemplateId` = `ObjectInfo.template_id`. `DisplayName`은 `ObjectInfo.name`으로 전달합니다.
- `ShopId`: 0 = 상점 없음. `Auction`: 1 = 경매 관리인(경매 등록·취소·수령은 이 NPC 근처에서만). 한 NPC가 상점과 경매를 겸하면 시작 중단. 종류는 `ObjectInfo.npc_kind`로 알립니다.
- `Body`(`Male`/`Female` → `ObjectInfo.player_type`), 장착 외형 7열(0 = 없음, 아니면 그 슬롯의 ItemTable ID → `ObjectInfo.equip_items`).
- `Mesh`·`IdleAnim`(클라이언트 전용): 값이 있으면 모듈 장비 부위를 숨기고 그 메시로 대기 동작만 반복 재생합니다. UE는 표를 임포트하지 않고 외형·이름을 `ObjectInfo`로 받습니다.

### SpawnTable
- 스폰 마커는 위치·반경 + 구역 이름(`zoneName`)만 갖고, 그 구역에 무엇을 몇 마리 놓을지는 이 표가 정합니다. (`MapName`, `Zone`, `MonsterTemplateId`) 중복 불가.
- `Zone`: 마커의 `zoneName`(비어 있지 않고 `/` 없음). 구역 이름 `boss`는 던전 우두머리 스폰입니다([DESIGN_PARTY_DUNGEON.md](DESIGN_PARTY_DUNGEON.md)).
- `CountPerSpawn`: 스폰 지점 하나당 수. 한 구역에 여러 행이면 지점마다 행별 수만큼 섞어 놓습니다.
- `RespawnSec`: 0 = `MonsterTable.RespawnSec` 사용, -1 = 다시 나오지 않음(던전), 그 밖에는 그 몬스터의 `DeathRemoveDelaySec` 이상.
- 구역 이름이 없는 옛 맵 마커는 이 표를 보지 않고 마커의 `monsterTemplateId`·`maxCount`를 씁니다.

### EconomyTable
- 행 `1001` 하나. 거래·경매·드랍 열의 뜻은 [DESIGN_ITEMS_TRADE.md](DESIGN_ITEMS_TRADE.md), 파티 열은 [DESIGN_PARTY_DUNGEON.md](DESIGN_PARTY_DUNGEON.md).
- 클라이언트는 이 표를 읽지 않습니다. 클라이언트가 알아야 하는 값(경매 쪽 줄 수·간격 등)은 패킷에 실어 보냅니다.
- 자연 회복: `CombatHoldMs`(마지막으로 때리거나 맞은 뒤 전투 중인 시간), `HpRegenIntervalSec`·`HpRegenPercent`(전투 밖에서만, 최대치 %), `MpRegenPercentCombat`·`MpRegenPercentIdle`(초당 최대치 %).

### WorldTable
- `MapName` = 맵 리소스 파일 이름(중복 불가). 서버가 쓰는 레벨(`ServerConfig` `[World] MapName`) 행이 없으면 시작 중단.
- AOI: `CellSizeCm`(큰 셀 한 변 — 셀마다 쿼드트리), `QuadSplitCount`(노드가 이 수를 넘으면 4분할), `QuadMinSizeCm`(이보다 작게는 나누지 않음), `ViewRadiusCm`(R — 이 안의 캐릭터는 반드시 보임), `ViewHysteresisCm`(H — 나갈 때는 R+H를 넘어야 사라짐, 0~R).
- `ReviveDelaySec`(죽은 뒤 `CS_REVIVE`를 받기까지, `SC_DEAD.revive_delay_ms`로 전달), `ReviveHpPercent`(부활 HP = 최대 × 값 ÷ 100).
- `ChannelCapacity`: 채널 하나의 정원 = 그 채널 모든 Room 인원 합. 로그인 때 인원이 이 값 미만인 가장 낮은 채널에 배정하고, 모두 찼으면 새 채널을 만듭니다. Room별 정원은 없습니다.
- `PortalCooldownMs`(포털을 쓴 뒤 다시 쓸 수 있을 때까지), `LevelKind`(`world`/`dungeon` — 던전은 인스턴스 Room으로만 엶), `DungeonClearExitSec`(클리어 뒤 마을로 내보내기까지).
- `AiDecisionMs`(몬스터가 대상·스킬을 고르는 주기 — 추격 제한 검사는 이와 따로 방 틱마다), `AggroSwitchPct`(어그로 교체 기준 %).
- UE는 `DT_WorldTable`을 임포트하지만 개발 표시용 시야 값만 읽습니다.

### MovementTable
- 행 1001 = 플레이어 기본값. 클라이언트는 전부, 서버는 `Server`로 시작하는 열만 읽습니다. 값이 범위를 벗어나거나 행·열이 없으면 서버 시작 중단.
- 최고 이동 속도는 이 표에 두지 않고 **서버 스탯 `MoveSpeed`**(`ObjectInfo.stat.move_speed`)를 씁니다. 클라이언트 `MaxWalkSpeed`와 서버 검증이 같은 값을 봅니다.

| 열 | 읽는 쪽 | 뜻 |
|---|---|---|
| `MoveSendIntervalMs` | 클라 | 움직이는 동안 내 위치를 보내는 주기(정지 중에는 보내지 않음) |
| `MoveSendTurnDeg` | 클라 | 속도 방향이 마지막 송신 때보다 이 각도를 넘게 바뀌면 주기를 기다리지 않고 바로 송신. 0 = 끔 |
| `RemoteSnapDistCm` | 클라 | 원격 캐릭터가 이보다 멀면 보간 없이 순간이동 |
| `RemoteExtrapolateMaxMs` | 클라 | 원격 **플레이어**를 마지막 패킷 이후 속도로 앞질러 보내는 최대 시간(몬스터는 상한 없음 — 서버가 방향이 바뀔 때만 보냄) |
| `RemoteCatchUpSpeedMul` | 클라 | 원격 캐릭터가 뒤처진 위치를 따라잡는 화면 속도 상한 = 이동 스탯 × 배율. 0 = 상한 없음 |
| `ServerSpeedTolerance` | 서버 | 허용 속도 배율(MoveSpeed × 배율) |
| `ServerMoveBudgetMs` | 서버 | 이동 거리 예산(토큰 버킷)을 몇 ms 분량까지 모으는가. 지연으로 몰려 온 패킷을 흡수 |
| `ServerMoveSlackCm` | 서버 | 예산과 별도로 항상 인정하는 여유 거리(공격 이동 잠금 중에는 0) |
| `ServerMoveLockSlackCm` | 서버 | 공격 이동 잠금(`SkillTable.MoveLockMs`) 동안 받는 이동 거리 합계의 상한. 시전 순간 서버가 아는 위치가 마지막 이동 패킷이라 두는 여유. 넘으면 속도 거부와 같이 보정 |
| `ServerMinMoveIntervalMs` | 서버·클라 | 이보다 잦은 이동 패킷은 서버가 처리하지 않음. 클라이언트는 이 간격 안의 전송을 미룸 |
| `ServerNavToleranceCm` | 서버 | 목표가 내비메시 경계 밖으로 이만큼(수평)까지는 허용. 내비메시는 벽에서 34cm 안쪽까지 깔리므로 68cm + 벽 두께보다 작아야 벽을 뚫지 못함 |
| `ServerStandUpCm` | 서버 | 서기 높이: 플레이어 z(캡슐 중심) = 내비메시 바닥 + 이 값(`BP_Player` 캡슐 반높이). 봇 `BotMovement.cpp`의 같은 상수는 표를 읽지 않으므로 바꾸면 함께 |
| `ServerHeightToleranceCm` | 서버 | 통과한 이동의 z가 서기 높이에서 이만큼 넘게 어긋나면 서버가 조용히 바로잡음. 300 미만이어야 함(다음 이동의 시작 폴리곤 세로 탐색 범위) |
| `ServerWeaponSwapLockMs` | 서버 | 무기 슬롯이 바뀌면(착용·해제 모두) 이 시간 동안 공용 행동 잠금 — 스왑으로 쿨타임 우회 방지 |
| `ServerEquipMinIntervalMs` | 서버 | 같은 캐릭터의 장착 요청 최소 간격(슬롯 구분 없음) |
| `ServerAimMinIntervalMs` | 서버·클라 | 스킬 조준 **켜기** 요청 최소 간격(끄기는 제한 없음). 클라는 이보다 잦은 켜기를 보내지 않음 |
| `AutoWalkTimeoutMs`·`AutoWalkStuckMs` | 클라 | 커서 모드 우클릭 자동 걷기의 시간 상한 / 거의 못 움직이면 멈추는 시간 |
| `PickMaxDistCm`·`PickScreenRadiusPx` | 클라 | 커서 모드 우클릭으로 고를 수 있는 대상의 최대 거리 / 커서와 대상(화면 투영한 몸 가운데)의 화면 거리(1080 기준, 비례 보정) |

### BodyTable (UE 전용)
- `Name` = PlayerType(1 MALE, 2 FEMALE). `Leader`(보이는 몸, 애니메이션 재생), `Eyes`·`Teeth`·`Hair`(Leader Pose로 따라가는 부위), `BodyMaterial`(몸 섹션 마스크 머티리얼), `AnimClass`(Leader의 AnimBP), `HitMontage`·`DeathMontage`(무기와 상관없는 공용, 비면 재생 안 함).
- `jm_kit.item_table.export`가 생성하므로 손으로 고치지 않습니다.

### WeaponTypeTable (UE 전용)
- `Name` = `EWeaponType` 값(= SkillTable ID 첫째 자리, 맨손도 행이 있음). `WeaponType` enum 이름이 `Name`과 어긋나면 로더가 경고하고 그 행을 쓰지 않습니다.
- `AnimLayer`: `ALI_Weapon`을 구현한 레이어 AnimBP(비면 연결 안 함).
- `SheatheDelaySec`(마지막 공격·조준 해제 뒤 넣기까지, 0 = 항상 손에 듦), `SheatheMontage`(넣기 동작, 상체 슬롯), `SheatheSwapSec`(넣기 동작 중 무기를 등 소켓으로 옮기는 시각).
- 무기 종류마다 달라지는 연출 값은 이 표에 열을 더합니다. 아이템별로 달라야 하면 그때 ItemTable에 덮어쓰기 열을 더합니다.
