# 애니메이션

플레이어 AnimBP와 무기 레이어, 몽타주와 슬롯, 스킬·피격·사망 동작, 무기 꺼내기와 넣기, 조준 이동과 원격 캐릭터, 몬스터 동작, 외부 모션 리타깃을 다룹니다. 지킬 규칙은 [UEClient/JM/AGENTS.md](../../UEClient/JM/AGENTS.md)에 있고, 이 문서는 구조와 그 이유를 설명합니다.

시전·사망·몬스터 표시는 [Combat.md](Combat.md), 장비를 소켓에 붙이는 방식은 [CharacterEquipment.md](CharacterEquipment.md), 원격 캐릭터의 위치 보간은 [ControlCamera.md](ControlCamera.md)에 있습니다. 서버가 스킬 시각으로 판정·이동 잠금을 거는 방식은 [Docs/Server/Combat.md](../Server/Combat.md), 스킬 기획은 [Docs/Design/Combat.md](../Design/Combat.md), 표 열의 뜻은 [Docs/Design/DataTables.md](../Design/DataTables.md)에 있습니다. 아트 쪽 기준은 [ArtConcept.md](../Art/ArtConcept.md)·[ExternalAssets.md](../Art/ExternalAssets.md), 애니메이션 에셋 이름은 [AssetNaming.md](../Art/AssetNaming.md#애니메이션)에 있습니다.

## 플레이어 AnimBP

- 플레이어는 체형과 상관없이 공용 AnimBP `ABP_PlayerBase` 하나를 쓰고, `BodyTable.AnimClass`가 이를 가리킵니다.
- `ABP_PlayerBase` AnimGraph는 Main States → `UpperBodyLayer` → 캐시 → `spine_01` 기준 레이어 블렌드(기본 | `UpperBody` 슬롯) → `DefaultSlot` → Foot IK 순서입니다.
- 몽타주 슬롯은 상체 `UpperBody`(이동 중 시전)와 전신 `DefaultSlot` 두 개입니다.
- 위치는 서버가 정하므로 애니메이션은 캐릭터를 옮기지 않습니다. 루트 모션을 끈 설정과 규칙은 [UEClient/JM/AGENTS.md](../../UEClient/JM/AGENTS.md#애니메이션)에 있습니다.

## 무기 레이어

- 무기 타입마다 달라지는 부분은 Animation Layer Interface `ALI_Weapon`으로 나누고, 무기 타입별 레이어 AnimBP(`ABP_Layer_<무기>`)가 구현합니다.
- 어느 레이어를 쓰는지는 `WeaponTypeTable.AnimLayer`가 정하고, 장착이 바뀌어(`SC_CHANGE_EQUIP`) 무기 타입이 달라지면 그 레이어를 `LinkAnimClassLayers`로 연결합니다.
- 레이어가 맡는 것은 대기·이동 블렌드스페이스(무기 쥔 자세)와 상체 포즈이고, 공통 상태머신(이동·점프·낙하·착지)은 `ABP_PlayerBase`에 둡니다. 사망은 스테이트가 아니라 몽타주(`BodyTable.DeathMontage`)입니다.
- 레이어 이름은 `LocomotionLayer`(입력 포즈 없음, Locomotion 스테이트가 씀)와 `UpperBodyLayer`(입력 포즈 있음, 상태머신 출력 뒤)이고, 스테이트·그래프 이름과 겹치지 않게 짓습니다.
- `ABP_PlayerBase`의 레이어 기본 구현은 맨손이라, 링크된 레이어가 없으면 맨손 자세로 움직입니다.

## 스킬·피격·사망 몽타주

- 스킬이 쓰는 몽타주는 `SkillTable.Montage` 열이 정하고, 이 열은 클라이언트만 읽습니다.
- 피격·사망 몽타주는 무기와 상관없는 공용 한 벌이고 `BodyTable.HitMontage`·`DeathMontage`가 가리킵니다. 사망 몽타주를 재생하고 멈추는 방식은 [Combat.md](Combat.md#사망과-부활)에 있습니다.
- 공격 타이밍의 원본은 몽타주입니다. `ExportSkillTiming.bat`이 몽타주 길이를 `AnimMs`, `Skill Hit` 노티파이(`UAnimNotify_SkillHit`) 위치를 `HitDelayMs`, `Swing End` 노티파이(`UAnimNotify_SwingEnd`) 위치를 `MoveLockMs`로 `SkillTable`에 내보내고, 서버와 클라이언트가 그 값을 함께 씁니다.
  - 노티파이를 옮긴 뒤 배치를 돌리는 규칙은 [UEClient/JM/AGENTS.md](../../UEClient/JM/AGENTS.md#애니메이션), AnimNotify를 시전·연출 타이밍에만 쓰는 규칙은 [같은 문서](../../UEClient/JM/AGENTS.md#서버-값-반영)에 있습니다.

## 무기 꺼내기와 넣기

- 비전투 때 무기는 등 소켓에 붙어 있고, 처음 보이는 캐릭터도 등에 멘 상태로 나타납니다. 넣을 수 없는 무기(`WeaponTypeTable.SheatheDelaySec` 0 또는 아이템 `BackSocket` 없음)는 늘 손에 듭니다.
- 공격하거나 스킬 조준을 시작하면 무기를 즉시 손 소켓으로 옮깁니다. 내 캐릭터는 입력 때, 원격 캐릭터는 `SC_PLAYER_ATTACK`(조준은 `SC_SKILL_AIM`)을 받을 때 옮깁니다. 꺼내는 동작을 기다리면 서버 `HitDelayMs`와 화면 타격이 어긋납니다.
- 마지막 공격·피격·조준 해제 뒤 `WeaponTypeTable.SheatheDelaySec`이 지나면 `SheatheMontage`를 재생하고 `SheatheSwapSec` 시각에 등 소켓으로 옮깁니다. 피격은 무기를 손에 든 동안에만 타이머를 다시 시작하고, `SheatheDelaySec`이 0이면 항상 손에 듭니다.
- 무기를 등에 메는 상태는 클라이언트 연출이라 프로토콜에 없고 서버는 모릅니다.
- 아이템별 등 부착은 `ItemTable`의 `BackSocket`·`BackM`·`BackF` 열이고, `jm_kit/items.json`의 `back`에서 만들어집니다. 지금은 모두 `fit: "socket"`이라 무기 종류별 등 소켓(`BackSocket_Sword`·`BackSocket_Bow`·`BackSocket_TwoHand`) 기준 변환입니다.
  - 이 열을 손으로 고치지 않고 도구로 만드는 규칙은 [UEClient/JM/AGENTS.md](../../UEClient/JM/AGENTS.md#장비와-아이템-외형)에 있습니다.

## 무기 자세와 조준 이동

- 무기 자세 `UJMAnimInstance::WeaponStance`는 0 = 등에 멤(맨손 이동), 1 = 손에 듦(무기 이동), 2 = 스킬 조준입니다.
- `ABP_Layer_Bow`의 `LocomotionLayer`는 `WeaponStance`로 `BS_Idle_Walk_Run` / `BS_Bow_Locomotion`(1D 속도) / `BS_Bow_AimWalk`(2D 방향×속도)를 고릅니다.
- 조준 중에는 내가 조종하는 캐릭터만 카메라 방향을 보고(`bUseControllerDesiredRotation`) 옆·뒤로 걷습니다. 원격 캐릭터에는 적용하지 않습니다.
  - 원격 캐릭터의 블렌드 입력(`GroundSpeed`·`Direction`)을 서버 속도로 계산하는 방식은 [ControlCamera.md](ControlCamera.md#원격-캐릭터)에 있습니다.

## 몬스터 동작

- 뼈대가 다른 몬스터는 공용 AnimBP `ABP_MonsterBase` 하나와 `MonsterTable` 외형 열(`AnimClass`·`Locomotion`·`HitMontage`·`DeathMontage`·`WeaponMesh`)로 붙입니다. 몬스터마다 만드는 것은 이동 블렌드스페이스와 공격·피격·사망 몽타주뿐이고, 공격 몽타주는 몬스터 스킬의 `SkillTable.Montage`가 가리킵니다.
  - 몬스터별 AnimBP를 만들지 않는 규칙과 `AnimClass`를 비운 Rampage 계열은 [UEClient/JM/AGENTS.md](../../UEClient/JM/AGENTS.md#애니메이션), 캡슐과 크기 처리는 [Combat.md](Combat.md#몬스터-표시)에 있습니다.
- 몬스터 이동 재생 배율은 실행 중 자동입니다. 블렌드스페이스에는 동작별 자연 속도(크기 1, 발 디딤 속도)만 두고 `UMonsterAnimInstance`가 '실제 속도 ÷ 크기 ÷ 가장 빠른 샘플'(최저 1배)로 배율을 정하므로, 서버 `MoveSpeed`·`Scale`을 바꿔도 고칠 것이 없습니다. 배율이 3배(`WarnPlayRate`)를 넘으면 더 빠른 걸음 동작을 넣으라는 경고 로그가 한 번 나옵니다.
  - 동작 파일을 바꾼 뒤 샘플을 자연 속도에 다시 놓는 규칙(`mn_fit_locomotion`)은 [UEClient/JM/AGENTS.md](../../UEClient/JM/AGENTS.md#애니메이션)에 있습니다.
- 공격 동작은 피해가 어느 손에서 나는지 읽혀야 합니다. 짐승인은 한 손 강타를 쓰고, 양손 번갈아 치기·머리 위 내려찍기는 포효처럼 읽혀 쓰지 않습니다.
  - 준비 자세에서 몸이 표적 반대쪽으로 돌아가는 동작도 쓰지 않습니다. 선 자세와 다르게 엎드려 시작하는 동작은 팔을 드는 순간부터 잘라 씁니다.
- 늑대 이동은 걷기·속보·구보 세 샘플이고 추격은 구보가 맡습니다. 구보 샘플의 자연 속도는 추격 속도(400 ÷ 크기 1.3 ≈ 308)보다 조금 낮게 둡니다. 높으면 추격 중에 속보와 섞여 발이 흐려집니다.
- 늑대의 대기·물기·사망은 VARCO에 맞는 동작이 없어 키로 직접 만든 것입니다(`mn_keys`). VARCO의 개 사망은 끝에서 몸이 공처럼 접힙니다.
- 한 몬스터의 동작들은 `mn_crop`의 `center`로 뿌리 뼈의 수평 위치를 맞춥니다. 원본마다 몸이 선 자리가 달라, 빠지면 동작이 바뀔 때 몸이 옆으로 튑니다.
- VARCO는 네발짐승이 +Y를 본다고 보고 동작을 입힙니다. 다른 쪽을 보는 메시로 받은 동작은 다리를 옆으로 저으므로 `mn_axis_fix`로 바로잡습니다.
  - 다리는 뼈가 향하는 방향을 옮기고 좌우 벌어짐은 메시의 쉰 자세를 따릅니다. 회전 변화량만 옮기면 뒷다리가 펴지며 발목이 앞으로 뒤집히고, 어깨 폭이 다르면 앞발이 엇갈립니다.
  - 확인할 때는 옆에서 무릎이 앞·발목이 뒤로 굽는지, 앞뒤에서 좌우 발이 가운데를 넘지 않는지를 함께 봅니다. 한쪽에서만 보면 놓칩니다.
  - 다시 가져올 때는 원본 시퀀스를 먼저 지웁니다. 덮어 가져오면 보정했다는 표시가 남아 보정이 거부됩니다.
- 발·손이 바닥에 묻히거나 밀리는 것은 자른 뒤 `mn_floor`로 재고 `mn_limb_fix`로 맞춥니다. 걸음은 디딘 발의 높이를 0으로, 뒤로 가는 속도를 네 발 모두 같게 `offset`으로 맞춘 뒤 `mn_fit_locomotion`을 돌립니다.
  - 네발짐승은 회수하는 앞발이 같은 쪽 뒷다리를 뚫기 쉬우므로 두 다리의 간격도 함께 봅니다.
  - 발이 빠른 걸음은 `mn_crop`의 `fps`를 60으로 자릅니다. 30이면 프레임 사이에서 디딘 발이 바닥에 몇 cm 묻힙니다. 재생 프레임률은 만들 때만 정해지므로 이미 있는 시퀀스는 블렌드스페이스에서 빼고 지운 뒤 다시 자릅니다.

몬스터 동작을 서버 없이 확인하는 방법(`TestMonster`, `mn_showcase`)은 `pie-check` 스킬([SKILL.md](../../.agents/skills/pie-check/SKILL.md))에 있습니다.

## 모션 구하기와 리타깃

- 모션은 ① 매니퀸 템플릿에 있는 것 → ② Mixamo(사용자가 FBX를 받고 `RTG_Mixamo_Mannequin` 하나로 리타깃) → ③ VARCO(Rig → Animate) → ④ 모션 없이 소켓 전환과 블렌드 순서로 구합니다. GASP·Lyra와 외부 DCC 도구는 쓰지 않습니다.
  - 가져오는 절차는 `editor-mcp` 스킬([SKILL.md](../../.agents/skills/editor-mcp/SKILL.md#mixamo-동작-가져오기)), 받은 모션의 출처 기록은 [ExternalAssets.md](../Art/ExternalAssets.md)에 있습니다.
- Mixamo 양손검 팩은 파일 이름의 번호가 섞여 있어 `MX_GreatSwordWalk2`·`MX_GreatSwordRun`이 뒷걸음질입니다(골반 이동으로 구분). 양손검 이동(`BS_TwoHandSword_Locomotion`)은 `AS_TwoHandSword_GreatSwordWalk`·`GreatSwordRun2`를 씁니다.
- 넣기 몽타주(`AM_TwoHandSword_Sheathe`·`AM_Sword_Sheathe`)는 뽑기 시퀀스(`AS_TwoHandSword_DrawAGreatSword1`·`2`)를 구간 배율 -1로 거꾸로 재생해 만듭니다(`UAnimAssetBuilder::SetMontageSegmentPlayRates`).

## 무기 타입 추가

- 무기 타입을 추가하면 레이어 AnimBP, 공격·스킬 몽타주(`Skill Hit` 노티파이 포함), `WeaponTypeTable`·`SkillTable` 행, `ItemTable` 무기 행을 만듭니다.
- 코드는 `EWeaponType`(UE)·`WeaponType`(서버)과 무기 종류를 직접 나열한 곳을 함께 고칩니다.
  - UE: `UJMDataManager::PreloadGameAssets`, `TooltipBox`의 무기 이름
  - 서버: `ParseWeaponType`, 스킬 ID 첫 자리 표, `ItemTable` 로더의 무기 종류 검사, `DressDummy`. `ItemTable` 검사에서 빠지면 서버가 시작을 멈춥니다.
  - 수치 생성: `Tools/Balance/balance.py`의 무기별 표(`WEAPON_ATK`·`WEAPON_SKILLS`·`WEAPON_SERIAL`·`WEAPON_WORD` 등)
