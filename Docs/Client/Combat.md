# 전투 표시

내 시전의 선반영과 서버 응답 처리, 조준과 범위 표시, 투사체 연출, 사망 연출, 몬스터와 보스 경고 표시를 다룹니다. 지킬 규칙은 [UEClient/JM/AGENTS.md](../../UEClient/JM/AGENTS.md)에 있고, 이 문서는 구조와 그 이유를 설명합니다.

판정·피해·사망과 몬스터 AI의 서버 처리는 [Docs/Server/Combat.md](../Server/Combat.md), 스킬과 몬스터 기획은 [Docs/Design/Combat.md](../Design/Combat.md)·[Docs/Design/MonsterAI.md](../Design/MonsterAI.md)에 있습니다.

## 내 시전

### 선반영

- 내 스킬·공격은 서버 답을 기다리지 않고 입력한 프레임에 시작합니다(몽타주·무기 꺼내기·쿨타임 표시·이동 잠금·방향 고정). 스킬 이펙트도 그때 예약하고 타격 시각에 보입니다.
- 피해·HP·사망·피격 연출은 서버 패킷이 와야 보입니다.
- 클라이언트는 사망·앞 동작 중(`AnimMs ÷ 재생 배율`)·쿨타임·응답 대기 중이면 시전을 보내지 않습니다.
  - 서버만 아는 상태(피격 경직, 무기 교체 잠금, 대상이 방금 죽음)는 거부로 받아 되돌립니다.

먼저 보이는 것을 추가할 때 되돌리는 코드를 함께 넣는 규칙은 [UEClient/JM/AGENTS.md](../../UEClient/JM/AGENTS.md#전투-표시)에 있습니다.

### 요청 순번과 응답

- `CS_ATTACK.seq`(1부터 증가)를 서버가 `SC_PLAYER_ATTACK.seq`(확정)나 `SC_ATTACK_RESULT.seq`(거부)로 돌려줍니다.
- 클라이언트는 응답을 기다리는 시전을 하나만 두고 응답 전에는 다음 시전을 보내지 않으며, 2초가 지나도 응답이 없으면 다음 시전을 시도할 때 대기를 풉니다.
- 순번이 있는 내 확정 패킷은 다시 재생하지 않습니다.
  - 서버가 장판 지점을 보정했으면 이펙트만 옮깁니다.
  - 다른 스킬로 확정했으면 먼저 시작한 것을 되돌리고 서버 값으로 재생합니다.
- 거부는 순번이 기다리는 시전과 같을 때만 처리합니다.
  - 먼저 재생한 그 몽타주만 멈추고 이펙트·쿨타임 표시·이동 잠금·방향 고정·범위 표시를 되돌립니다.
  - 꺼낸 무기는 되돌리지 않습니다. 등에 넣을 수 있는 무기는 넣기 타이머로 저절로 들어갑니다([Animation.md](Animation.md)).
  - `ATTACK_RESULT_ACTING`·`ATTACK_RESULT_COOLDOWN` 거부는 `remain_ms`로 로컬 시각을 서버에 맞춥니다.

### 이동 잠금

- 이동 잠금 동안 클라이언트는 이동 입력을 받지 않고 바로 멈춰 멈춘 자리를 서버에 알립니다. 서버는 잠금 동안 `ServerMoveLockSlackCm`까지만 받으므로 알리지 않으면 보정됩니다.

서버의 잠금 시간 계산은 [Docs/Server/Combat.md](../Server/Combat.md#이동-잠금)에 있습니다.

## 조준과 범위 표시

- 내 조준 상태는 클라이언트가 정합니다.
  - 들어가기 전에 사망·쿨타임·빈도를 검사합니다.
  - `AimMaxMs`를 넘기면 먼저 취소를 보냅니다.
- 서버의 해제는 순번이 지금 조준과 같을 때만 반영합니다. 순번을 보지 않으면 늦게 온 옛 해제가 새 조준을 끕니다.
- 범위 표시는 바닥 데칼(`M_SkillIndicator`)로, 조준 중 하늘색 테두리, 시전 뒤 타격 순간까지 주황으로 차오르며 내 시전에만 보입니다. 범위 안의 다른 캐릭터 몸에는 칠하지 않습니다.

서버의 조준 검증과 해제는 [Docs/Server/Combat.md](../Server/Combat.md#조준)에 있습니다.

## 투사체 연출

- 관통 투사체는 서버에서 `MaxTargets`명을 맞히면 멈춥니다([Docs/Server/Combat.md](../Server/Combat.md#피해와-판정)). 클라이언트 연출은 그 공격자의 같은 스킬 `SC_DAMAGE` 수를 세어 `MaxTargets`에 차면 멈춥니다.
  - 발사 타이머 전에 다 세면 발사하지 않습니다.
  - 가까운 거리와 프레임 끊김에서 명중 뒤에도 끝까지 날아가는 것을 막으려는 것입니다.

## 사망과 부활

- 플레이어는 사망하면(`SC_DEAD`) `BodyTable.DeathMontage`를 재생하고 끝 자세에서 멈추며, 부활하면(`SC_REVIVE`) 몽타주를 풀고 서버 위치로 순간이동합니다. 몬스터의 외형과 동작은 [몬스터 표시](#몬스터-표시)에 있습니다.

## 몬스터 표시

- `MonsterTable.AnimClass`가 비면 `BP_Npc`와 같은 뼈대(Rampage 계열)로 보고 `BP_Npc`의 기본 AnimBP와 캡슐을 그대로 두고 메시만 바꿉니다.
- `AnimClass`에 값이 있으면 캡슐을 메시 키에 맞추고 반경을 `BodyRadiusCm / Scale`로 둡니다. 몬스터별 AnimBP를 만들지 않는 규칙은 [UEClient/JM/AGENTS.md](../../UEClient/JM/AGENTS.md#애니메이션)에 있습니다.
- Rampage 몽타주는 `Content/Character/Rampage/`에 두고 슬롯은 `UpperBody`만 씁니다. `ABP_Rampage`에 그 슬롯만 있어 다른 슬롯은 재생되지 않습니다.
  - 판정 시각은 `ExportSkillTiming.bat`이 씁니다.
- 몬스터의 발 높이는 서버 z가 아니라 클라이언트 지면에 맞춥니다. 서버 z는 내비메시 높이라 지형보다 높아([Server/World.md](../Server/World.md)) 그대로 세우면 떠 보입니다.
  - 이동 컴포넌트가 캡슐을 세우는 높이와 같게 맞춥니다. 다르면 둘이 서로 당겨 서 있는 몬스터가 떱니다.
  - 지면을 찾지 못하면 서버 z를 쓰고, `ObjectInfo`에는 서버 값을 그대로 둡니다.
- 원격 캐릭터는 한 프레임 이동량에 따라잡기 속도 상한([ControlCamera.md](ControlCamera.md#원격-캐릭터))이 있으므로, 돌진 시간 동안은 이 제한을 풀고 지면을 따라 끝점까지 옮깁니다. 풀지 않으면 돌진이 끝점에 못 미친 채 뒤따라옵니다.

## 보스 경고 표시

- 경고 데칼은 내 범위 표시 머티리얼의 자식(`MI_TelegraphIndicator`, 빨강)으로 모양마다 데칼 하나를 둡니다.
  - `SC_MONSTER_ATTACK`의 `telegraph_ms` 동안 Fill이 0에서 1로 차오르고, 판정 순간 꽉 찬 모습을 0.15초 보인 뒤 사라집니다.
  - 지면 높이는 지점마다 라인 트레이스로 잡습니다.
  - 돌진 경고는 화면의 몸이 아니라 서버가 마지막으로 보낸 시전자 위치에서 시작합니다. 화면의 몸은 보간 때문에 뒤처져 있어, 몸에서 그리면 서버 판정 자리와 어긋납니다.
- 몬스터 경고 몽타주는 `TelegraphMs − HitDelayMs` 뒤에 재생해 타격이 경고 끝에 오게 합니다.
  - 타이머가 시전자를 id로 다시 찾아 그사이 죽었거나 사라졌으면 건너뜁니다.
  - 죽음·사라짐은 경고 데칼도 지웁니다.
- 보스 단계 알림 문구는 `MonsterPhaseTable.NoticeText`이고, `SC_BOSS_PHASE`를 받으면 화면 알림으로 띄웁니다.
- 서버 없는 몬스터 미리보기(`ATestPlayer`)는 서버의 경고 칸 규칙을 옮겨 클라이언트가 만듭니다.
  - Spread는 `TestLevel`에 나뿐이라 첫 장판은 내 발밑에, 나머지는 그 둘레에 둡니다.
  - 돌진 끝은 `WorldStatic` 라인 트레이스에서 몸 반경을 뺀 곳입니다.
  - 재생은 실제 수신과 같은 함수를 같은 순서로 부릅니다.

서버의 경고 패턴 판정은 [Docs/Server/Combat.md](../Server/Combat.md#경고-패턴)에 있고, 서버나 수신 분기를 바꿀 때 미리보기도 함께 고치는 규칙은 [UEClient/JM/AGENTS.md](../../UEClient/JM/AGENTS.md#전투-표시)에 있습니다. 미리보기 명령 사용법은 `pie-check` 스킬([SKILL.md](../../.agents/skills/pie-check/SKILL.md))에 있습니다.
