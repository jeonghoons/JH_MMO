# 몬스터 AI·보스 전투 설계

몬스터 행동(원거리·무리 호출·어그로)과 보스 패턴(경고 장판·돌진·HP 단계)의 구조입니다. 모두 구현되어 있습니다. 수치는 [DESIGN_BALANCE.md](DESIGN_BALANCE.md)와 `Tools/Balance/balance.py`가 정합니다.

AI는 `Monster`의 FSM(배회 → 추격 → 공격 → 피격 → 복귀)을 그대로 두고, 상태 안의 판단만 데이터로 바꿉니다(사용자 결정: FSM 유지 + 데이터 행동 프로필).

## 1. 데이터 구조 — 세 겹
스킬이 **무엇을** 하는지, AI가 **언제** 쓰는지, **단계**가 어떻게 바뀌는지를 표 셋으로 나눕니다. 일반 몬스터와 보스가 같은 선택 코드와 같은 로더 검사를 씁니다.

| 표 | 맡는 일 | 읽는 쪽 |
|---|---|---|
| `SkillTable` | 모양·크기·피해·투사체·경고 시간 | 서버 + UE(외형 열) |
| `MonsterSkillTable` | 어느 몬스터가 어느 단계에서, 어떤 거리·가중치·쿨타임으로, 어디를 노려 몇 번 쓰나 | 서버(UE는 서버 없는 미리보기에만) |
| `MonsterPhaseTable` | 단계 전환 조건·진입 스킬·알림 문구 | 서버 + UE(문구) |
| `MonsterTable` | 몬스터 몸의 성질 + AI 성향 수치 | 서버 + UE |
| `WorldTable` | 모든 몬스터 공통 AI 값 | 서버 |

### 1-1. SkillTable
- `TelegraphMs`(0 = 경고 없음): 0보다 크면 시전 순간 경고를 보내고 `TelegraphMs` 뒤에 판정합니다. `HitDelayMs`에 맡기지 않는 이유: `ExportSkillTiming.bat`이 `Montage`가 있는 행의 `HitDelayMs`를 몽타주에서 덮어씁니다.
- `MaxTargets`(0 = 제한 없음): 관통 투사체(`Pierce`)에 1을 넣으면 먼저 맞은 한 명에서 멈춥니다(한 틱의 후보를 진행 거리순으로 맞힘).
- 판정 `HitShape`:
  - `Circle` — 지면 지점 중심 `Radius` 안을 **한 번** 판정. 지점이 여러 개여도 한 사람은 한 번만 맞습니다(`Zone`은 남아서 틱마다 때리는 장판이라 다름).
  - `Dash` — 시전자가 yaw 방향으로 `Range`만큼 돌진. 경고가 끝나는 순간 폭 `Width`의 직사각형을 한 번 판정하고 그 뒤 이동합니다.
- 몬스터 패턴 스킬은 `Slot` 1입니다. Slot 0(기본 공격)만 `AttackSpeed`로 동작 시간이 나뉘어 보스(0.5)에서 두 배로 늘어나기 때문입니다. 패턴 스킬의 쿨타임은 `MonsterSkillTable.CooldownMs`가 정하고 `SkillTable.CooldownMs`는 0입니다(로더 예외).
- 피해 = `BaseDamage + 공격력 × AttackScale ÷ 100`이라 같은 스킬 행을 여러 몬스터가 써도 세기는 몬스터 공격력을 따라갑니다.

### 1-2. MonsterTable
- 행동 수치: `WanderRadiusCm`·`AggroRangeCm`·`LeashRangeCm`·`ReturnMode`, 몸 반경 `BodyRadiusCm`.
- `CallRadiusCm`(0 = 무리 호출 없음), `KeepRangeCm`(0 = 근접형, 0보다 크면 대상이 이보다 가까울 때 물러남).
- 기본 공격은 `SkillId`. 패턴이 하나도 맞지 않으면 기본 공격을 씁니다.

### 1-3. MonsterSkillTable (서버 전용)
열: `Name,MonsterId,Phase,SkillId,Weight,MinRangeCm,MaxRangeCm,CooldownMs,Aim,TargetCount,Repeat,RepeatGapMs`
- `Phase` 0 = 모든 단계. `Weight` = 쓸 수 있는 행 중 고를 확률의 비율. 거리는 대상까지의 수평 거리.
- `Aim`: `Target`(대상 발밑·대상 방향) / `Self`(시전자 중심) / `Spread`(시야 안 대상 가능 플레이어 최대 `TargetCount`명 발밑, 모자라면 대상 주변 지점으로 채움).
- `Repeat`·`RepeatGapMs`: 같은 스킬을 다시 조준해 반복(돌진 2연속). **`RepeatGapMs`는 앞 시전의 행동 잠금이 끝난 뒤** 기다리는 시간입니다.

### 1-4. MonsterPhaseTable (서버 + UE)
열: `Name,MonsterId,Phase,Trigger,TriggerValue,EnterSkillId,NoticeText`
- `Trigger`: `Start`(1단계) / `HpBelowPct`(HP가 `TriggerValue`% 아래로 처음 내려갈 때 한 번). 나중에 `TimeSec`·`AddsDead` 같은 조건을 행 값으로 늘립니다.
- `EnterSkillId`: 단계에 들어가는 순간 쓰는 스킬(0 = 없음, 다음 판단 때 최우선). `NoticeText`: 화면 알림 문구(빈 칸 = 알림 없음).
- 행이 없는 몬스터는 계속 1단계입니다. **단계 표에 행이 있는 몬스터 = 보스**이고 복귀 때 패턴 쿨타임·단계를 리셋합니다 — 그래서 단계가 하나뿐인 1003도 `Start` 한 행을 둡니다.

### 1-5. WorldTable
- `AiDecisionMs`: AI 판단 주기. `AggroSwitchPct`: 대상 교체 기준(%).

### 1-6. 로더 검사 (하나라도 틀리면 줄 번호와 이유를 찍고 시작 중단)
- `MonsterPhaseTable`을 `MonsterSkillTable`보다 먼저 읽습니다(행의 `Phase`를 단계 표로 검사).
- 참조 존재(`MonsterId`·`SkillId`·`EnterSkillId`), 몬스터 스킬은 `WeaponType=Monster`, 패턴 스킬은 `Slot` 1.
- `Circle`·`Dash`는 몬스터 스킬·`CooldownMs` 0만, `TelegraphMs` > 0, 크기(`Radius` 또는 `Range`·`Width`) > 0.
- `MinRangeCm` ≤ `MaxRangeCm`, `Weight` > 0, `Repeat`·`TargetCount` ≥ 1, `Phase`가 그 몬스터의 단계 행 안(단계 행이 없으면 0·1만).
- 단계 행은 1부터 빠짐없이, 1단계는 `Start`, HP 기준은 단계가 오를수록 내려감. `KeepRangeCm` < 기본 공격 사거리.

## 2. AI 동작
- **판단 주기**: `WorldTable.AiDecisionMs`. 추격 제한(홈에서 `LeashRangeCm`)·안전 구역 검사는 판단 주기와 따로 방 틱마다 합니다.
- **대상 판정** `Monster::IsTargetable` = 살아 있음 + 내 시야 목록에 있음 + 안전 구역 밖. **몬스터가 대상을 잡거나 피해를 주고받는 경로를 추가하면 `IsTargetable`·안전 구역 검사를 넣습니다.**
- **몸 반경**: 스킬 판정(부채꼴·직선·투사체·장판·대상 지정 사거리)은 대상의 `Character::GetBodyRadius()`(플레이어 0, 몬스터 `BodyRadiusCm`)를 범위에 더합니다. **새 판정 경로를 추가하면 함께 더합니다.**
- **공격 거리**: 기본 공격의 판정 종류로 정합니다 — Targeted는 `CastRange`, Pierce는 `Range`, 그 밖은 `Radius`.
- **어그로**: 플레이어별로 실제로 줄어든 HP를 누적합니다. 판단 때 대상 가능한 다른 플레이어의 어그로가 지금 대상의 `AggroSwitchPct`% 이상이면 바꿉니다. 대상을 잃으면(사망·시야 이탈·안전 구역·접속 해제) 남은 어그로 중 최고에게 넘어가고, 없을 때만 복귀합니다. 복귀·잠들 때 비웁니다. 선공으로 잡은 대상·불려 와서 받은 대상은 피해 0으로 시작하고, 교체는 다른 사람의 누적 피해가 0보다 클 때만 일어납니다.
- **무리 호출**: `CallRadiusCm` > 0인 몬스터가 맞거나 대상을 새로 잡을 때, 같은 Room의 몬스터 중 같은 스폰 지점·반경 안·살아 있음·대상 없음·복귀 아님인 것을 같은 대상의 추격으로 바꿉니다. 불려 온 몬스터는 다시 부르지 않고, 복귀하면 그 표시를 끕니다. 몬스터끼리는 시야 목록에 없으므로 Room의 몬스터 목록에서 찾습니다.
- **원거리 후퇴**: `KeepRangeCm` > 0이면 공격 상태에서 대상이 이보다 가까울 때 대상 반대쪽 지점으로 길을 찾아 물러납니다. 그 지점이 추격 제한 밖이거나 길이 없으면 그 자리에서 공격합니다. **한 번 물러나면 공격을 한 번 한 뒤에야 다시 물러납니다**(같은 속도로 쫓는 근접 플레이어를 끝없이 피하지 않게 — 사용자 확인).
- **스킬 선택**: 행동 중이 아닐 때 `MonsterSkillTable`에서 단계·거리·행별 쿨타임이 맞는 행을 가중치로 하나 고르고, 없으면 기본 공격(사거리 안일 때)을 씁니다.
- **잠들기**: 시야 목록에 살아 있는 플레이어가 없으면 잠듭니다(추격·공격 중이었으면 먼저 홈으로 복귀한 뒤). 플레이어가 부활하면 그 시야의 몬스터를 깨웁니다.

## 3. 보스 패턴
- **1005**: 1단계 = 기본 공격 + 대상 발밑 장판 + 돌진. HP 50% 아래에서 한 번 2단계 = 기본 공격 + 장판 3개(`Spread`) + 돌진 2연속 + 보스 주변 큰 원. 2단계 진입 순간 큰 원을 바로 쓰고 알림 문구를 띄웁니다.
- **1003**: 1단계(장판·돌진)만.
- **1006**(숲 원거리): 기본 공격 돌 던지기(관통, `MaxTargets` 1) + 유도 마법 패턴. 보스가 아닙니다.
- **패턴 중 보호**: 패턴(경고~판정~회복) 중에는 피격이 상태를 바꾸지 않고 어그로만 쌓습니다. 보스는 경직 0이라 경직으로도 끊기지 않습니다.
- **행동 잠금** = `TelegraphMs` + 돌진 `DurationMs` + max(0, `AnimMs` − `HitDelayMs`). 그동안 다음 판단을 하지 않습니다. `balance.py`의 `BOSS_PATTERN_TIMING_INIT`이 같은 식으로 계산하므로 몽타주를 바꾸면 거기 값도 맞춥니다.
- **판정**: 판정 순간의 서버 위치로 합니다. 경고가 끝나기 전에 빠지면 맞지 않습니다. 큰 원은 피해만(넉백 없음). 돌진 판정은 시작→끝 직사각형에 앞뒤·옆 모두 대상 몸 반경을 더합니다(모서리를 깎지 않음). 시전자가 죽었으면 판정 없음.
- **돌진 끝점**: 시전 때 한 번 정하고 경고·판정·이동이 모두 그 점을 씁니다. `Range` 고정, 벽을 만나면 몸 반경만큼 벽 앞, 시작점이 메시 밖이거나 끝점을 담는 다각형이 없으면 제자리. 끝점 높이는 레이캐스트 경로의 다각형에서 잽니다(겹친 층에서 엉뚱한 층을 고르지 않게). 판정 뒤 끝점으로 옮기고 위치를 방송합니다.
- **단계**: HP 기준 아래로 처음 내려가면 단계를 올리고 `SC_BOSS_PHASE`를 방송합니다. 한 번에 여러 기준을 넘으면 마지막 단계의 알림·진입 스킬만 씁니다.
- **리셋**: 복귀 시작과 잠들 때 진행 중인 패턴(반복·대기·지정 행)을 취소하고 에폭을 올립니다 — 예약된 경고 판정은 시전 때의 에폭과 다르거나 복귀 중이면 취소됩니다. 1단계·행별 쿨타임 리셋은 홈에 도착했을 때 살아 있고 **HP가 가득일 때만** 합니다(HP와 단계가 어긋나지 않게). 1005는 `ReturnMode` 1이라 복귀하면 HP도 가득입니다.
- 던전 클리어는 우두머리 사망으로 그대로입니다([DESIGN_PARTY_DUNGEON.md](DESIGN_PARTY_DUNGEON.md)).

## 4. 패킷
- `SC_PLAYER_ATTACK`(2008): 시전자·스킬·대상·방향·지점·`cooldown_ms`·`seq`.
- `SC_MONSTER_ATTACK`(2047): 시전자·스킬·대상·방향·지점 + 경고 정보(`telegraph_ms`, 모양(없음·원·직사각형), 반지름·폭·길이, 지점 목록, 돌진 끝점·이동 시간). 일반 몬스터 공격도 이 패킷이고 경고 필드는 비어 있습니다(proto3라 빈 필드는 보내지 않음).
- 두 패킷은 시전 확정부 한 곳에서 시전자 종류로 나눕니다.
- `SC_BOSS_PHASE`: 보스 id, 단계 번호, `MonsterPhaseTable` 행 번호(클라이언트가 문구를 찾음).
- 개발 패킷 `CS_DEV_MONSTER`(1040: 몬스터 HP%·다음 패턴 행): `[Debug] DevCommands=true`일 때만 받고, 아니면 `SC_ITEM_RESULT(1040, NOT_ALLOWED)`. `CS_DEV_GIVE`와 같은 보호.

## 5. 클라이언트
- 공격 수신은 플레이어용(내 시전 확정·쿨타임 HUD)과 몬스터용(HP바 대상·경고 데칼)이 공통부(방향·몽타주·FX)를 함께 부릅니다.
- **경고 데칼**: 내 스킬 조준 데칼의 머티리얼(`M_SkillIndicator` 자식 `MI_TelegraphIndicator`, 빨강)로 모양마다 데칼 하나, `telegraph_ms` 동안 `Fill` 0→1, 판정 순간 사라짐. 지면 높이는 지점마다 라인 트레이스. 함정: 깊게 투영하므로 안에 선 캐릭터 몸이 칠해집니다 — 경고마다 캐릭터 부품을 `SetReceivesDecals(false)`(풀·덤불은 칠해짐).
- 몽타주는 `TelegraphMs − HitDelayMs` 뒤에 재생합니다(약한 참조 타이머 — 그 사이 죽거나 사라지면 생략). 죽음·사라짐은 경고를 지웁니다.
- **돌진**: 원격 캐릭터는 한 프레임 이동량을 스탯 이동 속도로 자르므로, 돌진 시간 동안은 이 제한을 풀고 끝점까지 보간합니다.
- 관통 투사체 FX: 그 공격자의 같은 스킬 `SC_DAMAGE` 수를 세어 `MaxTargets`에 차면 멈추고, 발사 타이머 전에 다 세면 발사하지 않습니다(가까운 거리 + 프레임 끊김에서 명중 뒤 끝까지 날던 것).
- `SC_BOSS_PHASE` → `DT_MonsterPhaseTable`의 `NoticeText` → 화면 알림.
- 몽타주는 `Content/Character/Rampage/`, 슬롯 `UpperBody`(`ABP_Rampage`에 그 슬롯만 있음). 판정 시각은 `ExportSkillTiming.bat`이 씁니다.
- **서버 없는 미리보기**: TestLevel `TestMonster <종류> pattern <행|0>`·`phase <단계>`·`reset`. 경고 칸은 서버 규칙을 옮겨 클라이언트가 만들고(Spread는 TestLevel에 나뿐이라 둘레만, 돌진 끝은 내비메시 대신 WorldStatic 라인 트레이스 − 몸 반경), 재생은 실제 수신과 같은 함수를 같은 순서로 부릅니다. **서버의 경고 지점·패턴 지점·패턴 시전·행동 잠금 규칙이나 클라이언트의 경고 수신 분기를 바꾸면 미리보기(`ATestPlayer`)도 함께 고칩니다.**

## 6. 시험
- `Server/Tests/Integration/monster_ai.sh`(Test 계정을 사냥터 지정 위치에 바로 넣고, 숲은 1006만 두는 데이터 사본). 함정: 배회 속도(400)가 시험 걷기(380)보다 빨라 한 번에 걸어가면 `TOO_FAR`로 거부됩니다 — 조금씩 끊어 다시 겨누고 피해가 올 때까지 다시 때립니다.
- `Server/Tests/Integration/boss.sh`(`DevCommands=true` 데이터 사본, 숲 보스 자리를 1003 → 1005로 바꿔 두 번 실행).

## 7. 범위 밖 (알려진 한계)
- 몬스터끼리 몸 충돌·포위 이동, 넉백·기절 같은 상태이상, 소환·연속 패턴 연결(`MonsterSkillTable`에 다음 행 열을 더하면 됨), 단계 조건 `TimeSec`·`AddsDead`.
- 클라이언트 지연만큼 경고 판정이 서버 위치 기준으로 어긋날 수 있습니다(경고 끝 직전에 빠지면 화면에서는 빠졌는데 맞을 수 있음).
- 시야 갱신으로 바로 잠드는 경로는 복귀 없이 잠들어 HP·단계를 그대로 둡니다(설계는 "복귀 먼저").
