# AGENTS.md

`AGENTS.md`는 모든 AI 에이전트(Claude Code·Codex 등)의 공통 규칙이고, Claude 전용 내용은 [CLAUDE.md](CLAUDE.md)에 둡니다.

## 프로젝트

JH_MMO는 자체 제작 MMORPG입니다. 서로 동기화돼야 하는 구성 요소 3개로 이루어지며, 공유 빌드 시스템 없이 각자 따로 빌드합니다.

- 하위 폴더의 `AGENTS.md`(`Server/`·`UEClient/JM/`·`Common/Protocol/`)는 그 영역의 규칙이므로 그 폴더를 다루기 전에 읽습니다.
- `Common/Protocol/` — 프로토콜(`.proto`)의 단일 진실 공급원입니다. 규칙은 [Common/Protocol/AGENTS.md](Common/Protocol/AGENTS.md), 재생성 절차는 `gen-packets` 스킬에 있습니다.
- `Tools/` — 개발 보조 스크립트입니다. 폴더별 용도와 새 스크립트를 둘 자리는 [Tools/README.md](Tools/README.md)에 있습니다.
- `Common/DataTable/` — 서버와 UE가 쓰는 데이터 표(CSV)의 원본입니다. 표마다 읽는 쪽은 [DataTables.md](Docs/Design/DataTables.md#테이블-목록)에 있습니다.

## 이 작업을 할 때 읽을 문서

지킬 규칙은 영역 `AGENTS.md`에, 구조와 그 이유는 `Docs/`에, 실행 절차는 `.agents/skills/`에 있습니다.

| 작업 | 먼저 읽을 문서 |
|---|---|
| 서버 코드 | [Server/AGENTS.md](Server/AGENTS.md)와 그 문서 지도의 [Docs/Server/](Docs/Server/) |
| 패킷 추가·`.proto` 수정 | [Common/Protocol/AGENTS.md](Common/Protocol/AGENTS.md), [Server/AGENTS.md](Server/AGENTS.md#패킷-추가), [gen-packets](.agents/skills/gen-packets/SKILL.md) 스킬 |
| 클라이언트 C++·에디터 에셋 | [UEClient/JM/AGENTS.md](UEClient/JM/AGENTS.md)와 [Docs/Client/](Docs/Client/), [ue-build](.agents/skills/ue-build/SKILL.md)·[editor-mcp](.agents/skills/editor-mcp/SKILL.md) 스킬 |
| 게임 규칙·수치·데이터 표 | [Docs/Design/](Docs/Design/) — 표 열의 뜻은 [DataTables.md](Docs/Design/DataTables.md), 수치 근거는 [Balance.md](Docs/Design/Balance.md) |
| 아트·장비 외형·외부 에셋 | [Docs/Art/](Docs/Art/) |
| 맵 제작 | [Docs/Design/World.md](Docs/Design/World.md), [world-build](.agents/skills/world-build/SKILL.md)·[nav-export](.agents/skills/nav-export/SKILL.md) 스킬 |
| 시험·성능 측정·PIE 확인 | [Docs/QA/Testing.md](Docs/QA/Testing.md), [load-test](.agents/skills/load-test/SKILL.md)·[run-server](.agents/skills/run-server/SKILL.md)·[pie-check](.agents/skills/pie-check/SKILL.md) 스킬 |
| 일정·큰 결정 | [Docs/Project/ROADMAP.md](Docs/Project/ROADMAP.md), [Docs/Project/Decisions.md](Docs/Project/Decisions.md) |

## 세 구성 요소를 가로지르는 규칙

- `.proto`를 고치면 반드시 `GanPackets.bat`으로 서버·UE 두 사본을 다시 만들고(`gen-packets` 스킬), 생성된 `.pb.h`·`.pb.cc`는 손으로 고치지 않습니다. 이유와 자동 검사는 [Common/Protocol/AGENTS.md](Common/Protocol/AGENTS.md)에 있습니다.
- 런타임 상태(위치·스탯·전투 결과·장비 상태)의 최종 권위는 서버에 있습니다. 내 캐릭터의 이동과 시전 표시는 클라이언트가 먼저 보이고 서버가 검증·보정하며([Decisions.md](Docs/Project/Decisions.md#이동은-클라이언트-예측과-서버-검증)), 그 밖에는 클라이언트가 서버 값을 반영만 합니다.
- 스탯·장비·스킬·이동·UI 수치는 `Common/DataTable/*.csv`에서 읽고 코드에 박지 않습니다. 서버와 UE가 함께 쓰는 값을 코드에 박으면 두 쪽이 어긋납니다.

## 문서

- 설계가 바뀌면 덧붙이지 않고 그 자리를 고쳐 씁니다. 경위는 커밋 메시지에만 남깁니다.
- 코드를 보면 알 수 있는 것(함수 이름 나열, 처리 순서, 구현 상세)은 문서에 쓰지 않습니다. 다만 무엇을 추가할 때 함께 고칠 곳처럼 코드로 알 수 없는 규칙은 이름이 들어가도 적습니다.
- 여러 영역에 걸치거나 되돌리기 어려운 큰 결정만 [Docs/Project/Decisions.md](Docs/Project/Decisions.md)에 적고, 작은 결정은 해당 문서의 그 자리에 고쳐 씁니다. 검증 기록 문서는 따로 만들지 않습니다.
- pre-commit 훅이 끊긴 링크, 스킬 짝, `AGENTS.md` 크기를 검사해 커밋을 막습니다. 커밋 전에 보려면 `python -I Tools/Docs/check_docs.py`를 실행합니다. 외부 주소와 링크 없이 글로만 적은 절 이름은 검사하지 않으므로, 절 이름을 바꾸면 그 이름을 직접 찾아 고칩니다.
- 문서에 없는 결정은 구현 전에 사용자에게 묻고, 정해지면 해당 문서에 먼저 고쳐 씁니다.

## 작업 절차

- 작업 전에 [Docs/Project/ROADMAP.md](Docs/Project/ROADMAP.md)에서 다음 미완료 항목을 확인하고 한 번에 한 항목만 진행하며, 상태가 바뀌면 바로 고칩니다. 범위가 크면 먼저 계획을 냅니다.
- 빌드·서버 실행·패킷 생성·내비메시·맵 제작·부하 시험 절차는 공용 스킬 `.agents/skills/`를 따릅니다. 스킬의 `name`·`description`을 바꾸면 `.claude/skills/`의 같은 이름 안내 파일도 함께 고칩니다.
- 작업은 대화·보고·커밋 메시지에서 ID 대신 작업 이름으로 부르고, 순서를 나열할 때도 이름으로 씁니다.
- 선택지를 낼 때는 지금 상태, 현업 방식, 포트폴리오 규모의 추천안, 각 안의 효과·비용·위험을 함께 적습니다. 검토를 요청받으면 비교표와 추천으로 답합니다.
- 외부 도구·라이브러리·MCP를 추천할 때는 스타·기여자 수·릴리스 이력·생성일 같은 성숙도 지표를 표로 보이고, 지표가 더 좋은 대안을 고르지 않은 이유와 검증이 부족한 부분의 보완책(소스 검토, 버전 고정, 되돌리기 방법)을 함께 적습니다.
- 성능 작업은 합격선 → 기준선 측정 → 원인 근거(프로파일) → 수정 → 같은 조건으로 재측정 순서로 하고, 측정 없이 고치지 않습니다.
- 교차 검토는 위험한 변경(스레드·객체 수명, 네트워크 코어, DB 커밋 경계, 패킷 호환, 아이템·골드 합계)에서 필요하다고 판단될 때만 합니다.

## git

- 개발은 `Jeonghoon` 브랜치 하나에서 하고, `main`은 마일스톤 끝에 병합하고 태그를 붙이는 안정판입니다. 시험 브랜치는 작업 이름을 영문 소문자와 하이픈으로 짓습니다(예: `monster-type`).
- 작업과 그 작업 때문에 바뀐 문서(ROADMAP 상태·완료 이력 포함)는 한 커밋에 담습니다. 나누면 작업만 되돌렸을 때 ROADMAP에 완료로 남습니다. 작업과 상관없는 문서 변경은 따로 커밋합니다.
- `git add -A`·`git add .`는 쓰지 않고, 내가 바꾼 경로만 이름으로 add합니다.
- 모르는 변경은 보고만 하고 되돌리거나 커밋하지 않습니다.
- `git checkout --`·`git restore`·`git clean`은 내가 덮어쓴 경로에만 씁니다.
- `git push`는 사용자가 지시할 때만 합니다. 저장소가 공개라 푸시하면 바로 공개됩니다.
- 외부 에이전트는 커밋·푸시하지 않고 요청문에 적힌 범위만 읽거나 고칩니다. 쓰기를 맡으면 지정된 git worktree 안에서만 씁니다.
- 소스 주석과 커밋 메시지는 한국어로 씁니다.

## 공유 실행 자원

- 시험 계정 Test1~4(`test-accounts`), UE 에디터의 에셋 수정·PIE(`ue-editor`), 시험 실행기 포트(`runner-ports`)는 한 담당만 씁니다. 잠금은 `Server/Saved/locks/<자원>.lock/`이며, 둘이 함께 쓰면 계정 상태·에셋·포트가 엉켜 시험 결과를 믿을 수 없습니다.
- 실행기 밖에서 쓸 때(Test 계정 서버 PIE, 에셋 수정 등)는 `bash Server/Tests/lock.sh hold <자원> "<목적>"`으로 잡고, 출력된 토큰으로 `release <자원> <토큰>` 합니다. `status`로 누가 쓰는지 봅니다.
- 잠금을 잡는 스크립트와 `lock.sh hold`에는 `JH_LOCK_OWNER="<에이전트> <작업 이름>"`을 붙입니다. 빠지면 `status`에 담당이 "셸"로만 나와 누가 잡았는지 알 수 없습니다.
- 별도 worktree에서 일할 때도 잠금은 메인 작업 폴더의 `Server/Tests/lock.sh`로 잡고 봅니다. 잠금 폴더는 스크립트가 있는 작업 트리마다 따로라, worktree에서 잡으면 다른 담당에게 보이지 않습니다. 시험 실행기도 자기 작업 트리의 잠금만 잡으므로, worktree에서 실행기를 돌릴 때는 먼저 메인 작업 폴더에서 같은 자원을 `hold`로 잡습니다.
- 담당이 사라진 잠금의 `force-release`는 사용자에게 확인한 뒤에만 합니다. 남의 서버 프로세스를 끄지 않습니다.
- 서버·봇·에디터처럼 오래 도는 프로세스는 에이전트의 셸 도구 아래에서(백그라운드 실행 포함) 띄우고 `Start-Process`·`cmd /c start`로 떼어 내지 않습니다. 떼어 내면 세션이 끝나도 남아 다음 빌드를 막습니다.
- 시험은 고정 계정 Test1~Test4(비밀번호 1234)로 하고, 시험마다 일회용 계정을 만들지 않습니다.

## 코드

- 새 코드는 `Docs/Server/CodingStyle.md`·`Docs/Client/CodingStyle.md`를 따르고, 거기에 없는 것은 같은 폴더의 기존 코드를 따릅니다.
- Python(`UEClient/JM/Content/Python/`의 `jm_kit`·`jm_mcp`, `Tools/`, 시험 스크립트)은 모듈·함수·변수를 `snake_case`로, 모듈 안에서만 쓰는 것을 `_` 접두로, 상수를 `UPPER_SNAKE`로 짓습니다.
- 코드 구조는 SOLID를 그대로 따르되, 한 가지를 바꿀 때 열어야 하는 곳이 적은지와 이름으로 찾을 수 있는지로 고릅니다. 사람이 읽고 고치기 쉽고 AI가 필요한 부분만 찾아 고칠 수 있어야 하기 때문입니다.
- 나누는 기준은 크기가 아니라 기능·책임입니다. 함수·클래스는 이름 한 줄로 말할 수 있는 한 가지 일만 하고, 다른 책임이 섞이면 짧아도 나누며 한 가지 일이면 길어도 둡니다. 줄 수 기준은 두지 않습니다.
- 호출하는 곳을 이름 검색으로 찾을 수 있어야 합니다. 문자열·매크로로 고르는 디스패치나 과한 템플릿은 새로 만들지 않습니다(패킷 등록표와 `PushJob(&RoomX::Fn)`은 그대로 씀).
- 인터페이스·가상 함수는 구현이 둘 이상이거나 시험에서 실제로 바꿔 끼울 때만 만듭니다. 서버의 `G` 접두 전역(`GRoomManager`·`GServerConfig` 등)과 클라이언트 `GetSubsystem<T>()`는 허용합니다.
- 부르는 곳이 없는 함수·멤버·파일은 지웁니다(외부 라이브러리 제외). 나중에 쓸 뼈대도 지금 쓰지 않으면 지우고 필요할 때 git 기록에서 되살립니다. 사용자가 보관하기로 정한 에셋은 그 결정을 따릅니다. UE 리플렉션 대상(`UFUNCTION`·`UPROPERTY`·`UCLASS`)은 에셋·ini에서도 쓰일 수 있으므로 지우기 전에 `Content`의 `.uasset`·`.umap`과 `Config/*.ini`에서 이름을 찾아봅니다.
- 기능 작업 중 규칙에 어긋난 기존 코드를 보면 그 작업에서 고치지 않고 ROADMAP 백로그에 한 줄 적습니다. 작업 범위가 커지지 않게 하기 위해서입니다.

## UI 문구

- UI 문구를 새로 쓰기 전에 [Docs/Design/UI.md](Docs/Design/UI.md)의 "문구 규칙"과 용어집을 봅니다.
