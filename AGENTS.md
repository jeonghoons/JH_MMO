# AGENTS.md

이 저장소에서 일하는 모든 AI 에이전트(Claude Code·Codex 등)의 공통 규칙입니다. Claude 전용 내용은 [CLAUDE.md](CLAUDE.md)에 있습니다.

## 프로젝트 개요

JH_MMO는 자체 제작 MMORPG입니다. 서로 동기화돼야 하는 구성 요소 3개로 이루어지며, 공유 빌드 시스템 없이 각자 따로 빌드합니다.

- `Server/` — IOCP 기반 C++ 게임 서버(`Server.sln`). 규칙·함정은 [Server/CLAUDE.md](Server/CLAUDE.md)
- `UEClient/JM/` — 언리얼 엔진 5.8 클라이언트(`JM.uproject`). 규칙·함정은 [UEClient/JM/CLAUDE.md](UEClient/JM/CLAUDE.md)
- `Common/Protocol/` — 프로토콜(`.proto`)의 단일 진실 공급원. 절차는 [Common/Protocol/CLAUDE.md](Common/Protocol/CLAUDE.md)
- `Common/DataTable/` — 서버와 UE가 함께 읽는 CSV

하위 폴더의 `CLAUDE.md`는 그 영역의 규칙이므로, 그 폴더를 다루기 전에 읽습니다.

## 세 구성 요소를 가로지르는 규칙

- `.proto`를 고쳤다면 반드시 [Common/Protocol/CLAUDE.md](Common/Protocol/CLAUDE.md) 절차대로 `GanPackets.bat`을 실행합니다. 빠뜨리면 서버와 클라이언트 프로토콜이 조용히 어긋납니다. 생성된 파일은 손으로 고치지 않습니다.
- 런타임 상태는 서버가 권위를 가집니다. 위치·스탯·전투 결과·장비 상태는 서버가 계산해 보내고, 클라이언트는 반영만 합니다.
- 스탯·장비·스킬·이동·UI 수치는 `Common/DataTable/*.csv`에서 읽고 코드에 박지 않습니다. 서버도 같은 CSV를 읽습니다.

## 문서

- [Docs/ROADMAP.md](Docs/ROADMAP.md) — 현재 위치와 다음 작업. "완료 이력"은 필요할 때만 읽습니다.
- `Docs/DESIGN_*.md` — 기능별 설계. 데이터 규약은 [Docs/DESIGN_DATA.md](Docs/DESIGN_DATA.md), 맵 용어는 [Docs/DESIGN_WORLD.md](Docs/DESIGN_WORLD.md) §0입니다.
- [Docs/SERVER_INTERNALS.md](Docs/SERVER_INTERNALS.md)·[Docs/CLIENT_INTERNALS.md](Docs/CLIENT_INTERNALS.md) — 서버·클라이언트 공통 기반
- [Docs/CODING_STYLE.md](Docs/CODING_STYLE.md) — 이름 짓기와 코드 나누기
- [Docs/ExternalAssets.md](Docs/ExternalAssets.md) — 외부 에셋 설치

**문서 쓰는 규칙**
- 설계가 바뀌면 덧붙이지 않고 그 자리를 고쳐 씁니다. 경위는 커밋 메시지에만 남깁니다.
- 코드를 보면 알 수 있는 것(함수 이름, 처리 순서, 구현 상세)은 쓰지 않습니다. 규칙과 그 이유만 둡니다.
- 결정 로그나 검증 기록 문서를 따로 만들지 않습니다.

## 작업 절차

1. 작업 전에 ROADMAP에서 다음 미완료 항목을 확인하고, 한 번에 한 항목만 진행합니다. 범위가 크면 먼저 계획을 냅니다.
2. 문서에 없는 결정이 필요하면 구현 전에 사용자에게 추천안과 함께 묻습니다. 정해지면 해당 설계 문서를 고칩니다.
3. ROADMAP 항목 상태는 `[예정]`·`[진행]`·`[확인 대기]`·`[완료]`·`[보류]`·`[폐기]`로 적습니다. 완료되면 한 줄로 줄여 "완료 이력"으로 옮깁니다.
4. 사용자가 요청하지 않은 파일 수정·삭제는 하지 않습니다.
5. **같은 작업 트리에서 다른 세션·에이전트가 동시에 일합니다.**
   - `git add -A`·`git add .`는 쓰지 않습니다. 내가 바꾼 경로만 이름으로 add합니다.
   - 모르는 변경은 보고만 하고 되돌리거나 커밋하지 않습니다.
   - 커밋은 사용자가 요청할 때만, ROADMAP 항목당 1개로 합니다. `git push`도 사용자가 지시할 때만 합니다.
   - 외부 에이전트는 커밋·푸시하지 않고, 요청문에 적힌 범위만 읽거나 고칩니다. 쓰기를 맡으면 지정된 git worktree 안에서만 씁니다.
6. **공유 실행 자원은 한 담당만 씁니다.**
   - 대상: 시험 계정 Test1~4(`test-accounts`), UE 에디터의 에셋 수정·PIE(`ue-editor`), 시험 실행기 포트(`runner-ports`). 잠금은 `Server/Saved/locks/<자원>.lock/`입니다.
   - 시험 실행기(`Server/Tests/Integration/regress.sh`·`monster_ai.sh`, `Server/Tests/Load/load.sh`)는 스스로 잠금을 잡고 풉니다.
   - 그 밖의 사용은 `bash Server/Tests/lock.sh hold <자원> "<목적>"`으로 잡고, 출력된 토큰으로 `release <자원> <토큰>` 합니다. `status`로 누가 쓰는지 봅니다.
   - 담당이 사라진 잠금의 `force-release`는 사용자에게 확인한 뒤에만 합니다. 남의 서버 프로세스를 끄지 않습니다.
7. 교차 검토는 위험한 변경(스레드·객체 수명, DB 커밋 경계, 패킷 호환, 아이템·골드 합계)에서 필요하다고 판단될 때만 합니다.

## 공통 기준

- **시험 계정**: 고정 계정 Test1~Test4(비밀번호 1234)만 씁니다. 회귀 실행기는 끝나면 계정을 고정 상태로 되돌리므로, 돌리기 전에 상태를 조회해 둡니다.
- **수치**: 포트폴리오용이라 쉬운 숫자를 씁니다(HP +100/레벨, 공격력 10 단위 등).
- **UI 문구**: 괄호 설명·가운뎃점 이어 붙이기를 쓰지 않습니다. 제목·라벨은 이름만, 한 줄에 정보 하나, 알림은 문장 + 마침표, 버튼은 짧은 명사형입니다. 개발 용어(서버 오류·요청·인스턴스)는 보이지 않습니다. 용어집은 [Docs/DESIGN_UI.md](Docs/DESIGN_UI.md) "문구 규칙"입니다.
- **성능 작업**: 기준 → 측정 → 수정 → 재측정. 측정 없이 고치지 않습니다.
  - 서버 합격선: 틱 지연 p99 20ms 이하, 핑 p99 50ms 이하, 서버 CPU 90% 이하.
  - 클라이언트 합격선: 20명이 보이는 화면에서 평균 60fps 이상, 하위 1% 45fps 이상(PIE 1920×1080, 수직 동기 끔, 30초 구간).
  - 서버와 봇을 한 PC에서 돌린 측정이면 결과에 그 사실을 밝힙니다.
  - 측정 원자료와 봇 패키지 zip은 공개 게시하지 않습니다.
- **사용자에게 보이는 글**: 한국어로 쓰고, 작업은 ID보다 이름으로 부르며, 선택지는 현업 방식·효과·비용과 함께 냅니다.
- **환경 함정**: `python`이 "Python"만 찍으면 WindowsApps 별칭 문제입니다. `which -a python`으로 먼저 확인합니다.
- 소스 주석과 커밋 메시지는 한국어로 씁니다.
