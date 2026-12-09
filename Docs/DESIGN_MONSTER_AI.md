# 몬스터 AI·보스 전투 설계

몬스터 행동(원거리·무리 호출·어그로)과 보스 패턴(경고 장판·돌진·HP 단계)의 목표 구조입니다. 두 ROADMAP 항목 **몬스터 AI 유형**(GP2, D-334~D-337)과 **보스 전투**(GP3, D-338)가 이 문서를 함께 씁니다. 수치는 [DESIGN_BALANCE.md](DESIGN_BALANCE.md)와 `Tools/Balance/balance.py`가 정하고, 여기 적힌 숫자는 승인 전 예시입니다.

## 1. 현재 상태 (2026-12-06)
- AI는 `Monster`(`Server/GameServer/Game/Object/Monster.cpp`)의 FSM 하나입니다: 없음 → 배회(Patrol) → 추격(Trace) → 공격(Attack) → 피격(Hit) → 복귀(Return). 판단은 500ms마다(코드 상수), 행동 수치는 `MonsterTable` 열(D-193).
- 대상 = 마지막으로 때린 사람. 대상을 잃거나 홈에서 추격 제한을 넘으면 복귀합니다.
- 몬스터는 스킬이 `MonsterTable.SkillId` 하나뿐입니다(`Monster::GetSlotSkill`이 슬롯 0만 돌려줌). 공격 거리는 그 스킬의 `Radius`입니다.
- 우두머리 1003(숲)·1005(던전)도 같은 AI이고, `AttackSpeed` 0.5·경직 0만 다릅니다. 보스 표시(`_isBoss`)는 던전 `boss` 구역 스폰에만 붙고 사망 때 던전 클리어에만 쓰입니다.
- 공격 패킷 `SC_ATTACK` 하나를 플레이어와 몬스터가 함께 씁니다.

## 2. 데이터 구조 — 세 겹 (D-336)
스킬이 **무엇을** 하는지, AI가 **언제** 쓰는지, **단계**가 어떻게 바뀌는지를 표 셋으로 나눕니다. 일반 몬스터와 보스가 같은 선택 코드와 같은 로더 검사를 씁니다.

| 표 | 맡는 일 | 읽는 쪽 |
|---|---|---|
| `SkillTable` | 모양·크기·피해·투사체·경고 시간 | 서버 + UE(외형 열) |
| `MonsterSkillTable` (새) | 어느 몬스터가 어느 단계에서, 어떤 거리·가중치·쿨타임으로, 어디를 노려 몇 번 쓰나 | 서버만 |
| `MonsterPhaseTable` (새) | 단계 전환 조건·진입 스킬·알림 문구 | 서버 + UE(문구만) |
| `MonsterTable` | 몬스터 몸의 성질 + AI 성향 수치 | 서버 + UE |
| `WorldTable` | 모든 몬스터 공통 AI 값 | 서버 |

### 2-1. SkillTable 추가
- 새 열 `TelegraphMs`(기본 0): 0보다 크면 시전 순간 경고를 보내고 `TelegraphMs` 뒤에 판정합니다. `HitDelayMs`에 맡기지 않습니다 — `ExportSkillTiming.bat`이 `Montage`가 있는 행의 `HitDelayMs`를 몽타주에서 덮어쓰기 때문입니다.
- 새 열 `MaxTargets`(기본 0 = 제한 없음): 관통 투사체(`Pierce`)에 1을 넣으면 먼저 맞은 한 명에서 멈춥니다.
- 새 판정 `HitShape`:
  - `Circle` — 지면 지점(aim 지점) 중심 `Radius` 안을 **한 번** 판정. 지점이 여러 개면 한 사람은 한 번만 맞습니다. (`Zone`은 남아서 틱마다 때리는 장판이라 다름)
  - `Dash` — 시전자가 yaw 방향으로 `Range`만큼 돌진. 경고가 끝나는 순간 폭 `Width`의 직사각형을 한 번 판정하고, 그 뒤 이동합니다. 벽이 있으면 벽 앞까지(D-338).
- 몬스터 패턴 스킬은 `Slot` 1입니다. Slot 0(기본 공격)만 `AttackSpeed`로 동작 시간이 나뉘어 보스(0.5)에서 두 배로 늘어나기 때문입니다. 패턴 스킬의 쿨타임은 `MonsterSkillTable.CooldownMs`가 정하고 `SkillTable.CooldownMs`는 0입니다.
- 피해 = `BaseDamage + 공격력 × AttackScale ÷ 100`(기존)이라 같은 스킬 행을 여러 몬스터가 써도 세기는 몬스터 공격력을 따라갑니다.

### 2-2. MonsterTable 추가
- `CallRadiusCm`(0 = 무리 호출 없음), `KeepRangeCm`(0 = 근접형, 0보다 크면 대상이 이보다 가까울 때 물러남).
- 기본 공격은 그대로 `SkillId`. 패턴이 하나도 맞지 않으면 기본 공격을 씁니다.

### 2-3. MonsterSkillTable (새, 서버 전용)
열: `Name,MonsterId,Phase,SkillId,Weight,MinRangeCm,MaxRangeCm,CooldownMs,Aim,TargetCount,Repeat,RepeatGapMs`
- `Phase` 0 = 모든 단계. `Weight` = 쓸 수 있는 행 중 고를 확률의 비율. 거리는 대상까지의 수평 거리.
- `Aim`: `Target`(대상 발밑·대상 방향) / `Self`(시전자 중심) / `Spread`(시야 안 대상 가능 플레이어 최대 `TargetCount`명 발밑, 모자라면 대상 주변 지점으로 채움).
- `Repeat`·`RepeatGapMs`: 같은 스킬을 간격을 두고 다시 조준해 반복(돌진 2연속).
- 행이 있는 몬스터: 1006(마법), 1003(장판·돌진), 1005(단계별). 1001·1004·1002는 기본 공격만이라 행이 없습니다.

### 2-4. MonsterPhaseTable (새, 서버 + UE)
열: `Name,MonsterId,Phase,Trigger,TriggerValue,EnterSkillId,NoticeText`
- `Trigger`: `Start`(1단계) / `HpBelowPct`(HP가 `TriggerValue`% 아래로 처음 내려갈 때 한 번). 나중에 `TimeSec`·`AddsDead` 같은 조건을 행 값으로 늘립니다.
- `EnterSkillId`: 단계에 들어가는 순간 바로 쓰는 스킬(0 = 없음). `NoticeText`: 화면 알림 문구(빈 칸 = 알림 없음).
- 행이 없는 몬스터는 계속 1단계입니다(1003 포함).

### 2-5. WorldTable 추가
- `AiDecisionMs`(200): AI 판단 주기. `AggroSwitchPct`(110): 대상 교체 기준(D-335).

### 2-6. 로더 검사 (서버, 하나라도 틀리면 줄 번호와 이유를 찍고 시작 중단)
- 참조 존재(`MonsterId`·`SkillId`·`EnterSkillId`), 몬스터 스킬은 `WeaponType=Monster`, 패턴 스킬은 `Slot` 1.
- `Circle`·`Dash`는 `TelegraphMs` > 0이고 크기(`Radius` 또는 `Range`·`Width`) > 0.
- `MinRangeCm` ≤ `MaxRangeCm`, `Weight` > 0, `Repeat`·`TargetCount` ≥ 1, `Phase`가 그 몬스터의 단계 행 안(단계 행이 없으면 0·1만).
- 단계 행은 1부터 빠짐없이, 1단계는 `Start`, HP 기준은 단계가 오를수록 내려감. `KeepRangeCm` < 기본 공격 사거리.

### 2-7. 예시 행 (수치는 밸런스 승인 전 예시)
| 스킬 | 내용 | 판정 | 예고 |
|---|---|---|---|
| 9006 | 1006 기본 공격, 돌 던지기(Slot 0) | NonTargeted · Pierce, `MaxTargets` 1 | 없음 |
| 9106 | 유도 마법(Slot 1) | Targeted · Projectile | 없음 |
| 9103 | 대상 발밑 장판(1003·1005 공유) | Circle | 있음 |
| 9104 | 돌진(1003·1005 공유) | Dash | 있음 |
| 9107 | 보스 주변 큰 원 | Circle | 있음 |

```
MonsterSkillTable
1,1006,0,9106,...,Target,1,1,0
2,1003,0,9103,...,Target,1,1,0
3,1003,0,9104,...,Target,1,1,0
4,1005,1,9103,...,Target,1,1,0
5,1005,1,9104,...,Target,1,1,0
6,1005,2,9103,...,Spread,3,1,0
7,1005,2,9104,...,Target,1,2,(간격)
8,1005,2,9107,...,Self,1,1,0
MonsterPhaseTable
1,1005,1,Start,0,0,
2,1005,2,HpBelowPct,50,9107,(알림 문구)
```

## 3. AI 동작 (몬스터 AI 유형, D-334·D-335)
FSM 상태는 그대로 두고(D-315 "FSM 유지 + 데이터 행동 프로필"), 상태 안의 판단만 데이터로 바꿉니다.
- **판단 주기**: `WorldTable.AiDecisionMs`. 추격 제한(홈에서 `LeashRangeCm`)·안전 구역 검사는 판단 주기와 따로 방 틱(100ms)마다 합니다.
- **공격 거리**: 기본 공격의 판정 종류로 정합니다 — Targeted는 `CastRange`, Pierce는 `Range`, 그 밖은 `Radius`(지금은 `Radius`만이라 원거리 스킬이면 0).
- **어그로**: 플레이어별 받은 피해를 누적합니다. 판단 때 대상 가능(`IsTargetable`)한 다른 플레이어의 어그로가 지금 대상의 `AggroSwitchPct`% 이상이면 바꿉니다. 대상을 잃으면(사망·시야 이탈·안전 구역) 남은 어그로 중 최고에게 넘어가고, 없을 때만 복귀합니다. 복귀하면 비웁니다. 선공으로 잡은 대상·불려 와서 받은 대상은 피해 0으로 시작하고, 교체는 다른 사람의 누적 피해가 0보다 클 때만 일어납니다.
- **무리 호출**: `CallRadiusCm` > 0인 몬스터가 맞거나 대상을 새로 잡을 때, 같은 Room의 몬스터 중 같은 스폰 지점(`GetSpawnIndex`)·반경 안·살아 있음·대상 없음·복귀 아님인 것을 같은 대상의 추격으로 바꿉니다. 불려 온 몬스터는 표시가 켜져 다시 부르지 않고, 복귀하면 표시를 끕니다. (몬스터끼리는 시야 목록에 없으므로 `Room`의 몬스터 목록에서 찾음)
- **원거리 후퇴**: `KeepRangeCm` > 0이면 공격 상태에서 대상이 이보다 가까울 때 대상 반대쪽 지점으로 길을 찾아 물러납니다. 그 지점이 홈에서 추격 제한 밖이거나 길이 없으면 그 자리에서 공격합니다. 한 번 물러나면 공격을 한 번 한 뒤에야 다시 물러납니다(같은 속도로 쫓는 근접 플레이어를 끝없이 피하지 않게 — 2026-12-06 사용자 확인).
- **스킬 선택**: 행동 중이 아닐 때 `MonsterSkillTable`에서 단계·거리·쿨타임(행별)이 맞는 행을 가중치로 하나 고르고, 없으면 기본 공격(사거리 안일 때)을 씁니다. 1006의 유도 마법도 이 경로입니다.
- **잠들기**: 시야 목록에 살아 있는 플레이어가 없으면 잠듭니다(추격·공격 중이었으면 먼저 홈으로 복귀한 뒤). 플레이어가 부활하면 그 시야의 몬스터를 깨웁니다.

## 4. 보스 패턴 (보스 전투, D-338)
- **1005**: 1단계 = 기본 공격 + 대상 발밑 장판 + 돌진. HP 50% 아래에서 한 번 2단계 = 기본 공격 + 장판 3개(Spread) + 돌진 2연속 + 보스 주변 큰 원. 2단계 진입 순간 큰 원을 바로 쓰고 알림 문구를 띄웁니다.
- **1003**: 1단계 구성(장판·돌진)만, 단계 없음.
- **패턴 중 보호**: 패턴(경고~판정~회복) 중에는 피격이 상태를 바꾸지 않고 어그로만 쌓습니다. 보스는 경직 0(`DESIGN_BALANCE.md` 몬스터 표)이라 경직으로도 끊기지 않습니다.
- **리셋**: 복귀하면 1단계·행별 쿨타임·어그로를 처음으로(1005는 `ReturnMode` 1이라 HP도 가득).
- **판정**: 판정 순간의 서버 위치로 합니다. 경고가 끝나기 전에 빠지면 맞지 않습니다. 큰 원은 피해만(넉백 없음).
- **돌진 이동**: 판정 뒤 끝점(`Range` 고정, 벽이 있으면 벽 앞 — `RoomCombat::ComputePierceRange`와 같은 방식)까지 빠르게 이동하고 위치는 `NpcMove`로 갱신합니다.
- 던전 클리어(`RoomTransfer::OnBossDead`)는 그대로입니다.

## 5. 패킷 (D-337)
- `SC_PLAYER_ATTACK`: 지금 `SC_ATTACK`의 필드(시전자·스킬·대상·방향·지점·`cooldown_ms`·`seq`). 방송 방식 그대로.
- `SC_MONSTER_ATTACK`: 시전자·스킬·대상·방향·지점 + 경고 정보(서버가 실음): `telegraph_ms`, 모양(없음·원·직사각형), 반지름·폭·길이, 지점 목록(장판 여러 개), 돌진 끝점·이동 시간. 일반 몬스터 공격도 이 패킷이고 경고 필드는 비어 있습니다(proto3라 빈 필드는 보내지 않음).
- `SC_BOSS_PHASE`: 보스 id, 단계 번호, `MonsterPhaseTable` 행 번호(클라이언트가 문구를 찾음).
- 시험용 개발 패킷(보스 전투): `[Debug] DevCommands=true`일 때만 받음 — 몬스터 HP% 설정, 다음에 쓸 패턴 행 지정. `CS_DEV_GIVE`와 같은 보호.

## 6. 클라이언트 반영
- `UJMObjectManager::HandleAttack`을 공통부(방향·몽타주·FX) + 플레이어용(내 시전 확정·쿨타임 HUD) + 몬스터용(HP바 대상·경고 데칼)으로 나눕니다.
- 경고 데칼: 내 스킬 조준 데칼(`MyCastComponent`, 머티리얼 `M_SkillIndicator` — 원·부채꼴·직사각형, `Fill`)을 공용으로 떼어 몬스터 경고에 씁니다. `telegraph_ms` 동안 채워지고 판정 순간 사라집니다. 색·모양은 사용자 PIE로 확인.
- 돌진: 원격 캐릭터는 한 프레임 이동량을 스탯 이동 속도로 자르므로(`JMCharacterBase`), 돌진 시간 동안은 이 제한을 풀고 끝점까지 따라갑니다.
- `SC_BOSS_PHASE` → `UJMUIManager::ShowNotice(NoticeText)`.
- 동작: Rampage 시퀀스로 몽타주를 만들고(장판 GroundSmash, 돌진 RMB_Smash·Bound, 큰 원 Enrage·Roar, 돌 던지기 RipNToss, 마법 Cast) 사용자 PIE에서 교체 요청을 받습니다. 1006 임시 외형은 `SK_Rampage_Ranged`(Elemental 복사본 + 푸른 머티리얼, D-339), FX는 §8 구현 메모. 제대로 된 외형·동작은 몬스터 외형 다양화 작업에서.

## 7. 범위 밖 (알려진 한계)
- 몬스터끼리 몸 충돌·포위 이동, 넉백·기절 같은 상태이상, 소환·연속 패턴 연결(`MonsterSkillTable`에 다음 행 열을 더하면 됨), 단계 조건 `TimeSec`·`AddsDead`.
- 클라이언트 지연만큼 경고 판정이 서버 위치 기준으로 어긋날 수 있음(경고 끝 직전에 빠지면 화면에서는 빠졌는데 맞을 수 있음).

## 8. 구현 메모

### 몬스터 AI·스폰·안전 구역 (L3, D-193~D-195 — `SERVER_INTERNALS.md` §9에서 옮김)
- 행동 수치는 `MonsterTable`(`WanderRadiusCm`·`AggroRangeCm`·`LeashRangeCm`·`ReturnMode`)입니다. 대상 판정은 `Monster::IsTargetable`(살아 있음 + 내 `_viewList`에 있음 + 안전 구역 밖).
- 몸 반경(MN1, D-198): 스킬 판정(`CombatProcessor::ProcessSkillHit`의 부채꼴·직선·투사체, 장판 `RoomCombat::UpdateZones`, 대상 지정 사거리 `RoomCombat::CastSkill`)은 대상의 `Character::GetBodyRadius()`(가상, 기본 0 = 플레이어는 중심점, `Monster`는 `MonsterTable.BodyRadiusCm`)를 범위에 더합니다 — 새 판정 경로를 추가하면 함께 더합니다.
- **몬스터가 대상을 잡거나 피해를 주고받는 경로를 추가하면 `IsTargetable`·안전 구역 검사를 넣습니다.**
### 몬스터 AI 유형 (2026-12-06, D-334~D-337)
- 패킷: 시전 확정부는 `RoomCombat::CommitCast` 하나이고, 시전자 종류로 `SC_PLAYER_ATTACK`(2008, 옛 `SC_ATTACK`)·`SC_MONSTER_ATTACK`(2047)을 나눕니다. 경고 칸(7~13)은 보스 전투에서 채웁니다. 클라이언트는 `UJMObjectManager::HandlePlayerAttack`·`HandleMonsterAttack`이 공통부 `PlayAttack`을 부릅니다. 봇은 `monsterAttacks(SC_MONSTER_ATTACK)`를 셉니다.
- 판단: `Monster::Update`가 방 틱마다 `CheckLeash`, `WorldTable.AiDecisionMs`마다 `UpdateAI`. 추격·공격 판단 순서 = `PickTarget`(어그로 교체·대상 잃으면 다음 어그로) → (공격 상태) 후퇴 경로 진행 중이면 대기 → `TryRetreat` → `TryPatternSkill` → 기본 공격 `CastAtTarget(0)`. 공격 거리 = `GetSkillReachCm`(ServerData.h).
- 어그로: `Monster::_aggro`(플레이어 id → 실제로 줄어든 HP 합). `OnDamaged`가 쌓고, 복귀·잠들 때 비웁니다.
- 무리 호출: `Monster::CallPack` → 같은 Room 몬스터 목록(`Room::GetMonsters`)에서 같은 `GetSpawnIndex`·`CallRadiusCm` 안·대상 없음·복귀 아님이면 `AnswerCall`. 불려 온 몬스터(`_called`)는 다시 부르지 않습니다. 맞을 때마다 다시 부르지만 대상이 있는 몬스터는 응답하지 않습니다. 로그 `[Monster] 무리 호출 monster= target= 응답 N마리`.
- 패턴 스킬: `MonsterSkillTable` 행(지금은 `Phase` 0 = 모든 단계, `Aim` Target만 실행)을 `TryPatternSkill`이 가중치로 고르고, 행별 쿨타임은 `_patternCooldowns`. 고른 스킬은 `GetSlotSkill(1)`로 `CastSkill`에 넘깁니다. 몬스터 패턴 스킬(`WeaponType` Monster, `Slot` 1)은 SkillTable `CooldownMs` 0이어도 됩니다(쿨타임은 MonsterSkillTable 행, 로더 예외).
- 관통 투사체 `MaxTargets`: `SkillProjectile.maxHits`, `UpdateProjectiles`가 한 틱의 후보를 진행 거리순으로 맞히고 다 차면 멈춥니다. 클라이언트는 그 공격자의 `SC_DAMAGE` 수를 세어 `AProjectileFx::StopNow`(`UJMFxManager::OnHit`·`StopOnHitProjectiles`, CC12).
- 1006 숲 원거리(임시 외형 `SK_Rampage_Ranged` = Elemental 복사본 + 푸른 돌·발광 `MI_RampageRanged_*`, `Content/Character/Rampage/Ranged/`): 돌 던지기 9006 = `AM_Rampage_RockToss`(RipNToss 뽑기 + 던지기, 2.0초, 판정 1.8초), FX `P_Proj_Rock` + 바위 메시 `SM_Rock_To_Hold` ×0.15. 유도 마법 9106 = `AM_Rampage_Cast`(0.97초, 판정 0.38초), FX 팩의 `P_Rampage_Ice_Rock_Flying`(임시 — 사용자 PIE에서 교체 요청 받음). 숲 `forest_n` 지점마다 1002 ×2 + 1006 ×1(SpawnTable 1004·1009).
- 시험: `Server/Tests/Integration/monster_ai.sh`(포트 8896, `BotAccountPrefix=Test`·`DummyRoom=field`·`DummySpawnZone`으로 Test 계정을 사냥터 지정 위치에 바로 넣고, 숲은 1006만 두는 데이터 사본) → `scenarios/monster_ai_test.py` 15개. 시험 계정은 앞뒤로 고정 상태로 되돌립니다. 함정: 배회 속도(400)가 시험 걷기(380)보다 빨라, 한 번에 걸어가면 도착했을 때 몬스터가 이미 멀어져 `TOO_FAR`로 거부됩니다 — `approach`가 0.4초씩 끊어 다시 겨누고 `hit`이 피해가 올 때까지 다시 때립니다.
- 시험하지 않은 것: 대상 접속 해제 때 다음 어그로로 넘어감, 부활이 깨우는 경로(부활 위치가 마을이라 원시 소켓으로 보기 어려움) — PIE에서 확인.

