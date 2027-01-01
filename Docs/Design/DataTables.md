# 데이터 테이블

서버와 UE 클라이언트가 함께 읽는 `Common/DataTable/*.csv`의 공통 규약과 표마다 열의 뜻을 다룹니다.

서버가 표를 읽고 검사하는 규칙은 [Server/AGENTS.md](../../Server/AGENTS.md#설정데이터-테이블), UE가 표를 임포트하고 조회하는 규칙은 [UEClient/JM/AGENTS.md](../../UEClient/JM/AGENTS.md)에 있습니다. 표의 값으로 정한 게임 규칙은 기능별 기획 문서에 있습니다.

`Common/DataTable`은 서버와 UE 클라이언트가 함께 읽는 데이터 테이블의 단일 진실 공급원입니다. 수치의 원본은 CSV이고, 이 문서에 적은 값은 뜻을 설명하려고 든 지금 값입니다. 둘이 다르면 CSV가 맞습니다.

열 목록은 CSV 머리를 보고, 이 문서에는 이름만으로 뜻이 분명하지 않은 열과 지켜야 하는 규칙만 둡니다.

## 공통 규약

### 원본과 읽는 쪽

- 서버와 UE는 필요한 표만 같은 CSV에서 읽습니다. 표마다 읽는 쪽은 [테이블 목록](#테이블-목록)에 있습니다.
- 수치의 권위는 서버입니다. 클라이언트 DataTable은 연출·UI·애셋 참조에만 씁니다.
- 서버는 애셋 참조 열을 읽지 않습니다. 클라이언트 전용 열은 같은 표에 두고 보통 표 뒤쪽에 놓습니다.
- 수치 변경은 서버를 다시 시작해야 반영됩니다(핫 리로드 없음).

### 편집

- CSV를 고친 뒤 UE가 임포트하는 표를 다시 임포트하는 규칙은 [UEClient/JM/AGENTS.md](../../UEClient/JM/AGENTS.md#데이터-표)에 있습니다.
- 에디터에서 `DT_*`를 고쳐 CSV로 내보내는 경로는 쓰지 않습니다. 이유는 [UEClient/JM/AGENTS.md](../../UEClient/JM/AGENTS.md#데이터-표)에 있습니다.
- 한 표는 한 번에 한 곳에서만 편집합니다. CSV와 DataTable을 양쪽에서 고치면 합칠 수단이 없습니다.
- `SpawnTable`처럼 UE가 임포트하지 않는 표의 원본은 CSV이고 에디터에서 직접 편집하지 않습니다.
- 수치 원본이 `Tools/Balance/balance.py`인 표·열은 그 스크립트를 고친 뒤 `python -I Tools/Balance/balance.py --write`로 CSV에 씁니다. 바뀔 줄만 보려면 `--diff`를 씁니다. `--diff`도 CSV는 두고 미리보기 파일은 다시 씁니다.
- `balance.py`가 맡은 표·열은 CSV를 직접 고치지 않습니다. 손으로 고치면 다음 `--write` 때 덮어써집니다. 수치의 근거는 [Balance.md](Balance.md)에 둡니다.
  - `DropTable`·`ShopTable`·`QuestTable`·`MonsterSkillTable`·`MonsterPhaseTable`은 `--write`가 표 전체를 다시 씁니다. 행은 스크립트에서 고칩니다(몬스터 스킬은 `MONSTER_SKILL_ROWS`, 단계는 `MONSTER_PHASE_ROWS`).
- 표마다 어느 열을 어디서 고치는지는 아래 [테이블 목록](#테이블-목록)의 수치 원본 칸에 있습니다.
- `Common/DataTable/<Table>.xlsx`는 편집용 선택 파일이며 지금은 없습니다. 만들면 CSV와 함께 맞춰 둡니다.

### 형식

- `<Table>.csv`가 서버와 UE가 읽는 기준 파일입니다. UTF-8, 쉼표 구분이고 첫 행이 헤더입니다.
- 문구 열을 포함해 값에 쉼표를 쓰지 않습니다. UE 구조체 값 열만 따옴표로 감싸 씁니다.
- 열 이름은 PascalCase이고 Row 구조체 프로퍼티와 1:1입니다. 단위는 접미사로 씁니다(`Sec`, `Ms`, `Cm`, `Deg`, `Pct`, `Px`). 두 단위를 합친 단위는 이어 붙입니다(`AccelCmSec2`는 cm/s², `RotationRateYawDegSec`는 °/s). 이미 있는 `Percent` 열(`HpRegenPercent` 등)은 이름을 바꾸지 않고, 새 백분율 열에는 `Pct`를 씁니다.
- 값 표기: enum은 UENUM 항목 이름 문자열, 숫자 칸은 비우지 않고 `0`, 켜고 끄는 값은 정수 `0`/`1`로 씁니다.
- 애셋 참조는 전체 소프트 경로 문자열로 적습니다. C++ Row에서는 `TSoftObjectPtr`/`TSoftClassPtr`로 받습니다.
- CSV enum 값이 `Enum.proto`의 enum과 겹치면 항목 이름과 번호를 같게 둡니다. 예: `ItemTable.Slot`과 `EquipPart`.

### ID

- 첫 열 `Name`은 정수 ID입니다. ID 공간은 표마다 따로이고 `1001`부터 씁니다.
- 종류 구분이 필요하면 앞자리로 나눕니다. `SkillTable`·`ItemTable`은 첫째 자리가 종류를 뜻하는 4자리입니다.
- 예외
  - `QuestTable`은 1부터입니다. 바꾸면 안 되는 이유는 [아래 절](#questtable)에 있습니다.
  - `MonsterSkillTable`·`MonsterPhaseTable`은 1부터 매기는 행 번호입니다.
  - `BodyTable`·`WeaponTypeTable`은 enum 값입니다.
  - `UIStyleTable`은 이름 문자열입니다.
- ID 간 참조는 다른 테이블의 정수 ID로 쓰고 `0`은 없음입니다.

### 새 표를 더할 때

- 새 표는 `Common/DataTable/<이름>Table.csv`로 만들고 CSV 규약을 따릅니다.
- 서버가 읽는 표면 로더와 검사를 [Server/AGENTS.md](../../Server/AGENTS.md#설정데이터-테이블)의 규칙대로 넣습니다.
- UE가 읽는 표면 [UEClient/JM/AGENTS.md](../../UEClient/JM/AGENTS.md#데이터-표)의 DataTable 추가 순서를 따릅니다.
- 새 표를 만들면 아래 "테이블 목록"에 행을 넣고, 뜻이 분명하지 않은 열이 있으면 표별 절을 씁니다.

## 테이블 목록

수치 원본은 값을 고치는 곳입니다.

| 표 | 읽는 쪽 | 수치 원본 | 용도 |
|---|---|---|---|
| [`AccountTable`](#accounttable) | 서버·UE | CSV | 계정 입력 규칙·로그인 실패 잠금(한 행) |
| [`PlayerStatTable`](#playerstattable) | 서버·UE | `balance.py`(`AttackSpeed`·`MoveSpeed`는 CSV) | 레벨별 기본 스탯(체형 공용) |
| [`ItemTable`](#itemtable) | 서버·UE | `balance.py`(외형 열 말고 전부, `DisplayName` 포함) + `item_table_export`(외형 열, 이미 있는 `Icon`은 그대로 둠) | 장비·소비·전리품 |
| [`SkillTable`](#skilltable) | 서버·UE | `balance.py`(`SKILL_SHAPE`에 있는 열은 외형 열이라도 덮고, `SKILL_ASSET_FILL`에만 있는 열은 빈 칸만 채움) + 몽타주(시각 열) | 플레이어·몬스터 스킬 |
| [`MonsterTable`](#monstertable) | 서버·UE | `balance.py`(`Level`·`Exp`·`MaxHp`·`AttackDamage`·`AttackSpeed`·`HitStunMs`·`CallRadiusCm`·`KeepRangeCm`), 나머지는 CSV | 몬스터 종류별 스탯·행동·외형 |
| [`MonsterSkillTable`](#monsterskilltable) | 서버(UE는 서버 없는 패턴 미리보기에만) | `balance.py` | 몬스터가 기본 공격 말고 언제 어떤 스킬을 쓰는지(단계·거리·가중치·쿨타임·조준). 열은 [아래 절](#monsterskilltable) |
| [`MonsterPhaseTable`](#monsterphasetable) | 서버·UE(게임은 알림 문구만, 패턴 미리보기는 단계 행) | `balance.py` | 보스 단계 전환. 열은 [아래 절](#monsterphasetable) |
| [`DropTable`](#droptable) | 서버 | `balance.py` | 몬스터별 드랍 |
| [`ShopTable`](#shoptable) | 서버 | `balance.py` | 상점 판매 품목·구매가 |
| [`QuestTable`](#questtable) | 서버·UE | `balance.py` | 퀘스트 |
| [`SpawnTable`](#spawntable) | 서버(에디터의 마커 미리보기도 CSV를 직접 읽음) | CSV | 맵·구역별 스폰 |
| [`NpcTable`](#npctable) | 서버·UE(UE는 외형 열 `Mesh`·`IdleAnim`과 시야 밖 퀘스트 안내의 `DisplayName`만) | CSV | NPC 종류 |
| [`EconomyTable`](#economytable) | 서버 | CSV | 인벤토리·드랍·거래·경매·상점·파티·회복 규칙(한 행) |
| [`WorldTable`](#worldtable) | 서버(UE는 개발 표시용만) | CSV | 맵별 시야(AOI)·부활·채널·포털·던전·몬스터 판단 주기 |
| [`MovementTable`](#movementtable) | 서버·UE | CSV | 이동·카메라·이동 검증(한 행) |
| [`BodyTable`](#bodytable) | UE | 생성(jm_kit `item_table_export`) | 체형별 기준 캐릭터 구성 |
| [`WeaponTypeTable`](#weapontypetable) | UE | CSV | 무기 종류별 연출 |
| [`UIStyleTable`](#uistyletable) | UE | CSV | UI 글꼴·스타일 토큰 |

## AccountTable

- `AccountTable`은 `Name` 1001 한 행입니다.
- 서버 상한은 `IdMaxLen` 19 이하, `PwMaxLen` 49 이하입니다. 캐릭터 이름 버퍼가 20자, 비밀번호 바인딩 버퍼가 50자이기 때문입니다.
- UE는 `AccountTable`을 입력칸 글자 수와 가입 전 검사에만 씁니다. 잠금 열 `LoginFailLimit`·`LoginLockSec`은 서버만 씁니다.

## PlayerStatTable

- 한 행이 한 레벨입니다. `Level`이 서버 조회 키이고 1부터 빠짐없이 이어져야 하며 중복되면 시작을 중단합니다.
- 체형(MALE/FEMALE)은 외형만 다르고 스탯은 같습니다.
- `ExpToNext` 0은 최대 레벨입니다. 마지막 레벨 행만 0이고 나머지는 0보다 커야 합니다.

## ItemTable

### ID

- itemId는 4자리 `[슬롯][티어][일련번호 01~99]`입니다. 슬롯은 Head 1·Top 2·Bottom 3·Gloves 4·Boots 5·Weapon 6·Offhand 7이고 `EquipPart` 번호와 같습니다.
- 티어 자리는 Cloth 1·Leather 2·Plate 3·Ornate 4입니다. 무기 일련번호는 01 한손검, 02 활, 03 양손검으로 맞춥니다.
- 장착할 수 없는 아이템은 `80xx`입니다. 첫째 자리 8과 둘째 자리 0은 로더가 검사해 어긋나면 시작을 중단합니다.
  - 01~49는 소비, 51~99는 전리품으로 나누며 이 구분은 로더가 검사하지 않습니다.

### 종류와 슬롯

- `Grade`(Common/Uncommon/Rare/Epic)는 아이콘 테두리 색이고, `Tier`(Cloth/Leather/Plate/Ornate)는 ID 둘째 자리와 맞춥니다.
- `Offhand`는 방패입니다. 맨손은 행이 없고, 맨손의 규칙은 [CharacterEquipment.md](CharacterEquipment.md#장비-슬롯)에 있습니다.
- `WeaponType`은 무기만 값이 있고 나머지는 `None`입니다.
- 장비는 `MaxStack` 1·`UseEffect` `None`이어야 합니다. 어기면 서버가 시작하지 않습니다.
- 장착할 수 없는 아이템은 `Slot` `None`과 `Tier` `None`을 항상 함께 쓰고, ID는 8로 시작하며 `WeaponType` `None`·보너스 0·`Starter` 0입니다. 어기면 서버가 시작하지 않습니다.
- 소비 아이템은 `UseEffect`(`HealHp`/`HealMp`)와 0보다 큰 `UseValue`를 가지고, 전리품은 `UseEffect` `None`·`UseValue` 0·`UseCooldownMs` 0입니다. 어기면 시작을 중단합니다.

### 보너스와 기본 장비

- 보너스는 음수를 쓸 수 없습니다. `BonusAttackDamage`는 무기와 장갑만, `BonusMaxMp`는 투구만 가지며 무기는 `BonusAttackDamage`만 가집니다.
- `Starter` 1은 가입 때 주는 기본 장비입니다. 슬롯당 최대 1개이고, 기본 보조손이 있으면 기본 무기는 한손검이어야 합니다.

### 사용과 판매

- `RequiredLevel`(1 이상, 서버·클라이언트)은 장착에, 소비 아이템이면 사용에 필요한 레벨입니다. 지금 값은 [Balance.md](Balance.md#장비)에 있습니다.
  - 티어 제한은 높은 티어에 높은 값을 주는 것으로 표현합니다.
- `MaxStack`(1~9999, 서버·클라이언트)은 한 칸에 겹치는 최대 수량이고 장비는 1입니다.
- `UseEffect`(서버·클라이언트)는 `None`·`HealHp`·`HealMp` 중 하나이고 장비는 `None`입니다.
- `UseValue`(0 이상, 서버·클라이언트)는 `HealHp`·`HealMp`의 회복량이고 그 효과에서는 0보다 커야 합니다. `UseEffect`가 `None`이면 0입니다.
- `UseCooldownMs`(0~600000, 서버·클라이언트)는 같은 아이템 종류의 재사용 시간입니다.
- `SellPrice`(0~`GoldMax`)는 상점에 팔 때 1개당 받는 골드이고 0이면 팔 수 없습니다. 클라이언트는 표시에만 쓰고 금액은 서버가 계산합니다.

### 이름과 외형 열

- `DisplayName`은 화면 이름이고 서버도 경매 이름 검색에 읽습니다.
- 클라이언트 전용 외형 열
  - `Icon`
  - `MeshM`/`MeshF`: 스켈레탈 슬롯의 체형별 메시
  - `StaticMesh`: 머리·무기·보조손
  - `AttachSocket`·`AttachM`/`AttachF`: 붙는 본과 체형별 상대 변환
  - `Mask`: 입었을 때 몸 마스크 파라미터
  - `HideHair`: 1 = 헤어 숨김
  - `BackSocket`·`BackM`·`BackF`: 무기를 등에 멜 때의 본과 변환. 비면 등에 메지 않습니다.
- 투구의 `HelmetHairM`·`HelmetHairF`는 체형별 전용 헤어입니다. 비었거나 로드에 실패하면 `HideHair`를 따릅니다.
- 장갑의 `SleeveTopId`는 함께 입을 상의 ID이고, 그 상의를 입어 팔을 숨길 때만 `SleeveKeepCm`을 적용합니다. 대상 상의가 없으면 `SleeveTopId`는 0입니다.
- 장갑의 `GripOffsets`는 무기 ID `WeaponId`와 남녀 손 부착 보정 `OffsetM`·`OffsetF`의 배열입니다. 일치하는 항목이 없으면 원래 장착 변환을 쓰고, 등과 방패에는 적용하지 않습니다. 클라이언트 전용입니다.

## SkillTable

`SkillTable`은 스킬의 모양·크기·피해·투사체·경고 시간을 담습니다. 서버는 판정 열을, UE는 외형 열까지 읽습니다.

### ID와 슬롯

- `SkillTable` ID는 4자리이고 첫째 자리가 무기 종류입니다(맨손 1, 한손검 2, 활 3, 양손검 4, 몬스터 9). 1~4는 `WeaponTypeTable.Name`과 같고, `WeaponType` 열과 어긋나면 시작을 중단합니다.
- `Slot`: 0 = 기본 공격, 1~5 = 숫자키 칸.
- 플레이어 스킬의 서버 조회 키는 (`WeaponType`, `Slot`)이고 중복할 수 없습니다.
- 플레이어의 시전 요청에는 스킬 슬롯을 보내고, 서버가 현재 장착한 무기 종류와 슬롯으로 `SkillTable`에서 사용할 스킬을 결정합니다.
- 맨손 기본 공격(`Unarmed`, 슬롯 0) 행은 반드시 있어야 합니다. 무기가 없는 플레이어도 기본 공격을 하기 때문입니다.
- 기본 공격(`Slot` 0)은 `CooldownMs`가 0입니다. 기본 공격만 동작 시간·판정 시각·`MoveLockMs`를 `AttackSpeed`(`PlayerStatTable`·`MonsterTable`)로 나눕니다.
- `Monster` 스킬은 슬롯 색인에 넣지 않습니다. 기본 공격은 `MonsterTable.SkillId`로 찾고 `Slot` 0, 패턴 스킬은 `MonsterSkillTable`로 찾고 `Slot` 1입니다.
- 몬스터 패턴 스킬은 `Slot` 1로 둡니다. `Slot` 0은 동작 시간이 `AttackSpeed`로 나뉘어 `AttackSpeed` 0.5인 보스에서 두 배로 늘어납니다.

### 판정

- `TargetingType`(`Targeted`/`NonTargeted`)은 `HitShape`(판정 모양)와 별개 축입니다.
- `HitShape` 값은 `Sector`·`Line`·`Projectile`·`Zone`·`Pierce`와 몬스터 전용 `Circle`·`Dash`입니다.
- `Pierce`(느린 관통 투사체)는 `NonTargeted`여야 하고 `Range`·`Width`·`ProjSpeed`가 0보다 커야 합니다.
- `CastRange`: Targeted는 대상까지, Zone은 놓을 지점까지의 최대 거리입니다.
- `DurationMs`/`TickMs`(Zone): 지속 시간 / 한 대상에게 피해를 주는 최소 간격입니다. 장판이 끝나기 전까지, 처음 걸린 대상에게는 바로 피해를 주고 그 뒤로는 나갔다 들어와도 `TickMs`가 지나야 다시 줍니다.
- `AttackScale`: 피해 공식에서 공격력을 반영하는 %입니다. 공식은 [Combat.md](Combat.md#피해)에 있습니다.
- `MaxTargets`는 관통 투사체(`Pierce`)가 맞힐 수 있는 수이고 0은 제한 없음입니다.
  - 0이 아니면 `Pierce`여야 하고, 진행 방향에서 앞의 대상부터 이만큼 맞히면 멈춥니다. 1이면 먼저 맞은 한 명에서 멈춥니다.
- `ProjStartFwdCm`: 관통 투사체 출발점은 시전자 중심에서 앞으로 이만큼입니다. 서버와 클라이언트가 함께 읽으므로 판정과 연출이 같은 자리에서 시작합니다.
- `TelegraphMs`가 0보다 크면 시전 순간 경고를 보내고 그 시간 뒤에 판정합니다. `HitShape`가 `Circle`·`Dash`인 행에만 쓰고 그 행에서는 반드시 0보다 커야 합니다.
  - `HitDelayMs`에 맡기지 않는 것은 `ExportSkillTiming.bat`이 `Montage`가 있는 행의 `HitDelayMs`를 몽타주 값으로 덮어쓰기 때문입니다.
  - 몬스터 경고 패턴의 규칙은 [MonsterAI.md](MonsterAI.md#보스와-패턴-몬스터)에 있습니다.

### 조준과 이동 잠금

- `AimMoveSpeedMul`은 조준 중 이동 속도 배율이고 0 초과 1 이하입니다.
- `AimMaxMs`는 조준을 유지할 수 있는 최대 시간이고 0이면 조준 없는 스킬입니다. 기본 공격은 반드시 0입니다.
- `MoveLockMs`는 시전부터 이동과 몸 방향을 잠그는 시간이고 휘두르기가 끝나는 시각입니다. 0 이상 `AnimMs` 이하이며 0이면 잠그지 않습니다.

### 시각 열과 클라이언트 전용 열

- `Montage`가 있는 행의 `AnimMs`(몽타주 1회 길이)·`HitDelayMs`(Skill Hit 노티파이 시각)·`MoveLockMs`(Swing End 노티파이 시각)는 `Common/DataTable/ExportSkillTiming.bat`이 몽타주에서 뽑아 덮어씁니다. 노티파이가 없으면 기존 값을 유지합니다. 실행 절차는 [UEClient/JM/AGENTS.md](../../UEClient/JM/AGENTS.md#애니메이션)에 있습니다.
- `Montage`가 빈 행은 시각 열을 직접 관리합니다. 지금은 모든 행에 `Montage`가 있습니다.
- 클라이언트 전용 열: `Fx`·`FxBaseRadius`·`HitFx`·`Montage`·`Icon`·`ProjMesh`·`ProjMeshScale`·`ProjStartScale`·`ProjGrowMs`. 서버 로더는 읽지 않습니다.
- `FxBaseRadius`: 배율 1에서 이펙트가 퍼지는 반지름(cm)입니다. 클라이언트가 `Radius` ÷ `FxBaseRadius`로 키워 이펙트 끝을 판정 범위에 맞추고, 0이면 키우지 않습니다. 이펙트를 바꾸면 이 값도 새 이펙트에서 재서 고칩니다.

## MonsterTable

`MonsterTable`은 몬스터의 스탯·몸 크기와 AI 성향 수치를 담습니다. 서버와 UE가 함께 읽습니다.

### 종류와 전투 수치

- `Name` = 몬스터 종류 ID = `ObjectInfo.template_id`입니다. 스폰에서 이 ID를 어디서 읽는지는 [SpawnTable](#spawntable)에 있습니다. 1001 미만이면 시작을 중단합니다.
- `DisplayName`: 화면 이름입니다. 서버는 읽지 않고 이름표와 마커 미리보기가 쓰며, 퀘스트 문구도 이 이름을 그대로 씁니다.
- `Level`: 이름표 표시용이며 서버 판정에 쓰지 않습니다.
- `SkillId`: 기본 공격 스킬(`WeaponType` `Monster`, `Slot` 0).
- `AttackDamage`는 몬스터의 고정 공격력입니다. 피해 공식은 [Combat.md](Combat.md#피해), 몬스터 세기를 이 값 하나로 조절하는 방식은 [Balance.md](Balance.md#몬스터)에 있습니다.
- `DeathRemoveDelaySec`은 시체를 남기는 시간이고 `RespawnSec` 이하이며 사망 연출 길이에 맞춥니다.
- `HitStunMs`는 몬스터가 맞은 뒤 공격하지 못하는 시간이고 피격 모션 길이에 맞춥니다. 플레이어에는 피격 경직이 없습니다([Combat.md](Combat.md#피해)).

### 행동 수치

- `WanderRadiusCm`: 배회 반경입니다. 대기 중 홈(실제 스폰된 자리)에서 이 반경 안을 배회합니다.
- `AggroRangeCm`: 인식 범위이고 0은 비선공입니다. 맞았을 때 쫓는 규칙은 [MonsterAI.md](MonsterAI.md#대상-잡기와-어그로)에 있습니다.
- `LeashRangeCm`은 홈 기준 추격 제한이고 0보다 크며 `WanderRadiusCm` 이상입니다. 넘으면 추격을 포기하고 홈으로 돌아갑니다.
  - 배회 반경보다 좁으면 배회만으로 복귀에 걸립니다.
- `ReturnMode`: 0 = 걸어서 복귀하며 피해를 받고 HP 유지, 1 = 복귀 중 피해 무시 + 홈 도착 시 HP 전량 회복.
- `CallRadiusCm`은 무리 호출 반경이고 0이면 호출하지 않습니다.
- `KeepRangeCm`은 0이면 근접형이고 0보다 크면 대상이 이보다 가까울 때 물러납니다. 물러난 뒤 공격할 수 있게 기본 공격 사거리보다 짧아야 합니다.
- 무리 호출과 원거리 후퇴의 동작은 [MonsterAI.md](MonsterAI.md#무리-호출)에 있습니다.

### 크기

- `Scale`: 크기 배율(0.3~3)입니다. 클라이언트가 액터 전체(캡슐·메시·HP 막대 위치)에 곱합니다.
- `BodyRadiusCm`은 몸 반경이고 서버가 이 몬스터를 맞히는 판정에 더합니다. 몬스터 외형의 몸통 크기에 맞춰 종류마다 정합니다.
  - 플레이어는 0이고 중심점으로 판정합니다.

### 클라이언트 전용 외형 열

- `Mesh`
- `AnimClass`: 애님 블루프린트 클래스 경로(`..._C`)
- `Locomotion`: 1D 블렌드스페이스이고 축은 크기 1 기준 자연 속도입니다.
- `HitMontage`·`DeathMontage`: 사망 몽타주는 Auto Blend Out을 끕니다.
- `WeaponMesh`: 메시 소켓 `WeaponSocket`에 붙입니다.

## MonsterSkillTable

`MonsterSkillTable`은 어느 몬스터가 어느 단계에서 어떤 거리·가중치·쿨타임으로 어디를 노려 몇 번 쓰는지를 담습니다. 서버가 읽고 UE는 서버 없는 미리보기에만 읽습니다. 몬스터가 스킬을 고르는 규칙은 [MonsterAI.md](MonsterAI.md#스킬-선택)에 있습니다.

- `Phase` 0은 모든 단계입니다.
- `Weight`는 쓸 수 있는 행 가운데 고를 확률의 비율입니다.
- `MinRangeCm`·`MaxRangeCm`은 대상까지의 수평 거리입니다.
- 몬스터 패턴 스킬의 쿨타임은 `MonsterSkillTable.CooldownMs`에 두고 `SkillTable.CooldownMs`는 0으로 둡니다. 스킬 쪽에 쿨타임이 있으면 반복·단계 진입 시전이 거부됩니다.
  - 로더는 `Circle`·`Dash` 행만 0을 강제합니다.
- `Aim`은 다음 셋입니다. `TargetCount`는 `Spread`에서만 1보다 클 수 있습니다.
  - `Target`: 대상 발밑·대상 방향
  - `Self`: 시전자 중심
  - `Spread`: 대상과 시야 안의 대상 가능 플레이어를 가까운 순으로 최대 `TargetCount`명. 모자라면 대상 주변 지점으로 채웁니다.
- `Repeat`는 같은 스킬을 대상을 다시 겨눠 연속으로 쓰는 횟수이고 `RepeatGapMs`는 앞 시전의 행동 잠금이 끝난 뒤 기다리는 시간입니다. 반복이면 `RepeatGapMs`가 0보다 커야 합니다.

## MonsterPhaseTable

`MonsterPhaseTable`은 단계 전환 조건·진입 스킬·알림 문구를 담습니다. 서버는 조건과 스킬을, UE는 `NoticeText`를 읽습니다.

- `Trigger`는 `Start`(1단계)와 `HpBelowPct`(HP가 `TriggerValue`% 아래로 처음 내려갈 때 한 번)입니다.
- 단계는 1부터 빠짐없이 두고 `HpBelowPct` 값은 단계가 오를수록 작아야 합니다.
- `EnterSkillId`는 단계에 들어간 뒤 다음 판단 때 거리·쿨타임과 상관없이 가장 먼저 쓰는 스킬이고 0이면 없습니다.
- `NoticeText`는 화면 알림 문구이고 비우면 알림이 없습니다.
- `MonsterPhaseTable`에 행이 없는 몬스터는 계속 1단계입니다.
- `MonsterPhaseTable`에 행이 있는 몬스터가 보스이고, 보스는 복귀해 HP가 가득 차면 패턴 쿨타임과 단계를 처음으로 되돌립니다. 그래서 단계가 하나뿐인 보스도 `Start` 한 행을 둡니다. 빠지면 일반 몬스터처럼 쿨타임이 복귀 뒤에도 이어집니다.

## DropTable

- `DropTable`(서버 전용)의 한 행은 몬스터 한 종류가 떨어뜨릴 수 있는 것 하나입니다. UE에는 임포트하지 않습니다.
- 처치 때 행을 굴려 드랍을 만드는 규칙은 [ItemsTrade.md](ItemsTrade.md#드랍)에 있습니다.
- `MonsterId`는 `MonsterTable` ID이고 없는 ID면 서버가 시작하지 않습니다.
- `ItemId`는 `ItemTable` ID이고 0이면 골드입니다.
- `DropRate`는 0~10000의 만분율이고 10000이 100%입니다.
- 수량은 `MinCount`~`MaxCount`에서 고르게 뽑습니다.
- `MinCount`·`MaxCount`는 1 이상이고 Min ≤ Max입니다. 아이템이면 `ItemTable.MaxStack` 이하(장비는 1·1), 골드면 금액 범위이고 `EconomyTable.GoldMax` 이하입니다.
- (`MonsterId`, `ItemId`)는 중복할 수 없고, 중복되면 서버가 시작하지 않습니다.
- 여러 몬스터가 같은 드랍 묶음을 쓰면 `balance.py`가 그 몬스터의 행을 복사해 만듭니다. 그룹 열은 두지 않습니다.

## ShopTable

- `ShopTable`은 서버 전용이고 한 행 = 상점 하나가 파는 품목 하나(`ShopId`, `ItemId`, `BuyPrice`)입니다. 품목은 `balance.py`의 상점 행 부분에서 늘립니다.
- (`ShopId`, `ItemId`)가 중복되거나 `ItemId`가 `ItemTable`에 없으면 서버가 시작하지 않습니다.
- `BuyPrice`는 그 아이템의 `ItemTable.SellPrice` 이상이어야 합니다. 낮으면 사서 되팔아 골드가 늘어나므로 어기면 서버가 시작하지 않습니다.
- 구매가는 `SC_SHOP_OPEN`으로 클라이언트에 보내고 UE는 `ShopTable`을 임포트하지 않습니다.

## QuestTable

- 값은 `Tools/Balance/balance.py`의 `QUESTS`에서 고칩니다.
- ID는 1부터입니다. ID는 진행 저장 키라 바꾸지 않습니다. 바꾸면 저장된 진행이 다른 퀘스트에 붙습니다.
- 한 행은 퀘스트 하나입니다. 반복·순서·수락 규칙은 [Balance.md](Balance.md#퀘스트)에 있습니다.
- `NpcId`는 퀘스트를 주고 완료를 받는 NPC입니다. `NpcTable`에 있어야 하고 상점·경매 NPC가 아니어야 합니다.
- `QuestTable`이 가리키는 NPC가 퀘스트 NPC입니다(`ObjectInfo.npc_kind` = `NPC_KIND_QUEST`). `NpcTable`에는 따로 열을 두지 않습니다.
- `Kind`는 `Kill`(처치) 또는 `Collect`(수집)입니다. 수집품은 완료할 때 회수합니다.
- `TargetId`는 `Kill`이면 `MonsterTable` ID, `Collect`면 `ItemTable` ID이고 그 테이블에 있어야 합니다.
- `Count`는 처치 수 또는 제출 수이고 1 이상입니다. `Collect`는 `MaxStack` × `InventorySlots` 이하여야 합니다. 넘으면 인벤토리에 담을 수 없어 끝낼 수 없는 퀘스트가 됩니다.
- `RecommendLevel`은 안내용 권장 레벨이고 1부터 최대 레벨까지 씁니다.
- `RewardItemId`·`RewardItemCount`는 보상 아이템입니다. 없으면 둘 다 0이고, 있으면 수량은 1부터 그 아이템의 `MaxStack`까지입니다.
- `DisplayName`·`Description`은 클라이언트 표시용입니다. 서버는 `DisplayName`이 비어 있지 않은지만 검사하고 `Description`은 읽지 않습니다.
- `Description`에도 쉼표를 쓰지 않습니다.

## SpawnTable

- 스폰 마커에 구역 이름 `zoneName`이 있으면 몬스터 종류·수·리스폰은 `SpawnTable.csv`가 원본이고, 마커는 위치·반경만 정합니다.
- 마커의 `zoneName`이 비어 있으면 표를 보지 않고 마커에 적힌 종류(`monsterTemplateId`)와 수를 씁니다.
- 마커의 구역 이름이 `SpawnTable`에 없으면 그 구역은 스폰하지 않습니다.
- (`MapName`, `Zone`, `MonsterTemplateId`)는 중복할 수 없습니다.
- `Zone`은 마커의 `zoneName`이고 비어 있지 않으며 `/`를 쓰지 않습니다.
- 구역 이름 `boss`는 던전 우두머리 스폰입니다. 이 구역으로 정하는 클리어 규칙은 [PartyDungeon.md](PartyDungeon.md#던전-안)에 있습니다.
- `CountPerSpawn`: 스폰 지점 하나당 수입니다. 한 구역에 여러 행이면 지점마다 행별 수만큼 섞어 놓습니다.
- `RespawnSec`: 0은 `MonsterTable.RespawnSec` 사용, -1은 다시 나오지 않음, 그 밖에는 그 몬스터의 `DeathRemoveDelaySec` 이상이어야 합니다.
- 던전 몬스터는 `RespawnSec`을 -1로 둡니다.

## NpcTable

`NpcTable`의 한 행은 NPC 종류 하나입니다. `Name`부터 장착 외형 7열까지는 서버가 읽고, `Mesh`·`IdleAnim`은 클라이언트 전용입니다.

- `Name` = NPC 종류 ID = `Npc` 마커의 `npcTemplateId` = `ObjectInfo.template_id`입니다.
- `DisplayName`은 `ObjectInfo.name`으로 보냅니다.
- `ShopId` 0은 상점 없음입니다.
- `Auction` 1은 경매 관리인이고 경매 등록·취소·수령은 이 NPC 근처에서만 됩니다.
- 한 NPC가 상점과 경매를 겸하면 시작을 중단합니다. 종류는 `ObjectInfo.npc_kind`로 알립니다.
- `Body`는 체형(`Male`/`Female` → `ObjectInfo.player_type`)이고, 장착 외형 7열은 0이면 없음, 아니면 그 슬롯의 `ItemTable` ID입니다(→ `ObjectInfo.equip_items`).
- `Mesh`·`IdleAnim`(클라이언트 전용): 둘 다 있으면 모듈 장비 외형 대신 그 메시로 대기 동작만 반복 재생하고, 하나라도 비거나 로드에 실패하면 모듈 외형을 씁니다.
- 체형·장착 외형·이름은 서버가 `ObjectInfo`로 보내고, UE는 `DT_NpcTable`에서 외형 열과 시야 밖 퀘스트 안내용 `DisplayName`만 읽습니다.

## EconomyTable

- `EconomyTable`은 행 `1001` 하나이고 값이 범위를 벗어나면 서버가 시작하지 않습니다.
- 아이템·경제 수치는 모두 CSV(`EconomyTable`·`ItemTable`·`DropTable`·`ShopTable`)에 둡니다.
- 클라이언트는 `EconomyTable`을 읽지 않습니다. 클라이언트가 알아야 하는 값은 패킷에 실어 보냅니다.
- 열의 뜻은 아래에 두고, 이 값으로 정한 거래·경매·드랍 규칙은 [ItemsTrade.md](ItemsTrade.md), 파티 규칙은 [PartyDungeon.md](PartyDungeon.md#파티)에 있습니다.

### 인벤토리

- `InventorySlots`는 인벤토리 칸 수의 상한입니다. 칸을 세는 규칙은 [ItemsTrade.md](ItemsTrade.md#인벤토리)에 있습니다.
- `ItemMinIntervalMs`는 같은 플레이어의 아이템 요청 최소 간격입니다. 장착은 `MovementTable.ServerEquipMinIntervalMs`를 씁니다.
- `GoldMax`는 보유 골드 상한이고 넘기는 획득·거래·수령은 거부합니다.
  - CSV 로더가 int32만 읽으므로 그 범위 안에 둡니다. DB 열과 패킷의 골드·가격은 int64입니다.

### 드랍

- `DropOwnerSec`는 막타를 친 사람의 드랍 소유 시간입니다.
- `DropLifeSec`는 드랍이 사라지기까지의 시간이고 `DropOwnerSec` 이상이어야 합니다.
- `DropScatterCm`는 사망 지점·버린 위치에서 드랍을 흩뿌리는 반경입니다.
- `PickupRangeCm`는 줍기 거리입니다.
- `MaxDropsPerRoom`은 방 하나의 드랍 상한이고 넘으면 가장 오래된 것부터 없앱니다.

### 거래

- `TradeRangeCm`는 거래 요청·유지 거리입니다.
- `TradeRequestTimeoutSec`는 거래 요청의 응답 대기 시간, `TradeTimeoutSec`는 수락부터 완료까지의 제한 시간입니다.
- `TradeMaxItems`는 거래에서 한 사람이 올리는 아이템 수이고 `InventorySlots` 이하, 최대 14입니다. `Trade_Log`의 아이템 목록 열(600자)에 다 적을 수 있는 수입니다.

### 경매

- `AuctionDurationSec`는 경매 등록 기간입니다.
- `AuctionMaxListings`는 한 사람의 등록 수 상한입니다. 수수료가 없어 도배는 이 값으로 막습니다.
- `AuctionMinPrice`·`AuctionMaxPrice`는 경매 1개당 가격 범위이고 `AuctionMaxPrice`는 `GoldMax` 이하입니다.
- `AuctionExpireCheckSec`는 경매 만료 검사 주기입니다.
- `AuctionPageRows`·`AuctionSearchIntervalMs`·`AuctionActionIntervalMs`는 `SC_AUCTION_LIST`로 알립니다.
- `AuctionFetchRows`(한 번에 보내는 줄 수, `AuctionPageRows`의 배수)와 `AuctionMailPageSize`(수령함 한 번에 보내는 수)는 서버만 씁니다.

### 상점

- `ShopRangeCm`는 상점·경매·퀘스트 NPC 이용 거리입니다. 클라이언트에는 `SC_INVENTORY.shop_range_cm`로 알립니다.

### 파티

- `PartyMaxMembers`는 파티 정원, `PartyInviteTimeoutSec`는 초대 응답 대기 시간, `PartyInviteIntervalMs`는 한 사람이 초대를 보내는 최소 간격입니다. 지금 값과 파티 규칙은 [PartyDungeon.md](PartyDungeon.md#맺기와-나가기)에 있습니다.

### 자연 회복

- `CombatHoldMs`는 마지막으로 때리거나 맞은 뒤 전투 중으로 보는 시간입니다.
- `HpRegenIntervalSec`·`HpRegenPercent`는 전투 밖에서만 적용하는 간격과 최대치 %입니다.
- `MpRegenPercentCombat`·`MpRegenPercentIdle`은 초당 최대치 %입니다.

## WorldTable

- 레벨별 수치는 `WorldTable.csv`의 행입니다.
- `MapName`은 맵 리소스 파일 이름이고 중복할 수 없습니다. 서버가 쓰는 레벨(`ServerConfig`의 `[World] MapName`) 행이 없으면 시작을 중단합니다.
- UE는 `DT_WorldTable`을 임포트하지만 개발 표시용 시야 값만 읽습니다.

### 시야

- `CellSizeCm`은 큰 셀 한 변, `QuadSplitCount`는 노드가 이 수를 넘으면 4분할, `QuadMinSizeCm`은 이보다 작게는 나누지 않는 크기입니다.
- `ViewRadiusCm`(R) 안은 반드시 보입니다.
- `ViewHysteresisCm`(H)은 나갈 때 R+H를 넘어야 사라지게 하는 값이며 0~R입니다.

### 부활·채널·포털·던전

- `ReviveDelaySec`은 죽은 뒤 `CS_REVIVE`를 받기까지의 시간이고 `SC_DEAD.revive_delay_ms`로 알립니다.
- `ReviveHpPercent`는 부활 HP 비율입니다(최대 × 값 ÷ 100).
- `ChannelCapacity`는 채널 하나의 정원이고 그 채널 모든 Room 인원의 합입니다. 채널 배정 규칙은 [PartyDungeon.md](PartyDungeon.md#채널)에 있습니다.
- `PortalCooldownMs`는 포털 재사용 대기입니다.
- `LevelKind`는 `world`/`dungeon`이고 던전은 인스턴스 Room으로만 엽니다.
- `DungeonClearExitSec`은 클리어 뒤 마을로 내보내기까지의 시간이며 `dungeon` 행은 1 이상, `world` 행은 0입니다.

### 몬스터 AI

- `AiDecisionMs`·`AggroSwitchPct`는 그 레벨 모든 몬스터의 공통 AI 값이고 서버만 씁니다.
- `AiDecisionMs`는 몬스터가 대상·스킬을 고르는 주기입니다. 추격 제한 검사는 이 주기를 따르지 않으며, 그 이유는 [Server/Combat.md](../Server/Combat.md#구조와-판단-주기)에 있습니다.
- `AggroSwitchPct`는 어그로로 대상을 바꾸는 기준(%)입니다.

## MovementTable

- `MovementTable` 행 1001이 플레이어 기본값입니다. 클라이언트는 전부, 서버는 `Server`로 시작하는 열만 읽습니다. 범위를 벗어나거나 행·열이 없으면 서버 시작을 중단합니다.
- 최고 이동 속도는 `MovementTable`에 두지 않고 서버 스탯 `MoveSpeed`(`ObjectInfo.stat.move_speed`)를 씁니다. 클라이언트 `MaxWalkSpeed`와 서버 검증이 같은 값을 봐야 정상 이동이 거부되지 않습니다.

### 클라이언트 전용 열

- `CameraZoomMinCm`·`CameraZoomMaxCm`·`CameraZoomStepCm`: 마우스 휠로 바꾸는 카메라 거리의 범위 / 휠 한 칸에 바뀌는 거리. 시작 거리는 `CameraArmLengthCm`이고 이 범위 안에 둡니다.
- `CameraZoomInterpSpeed`: 바꾼 거리로 따라가는 보간 속도입니다. 클수록 빠르고 0이면 바로 바뀝니다.
- `MoveSendIntervalMs`: 움직이는 동안 내 위치를 보내는 주기입니다. 정지 중에는 주기 송신을 하지 않습니다.
- `MoveSendTurnDeg`: 속도 방향이 마지막 송신 때보다 이 각도를 넘게 바뀌면 주기를 기다리지 않고 바로 보냅니다. 0 = 끔.
- `MoveMinIntervalMs`: 이동 패킷의 최소 전송 간격입니다. 이 간격 안의 전송은 미룹니다.
- `RemoteSnapMs`: 원격 캐릭터가 이동 스탯으로 이 시간 동안 가는 거리보다 멀면 보간 없이 순간이동합니다.
- `RemoteTurnInterpSpeed`: 원격 캐릭터가 서버 방향으로 도는 보간 속도입니다. 클수록 빠릅니다.
- `RemoteExtrapolateMaxMs`: 원격 플레이어를 마지막 패킷 이후 속도로 앞질러 보내는 최대 시간입니다. `MoveSendIntervalMs` + 서버 틱 100ms보다 길게 둡니다. 몬스터는 상한이 없습니다(서버가 방향이 바뀔 때만 보냄).
- `RemoteCatchUpSpeedMul`: 원격 캐릭터가 뒤처진 위치를 따라잡는 화면 속도 상한 = 이동 스탯 × 배율. 0 = 상한 없음.
- `AutoWalkTimeoutMs`·`AutoWalkStuckMs`: 커서 모드 우클릭 자동 걷기의 시간 상한 / 거의 못 움직이면 멈추는 시간.
- `PickMaxDistCm`·`PickScreenRadiusPx`: 커서 모드 우클릭으로 고를 수 있는 대상의 최대 거리 / 커서와 대상 몸(발~머리)을 화면에 투영한 선분 사이의 허용 거리(세로 1080 기준, 화면 높이에 비례 보정). 캐릭터는 몸 반경이 화면에서 차지하는 만큼 더 넓게 받습니다.
- `AimAssistRadiusCm`: 대상 지정 스킬에서 크로스헤어가 정확히 맞지 않아도 몬스터를 대상으로 잡는 반경입니다. 사거리와 대상은 서버가 다시 검증합니다.

### 서버가 읽는 열

- `ServerSpeedTolerance`: 허용 속도 배율입니다. `MoveSpeed` × 배율까지 인정합니다.
- `ServerMoveBudgetMs`: 이동 거리 예산을 몇 ms 분량까지 모으는지입니다.
- `ServerMoveSlackMs`: 예산을 넘겨 써도 받아 주는 여유입니다. 이동 스탯으로 이 시간 동안 가는 거리입니다. 넘겨 쓴 만큼은 빚으로 남아 이후에 쌓이는 예산으로 갚습니다. 공격 이동 잠금 중에는 0입니다.
- `ServerMoveLockSlackMs`: 공격 이동 잠금(`SkillTable.MoveLockMs`) 동안 받는 이동 합계의 상한입니다. 이동 스탯으로 이 시간 동안 가는 거리입니다.
  - 시전 순간 서버가 아는 위치가 마지막 이동 패킷의 위치라서 두는 여유이고, 넘으면 속도 거부와 같이 보정합니다.
- `ServerMaxLateMs`: 이동이 보낸 시각보다 늦게 와도 정상으로 인정하는 시간의 상한입니다. 늘리면 막힌 척해서 한꺼번에 주장할 수 있는 거리도 늘어납니다.
- `ServerMaxEarlyMs`: 보낸 시각이 도착 간격보다 앞서도 인정하는 상한입니다. 도착 간격의 흔들림을 받아 줍니다.
- `ServerNavToleranceCm`: 목표가 내비메시 경계 밖으로 수평 이만큼까지는 허용합니다.
  - 크게 하면 얇은 벽을 넘을 수 있으므로, 바꾸면 `NavGenerator --query`의 `move`로 벽 통과를 확인합니다.
- `ServerStandUpCm`: 서기 높이입니다. 플레이어 z(캡슐 중심) = 내비메시 바닥 + 이 값이고 `BP_Player` 캡슐 반높이와 같습니다.
  - 이 값을 바꿀 때 봇 상수도 함께 고치는 규칙은 [Server/AGENTS.md](../../Server/AGENTS.md#위치와-시야)에 있습니다.
- `ServerHeightToleranceCm`: 통과한 이동의 z가 서기 높이에서 이만큼 넘게 어긋나면 서버가 조용히 바로잡습니다.
  - `ServerStandUpCm`과 더한 값이 300 미만이어야 합니다. 300은 다음 이동의 시작 폴리곤을 찾는 세로 탐색 범위입니다.
- `ServerWeaponSwapLockMs`: 무기 슬롯이 바뀐 뒤(착용·해제 모두) 행동을 잠그는 시간입니다. 잠그는 이유는 [Combat.md](Combat.md#스킬-구성)에 있습니다.
- `ServerEquipMinIntervalMs`: 같은 캐릭터의 장착 요청 최소 간격이고 슬롯을 구분하지 않습니다.
- `ServerAimMinIntervalMs`(서버·클라이언트): 스킬 조준 켜기 요청의 최소 간격이고 끄기는 제한하지 않습니다. 클라이언트는 이보다 잦은 켜기를 보내지 않습니다.

## BodyTable

- `BodyTable`은 UE 전용입니다. `Name` = PlayerType(1 MALE, 2 FEMALE).
  - `Leader`: 보이는 몸이고 애니메이션을 재생합니다.
  - `Eyes`·`Teeth`·`Hair`: Leader Pose로 따라가는 부위
  - `BodyMaterial`: 몸 섹션 마스크 머티리얼
  - `AnimClass`: Leader의 AnimBP
  - `HitMontage`·`DeathMontage`: 무기와 상관없는 공용이고 비면 재생하지 않습니다.
- `BodyTable`은 `jm_kit.item_table.export`가 생성합니다. 손으로 고치지 않는 규칙은 [UEClient/JM/AGENTS.md](../../UEClient/JM/AGENTS.md#장비와-아이템-외형)에 있습니다.

## WeaponTypeTable

- `WeaponTypeTable`은 UE 전용입니다. `Name`은 `EWeaponType` 값이고 `SkillTable` ID 첫째 자리와 같으며 맨손도 행이 있습니다.
- `WeaponType` 열이 `Name`과 어긋나면 로더가 경고하고 그 행을 쓰지 않습니다.
- `AnimLayer`: `ALI_Weapon`을 구현한 레이어 AnimBP(비면 연결 안 함).
- `SheatheDelaySec`: 무기를 등에 넣기까지의 시간이고 0 = 항상 손에 듦입니다. 시간을 다시 재는 조건은 [Client/Animation.md](../Client/Animation.md)에 있습니다.
- `SheatheMontage`: 넣기 동작(상체 슬롯)
- `SheatheSwapSec`: 넣기 동작 중 무기를 등 소켓으로 옮기는 시각
- 무기 종류마다 달라지는 연출 값은 `WeaponTypeTable`에 열을 더하고, 아이템마다 달라야 할 때만 `ItemTable`에 덮어쓰기 열을 더합니다.

## UIStyleTable

- 토큰의 뜻과 UI 규칙은 [UI.md](UI.md)에 있습니다.
