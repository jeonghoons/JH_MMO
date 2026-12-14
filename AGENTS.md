# AGENTS.md

이 저장소에서 일하는 **모든 AI 에이전트(Claude Code·Codex 등)의 공통 규칙**입니다. Claude 전용 내용(에디터 MCP·스킬·서브에이전트)은 [CLAUDE.md](CLAUDE.md)에 있습니다. 협업 방식(역할·모델 배정·검토 기준·기록)은 [Docs/AI_COLLABORATION_PLAN.md](Docs/AI_COLLABORATION_PLAN.md)를 따릅니다(D-341).

## 프로젝트 개요

JH_MMO는 자체 제작 MMORPG 게임 프로젝트입니다. 서로 동기화 상태를 유지해야 하는 최상위 구성 요소 3개로 이루어져 있습니다. `Common/DataTable/`은 서버와 UE가 함께 읽는 데이터 테이블 위치입니다(아래 "데이터 기반 규칙").

- `Server/` — IOCP 기반 네이티브 C++ 게임 서버(`Server.sln`). 규칙·함정은 [Server/CLAUDE.md](Server/CLAUDE.md)
- `UEClient/JM/` — 언리얼 엔진 5.8 클라이언트 프로젝트(`JM.uproject`). 규칙·함정은 [UEClient/JM/CLAUDE.md](UEClient/JM/CLAUDE.md)
- `Common/Protocol/` — 네트워크 프로토콜(Protobuf `.proto`)의 단일 진실 공급원(source of truth). 코드를 생성한 뒤 `Server`와 `UEClient` 양쪽에 복사합니다. 절차는 [Common/Protocol/CLAUDE.md](Common/Protocol/CLAUDE.md)

세 구성 요소는 공유 빌드 시스템이 없고, 각각 독립적인 툴체인으로 빌드합니다. 하위 폴더의 `CLAUDE.md`는 에이전트 종류와 상관없이 그 영역의 규칙이므로, 그 폴더를 다루기 전에 읽습니다.

## 세 구성 요소를 모두 가로지르는 규칙

- **`.proto` 파일을 수정했다면 반드시 [Common/Protocol/CLAUDE.md](Common/Protocol/CLAUDE.md)의 절차대로 `GanPackets.bat`을 실행**합니다.
  - 생성된 `.pb.h`/`.pb.cc`는 `Server`와 `UEClient` 양쪽에 자동 복사됩니다. 재생성을 빠뜨리면 서버-클라이언트 프로토콜이 조용히 어긋납니다(silent desync).
  - 생성된 파일은 절대 손으로 수정하지 않습니다.
- 새 패킷을 추가하는 전체 흐름(Enum → Protocol → 코드 생성 → 서버 핸들러 → 클라이언트 핸들러)은 [Common/Protocol/CLAUDE.md](Common/Protocol/CLAUDE.md)에 있습니다.
- **런타임 상태 동기화는 항상 서버가 권위(authority)를 가집니다.**
  - 위치, 스탯, 전투 결과, 장비 상태는 서버에서 계산해 `ObjectInfo`/`SC_*` 패킷으로 클라이언트에 전달합니다.
  - 클라이언트는 그 값을 반영할 뿐 직접 계산하지 않습니다.

## 문서 (작업 전에 읽는 순서)

1. [Docs/ROADMAP.md](Docs/ROADMAP.md) — **현재 위치와 다음 작업**, 완료 기준. 맨 아래 "완료 이력"은 필요할 때만 읽습니다.
2. 해당 작업의 설계 문서(아래 "설계 문서" 목록, 데이터 규약은 [Docs/DESIGN_DATA.md](Docs/DESIGN_DATA.md))
   - 이미 구현된 기능의 상세는 그 문서의 "구현 메모" 절에 있습니다.
   - 서버·클라이언트 공통 기반의 상세는 [Docs/SERVER_INTERNALS.md](Docs/SERVER_INTERNALS.md)·[Docs/CLIENT_INTERNALS.md](Docs/CLIENT_INTERNALS.md)에 있습니다. 하위 CLAUDE.md에는 규칙·함정만 둡니다(D-333).
3. [Docs/DECISIONS_CURRENT.md](Docs/DECISIONS_CURRENT.md) — **지금 유효한 결정**만 주제별 한 줄(`D-NNN`)로 둡니다. 경위·번복 이력이 필요할 때만 원본 로그 [Docs/DECISIONS.md](Docs/DECISIONS.md)를 날짜·ID로 찾아 읽습니다(원본은 지우지 않고 추가만 함).
4. 이름을 짓거나 코드를 나눌 때는 [Docs/CODING_STYLE.md](Docs/CODING_STYLE.md)를 봅니다.
   - 서버·클라이언트·에셋·Python 명명 규약(CC11, D-331)
   - 쓰지 않는 코드는 지웁니다.
   - 구조 규칙(§6): SOLID 대신 읽기 쉬움·AI 작업 효율, 나누기는 책임 기준(D-340)
5. 외부 에셋 설치는 [Docs/ExternalAssets.md](Docs/ExternalAssets.md)
6. 검증 기록 [Docs/TESTING.md](Docs/TESTING.md)는 통째로 읽지 않습니다. 맨 위 "읽는 법"대로 필요한 행만 찾아 읽습니다.

## 작업 절차 규칙

1. 작업 시작 전 ROADMAP에서 현재 Phase와 다음 미완료 항목을 확인합니다.
2. **한 번에 하나의 ROADMAP 항목 단위**만 진행합니다. 범위가 크면 먼저 계획을 제시합니다.
3. 문서에 없는 결정이 필요하면 구현 전에 사용자에게 묻습니다. 확실하지 않으면 스스로 정하지 말고 추천안과 함께 묻습니다.
   - 확정되면 원본 `Docs/DECISIONS.md` 표 끝에 행을 추가하고, `Docs/DECISIONS_CURRENT.md`에도 같은 번호(`D-NNN`)로 한 줄을 넣습니다.
   - 기존 결정을 바꾸면 요약의 해당 줄을 고치거나 빼고, 원본에는 새 행으로 남깁니다.
4. ROADMAP 항목의 상태는 `[예정]`·`[진행]`·`[확인 대기]`·`[완료]`·`[보류]`·`[폐기]` + (이유 또는 비고)로 표기합니다.
   - 항목에 적힌 완료 기준(빌드 성공 + 적힌 확인)을 충족하면 `[완료]`로 바꾸고, 한 줄로 줄여 맨 아래 "완료 이력"으로 옮깁니다.
   - 사용자 확인만 남았으면 `[확인 대기]`로 두고, 누가·언제 확인하는지 함께 적습니다.
5. 사용자가 요청하지 않은 파일 수정/삭제는 하지 않습니다.
6. **같은 작업 트리에서 다른 세션·에이전트가 동시에 일합니다.**
   - `git add -A`·`git add .`는 쓰지 않습니다. 내가 바꾼 경로만 이름으로 add합니다.
   - 모르는 변경은 보고만 하고 되돌리거나 커밋하지 않습니다.
   - 커밋은 사용자가 요청할 때만, ROADMAP 항목당 1개로 합니다(서버·클라이언트·시험·문서로 나누지 않음).
   - 외부 에이전트는 커밋·푸시하지 않습니다.
7. **공유 실행 자원은 한 담당만 씁니다**(D-341).
   - 대상: 시험 계정 Test1~4(`test-accounts`), UE 에디터의 에셋 수정·PIE(`ue-editor`), 시험 실행기 포트(`runner-ports`). 잠금은 `Server/Saved/locks/<자원>.lock/`입니다.
   - 시험 실행기(`Server/Tests/Integration/regress.sh`·`monster_ai.sh`, `Server/Tests/Load/load.sh`)는 스스로 잠금을 잡고 끝나면 풉니다.
   - 그 밖의 사용(PIE·에디터 작업)은 `bash Server/Tests/lock.sh hold <자원> "<목적>"`으로 잡습니다. 출력된 토큰으로 `release <자원> <토큰>` 해서 풉니다. `status`로 누가 쓰는지 봅니다.
   - 담당이 사라진 잠금을 `force-release`하는 것은 사용자에게 확인한 뒤에만 합니다.
   - 잠겨 있으면 기다리거나 사용자에게 알립니다. **남의 서버 프로세스를 끄지 않습니다.**
8. **역할 경계**
   - UE 에디터 조작(`Content/` 애셋)과 빌드·시험 실행은 총괄 Claude가 맡습니다.
   - 외부 에이전트는 요청문에 적힌 범위만 읽거나 고칩니다. 쓰기를 맡으면 지정된 git worktree 안에서만 씁니다.

## 공통 작업 기준

- **시험 계정**
  - 시험은 고정 계정 Test1~Test4(비밀번호 1234)로 합니다. 일회용 계정은 만들지 않습니다.
  - 회귀 실행기는 끝나면 계정을 고정 상태로 되돌립니다. 돌리기 전에 상태를 조회해 둡니다.
- **수치**: 포트폴리오용이므로 쉬운 숫자를 씁니다(HP +100/레벨, 공격력 10 단위 등). 목표 플레이 시간에서 거꾸로 계산하지 않되, 근거 분석은 남깁니다.
- **UI 문구**: 괄호 설명을 넣지 않습니다. 설명은 빼고 상태만 `" · 상태"` 꼴로 씁니다. 숫자·디버그 출력은 예외입니다.
- **성능 작업**: 기준 → 측정 → 수정 → 재측정. 측정 없이 고치지 않습니다.
- **사용자에게 보이는 글**
  - 한국어로 씁니다.
  - 작업은 ID(GP2)보다 이름("몬스터 AI 유형")으로 부릅니다.
  - 선택지는 현업 방식·현실안·효과/비용과 함께 냅니다.
- **환경 함정**: `python`이 "Python"만 찍으면 WindowsApps 별칭 문제입니다. `which -a python`으로 먼저 확인합니다.

## 검토 답변 형식 (교차 검토를 맡았을 때)

- 형식: `판정(반영 전 수정 / 개선 제안 / 확인 필요) → 파일:줄 → 발생 조건 → 사용자나 상태에 미치는 영향 → 확인 방법`
- 기존 결함이면 이번 변경이 그것을 만들었는지, 악화했는지 밝힙니다.
- 근거가 부족하면 가설로 남깁니다.
- 막는 지적이 없어도 실행하지 못한 검증을 적습니다.
- 반박을 받으면 근거를 보고 유지·철회를 밝힙니다.

## 데이터 기반 규칙

- 스탯, 장비/무기, 스킬, 이동, UI 수치는 `Common/DataTable/*.csv`(UE에서는 DataTable)에서 읽으며 코드에 하드코딩하지 않습니다.
- 서버도 같은 CSV를 읽어야 하며, 수치의 권위는 서버입니다.

## 설계 문서

진행 중인 기능 설계는 `Docs/`에 별도로 기록합니다. 완료된 구현이 아니라 목표 아키텍처이며, 마이그레이션 순서는 문서에 명시된 범위 안에서만 정해져 있습니다.

- [Docs/DESIGN_CHARACTER_EQUIPMENT.md](Docs/DESIGN_CHARACTER_EQUIPMENT.md) — 매니퀸 공용 스켈레톤 모듈형 플레이어(체형 MALE/FEMALE, 직업 없음), 슬롯 7개(보조손 방패 포함)·몸 부위 숨김, ItemTable, 서버 권위 장착 흐름(`CS_/SC_CHANGE_EQUIP`), 기존 Paragon 플레이어 자산의 처리.
- [Docs/DESIGN_ITEMS_TRADE.md](Docs/DESIGN_ITEMS_TRADE.md) — 아이템 인스턴스(`Player_Item`, DB 성공 뒤 메모리 반영), 인벤토리, DropTable·드랍·줍기·버리기, 소비 아이템·액티브 칸, 골드, 중복 접속 차단, 1:1 거래 상태, 경매장(즉시 구매·수령함), 패킷 번호 배정 (A3.1, 구현은 A3.2 이후).
- [Docs/DESIGN_ART_CONCEPT.md](Docs/DESIGN_ART_CONCEPT.md) — 반실사 중세 판타지(베이스 바디 키트 기준, 디자인은 자체 제작), 천/가죽/판금 티어, 슬롯 예산, 아이콘·VARCO 제작 기준 (Phase MC).
- [Docs/DESIGN_ANIMATION.md](Docs/DESIGN_ANIMATION.md) — 공용 `ABP_PlayerBase` + 무기 타입별 Animation Layer(`ALI_Weapon`), 공격 타이밍은 AnimNotify(연출 전용), 비전투 시 무기 등에 메기.
- [Docs/DESIGN_COMBAT_SKILL.md](Docs/DESIGN_COMBAT_SKILL.md) — 스킬을 무기 타입(Unarmed/Sword/Bow)에 종속, 피해 공식, 타겟팅 타입(Targeted/NonTargeted), 크로스헤어 조준 입력 설계.
- [Docs/DESIGN_BALANCE.md](Docs/DESIGN_BALANCE.md) — 성장(레벨 1~30 경험치·스탯·MP)·장비 00~03 능력치·양손검·소비/전리품·몬스터·드랍·아이템 ID 규칙·Q1 퀘스트 수치(IT1). 수치는 쉬운 숫자(포트폴리오용, 목표 플레이 시간 없음)로 `Tools/Balance/balance.py` 맨 위에 두고 스크립트가 전투 감각을 검사, 표는 `Tools/Balance/preview/`.
- [Docs/DESIGN_MONSTER_AI.md](Docs/DESIGN_MONSTER_AI.md) — 몬스터 AI(FSM + 데이터: 원거리·무리 호출·피해 누적 어그로)와 보스 패턴(경고 장판·돌진·HP 단계), 몬스터 스킬 표 세 겹(`SkillTable`·`MonsterSkillTable`·`MonsterPhaseTable`), `SC_PLAYER_ATTACK`/`SC_MONSTER_ATTACK` 분리 (GP2·GP3).
- [Docs/DESIGN_WORLD.md](Docs/DESIGN_WORLD.md) — **용어(§0: 대륙·맵(= 지역)·레벨·채널·인스턴스·Room — 맵·월드 이야기를 할 때는 이 뜻으로 씀)**, 대륙 레벨(한 변 약 500m Landscape: 아래 가운데 큰 마을 + 사방 사냥터 + 좌상단 던전 입구 + 우상단 정거장 — §15, 처음 설계는 300m)·파티별 인스턴스 던전·스폰 배치, 맵 크기 근거, 제작 순서(L2a~L2f — 맵 제작 중에는 서버 시험 없음), 서버 연결(지형 내보내기·내비메시) 계획.

## 언어

- 이 저장소의 소스 코드 주석과 커밋 메시지는 한국어로 작성된 경우가 많습니다.
- 기존 파일을 수정할 때는 그 파일의 언어(한국어 주석)에 맞춰 작성합니다.
