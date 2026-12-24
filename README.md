# JH_MMO

[![server-ci](https://github.com/jeonghoons/JH_MMO/actions/workflows/server-ci.yml/badge.svg?branch=Jeonghoon)](https://github.com/jeonghoons/JH_MMO/actions/workflows/server-ci.yml)

AI(Claude Code)와 혼자 만든 포트폴리오 MMORPG로, 자체 C++ IOCP 게임 서버와 Unreal Engine 5.8 클라이언트로 이루어집니다. 몬스터 사냥 → 아이템 드랍 → 유저 거래 → 동접 시험으로 이어지는 흐름으로 서버·클라이언트 구조를 보여 줍니다.

- 구현 기능은 몬스터 전투, 장비·인벤토리, 1:1 거래, 경매장, 파티 던전, 상점 NPC입니다.
- 서버·클라이언트·DB·부하 시험 봇·장비/소품 에셋을 1인 제작했습니다.

## 설계 원칙

- **서버 권위**: 위치·스탯·전투 결과·장비·아이템의 최종 권위는 서버입니다. 내 캐릭터의 이동과 시전 표시는 클라이언트가 먼저 보이고 서버가 검증·보정합니다.
- **데이터 기반**: 스탯·장비·스킬·몬스터·드랍 수치는 `Common/DataTable/*.csv` 한 벌이 원본이고, 서버와 UE가 각자 필요한 표를 읽습니다.
- **아이템 정합**: 아이템과 골드의 변경은 DB 트랜잭션에서 확정한 뒤에만 서버 메모리와 클라이언트에 반영해, 강제 종료에도 복제나 손실이 생기지 않습니다([`Server/AGENTS.md`](Server/AGENTS.md#아이템골드)).

이 원칙을 지키는 작업 규칙은 [`AGENTS.md`](AGENTS.md)에, 되돌리기 어려운 큰 결정은 [`Docs/Project/Decisions.md`](Docs/Project/Decisions.md)에 있습니다.

## 폴더 구조

| 경로 | 내용 |
|---|---|
| [`Server/`](Server/) | `ServerCore`(IOCP·세션·JobQueue), `GameServer`, `DummyClient`(부하 시험 봇), `NavGenerator`(Recast 내비메시) |
| [`UEClient/JM/`](UEClient/JM/) | UE 5.8 클라이언트(`JM.uproject`) |
| [`Common/Protocol/`](Common/Protocol/) | `.proto` 원본이며 생성 코드는 서버·클라이언트로 복사됩니다 |
| [`Common/DataTable/`](Common/DataTable/) | 서버와 UE가 쓰는 데이터 표(CSV)의 원본 |
| [`Docs/`](Docs/) | 로드맵·결정(Project), 기획(Design), 서버·클라이언트 구현(Server·Client), 아트(Art), 시험(QA) 문서 |
| [`Tools/`](Tools/) | 설치, 밸런스 검사, 맵 내보내기, 에디터 연결, 봇 배포, 에셋 제작 보조 스크립트([폴더별 용도](Tools/README.md)) |

## 빌드와 실행

1. 처음 한 번과 `Server/vcpkg.json`의 protobuf 버전을 바꾼 뒤에는 저장소 최상위에서 아래 명령을 실행합니다. vcpkg(Visual Studio 2022의 'C++용 vcpkg 패키지 관리자' 구성 요소 또는 `VCPKG_ROOT`)가 protobuf를 받아 서버(`Server/vcpkg_installed/`)와 UE(`UEClient/JM/Source/ProtobufCore/`)에 같은 버전으로 둡니다.

   ```powershell
   powershell -NoProfile -ExecutionPolicy Bypass -File Tools\Setup\setup_deps.ps1
   ```

2. 새로 받은 저장소에서는 `git config core.hooksPath .githooks`를 한 번 실행해 pre-commit 훅을 켭니다. 1번 스크립트를 돌렸다면 이미 켜져 있습니다.
3. DB는 SQL Server Express(`.\SQLEXPRESS`)와 ODBC Driver 17이 필요합니다. `Server/Database/schema.sql`로 `GameServer` DB를 만들고, 기본 연결은 Windows 통합 인증이라 비밀번호가 없습니다.
4. 서버는 Visual Studio 2022에서 `Server/Server.sln`을 x64로 빌드합니다.
5. 클라이언트는 `UEClient/JM/JM.uproject`를 Unreal Engine 5.8로 엽니다.

일부 외부 에셋(Fab 팩)은 용량·라이선스 때문에 저장소에 없고, 목록은 [`Docs/Art/ExternalAssets.md`](Docs/Art/ExternalAssets.md)에 있습니다.

서버 실행과 시험 절차는 [`.agents/skills/`](.agents/skills/)의 `run-server`·`load-test` 스킬에, 시험 기준은 [`Docs/QA/Testing.md`](Docs/QA/Testing.md)에 있습니다.

## 문서

지킬 규칙은 영역마다 `AGENTS.md`에, 구조와 그 이유는 `Docs/`에 있습니다.

| 역할 | 문서 | 다루는 것 |
|---|---|---|
| 공통 | [`AGENTS.md`](AGENTS.md), [`CLAUDE.md`](CLAUDE.md) | 모든 AI 에이전트의 공통 규칙과 작업 절차, Claude 전용 규칙 |
| 일정·결정 | [`Docs/Project/ROADMAP.md`](Docs/Project/ROADMAP.md), [`Docs/Project/Decisions.md`](Docs/Project/Decisions.md) | 진행 순서와 백로그, 여러 영역에 걸친 큰 결정 |
| 기획 | [`Docs/Design/`](Docs/Design/) | 전투, 몬스터 AI, 아이템과 거래, 파티와 던전, 월드, 조작과 카메라, 캐릭터와 장비, 밸런스, UI, 데이터 표 |
| 서버 | [`Server/AGENTS.md`](Server/AGENTS.md) | 서버에서 지킬 규칙과 함정 |
| | [`Docs/Server/`](Docs/Server/) | 서버 구조와 기능별 구현, 코딩 규칙 |
| 프로토콜 | [`Common/Protocol/AGENTS.md`](Common/Protocol/AGENTS.md) | `.proto`와 생성 코드 규칙 |
| 클라이언트 | [`UEClient/JM/AGENTS.md`](UEClient/JM/AGENTS.md) | 클라이언트 코드와 에디터 작업에서 지킬 규칙과 함정 |
| | [`Docs/Client/`](Docs/Client/) | 클라이언트 구조와 기능별 구현, 애니메이션, 코딩 규칙 |
| 아트 | [`Docs/Art/`](Docs/Art/) | [아트 컨셉](Docs/Art/ArtConcept.md), [에셋 이름과 폴더](Docs/Art/AssetNaming.md), [외부 에셋](Docs/Art/ExternalAssets.md), [VARCO 모듈러 갑옷 제작](Docs/Art/VarcoArmor.md) |
| 시험 | [`Docs/QA/Testing.md`](Docs/QA/Testing.md) | 시험 종류, 완료 기준과 성능 합격선, 시험 계정, PIE 확인 기준 |
| 반복 절차 | [`.agents/skills/`](.agents/skills/) | 빌드, 서버 실행, 패킷 생성, 부하 시험, 맵 제작 |

## 개발 도구

사람이 항목과 합격 기준을 정하고 결과를 판정하며, AI가 계획·구현·시험을 맡습니다.

- [`AGENTS.md`](AGENTS.md)는 모든 AI 세션이, [`CLAUDE.md`](CLAUDE.md)는 Claude가 먼저 읽는 작업 규칙입니다(하위 폴더별 `AGENTS.md` 포함).
- [`.agents/skills/`](.agents/skills/)는 빌드, 서버 실행, 패킷 생성, 부하 시험, 맵 제작 같은 반복 절차를 담습니다.
- [`Docs/Project/ROADMAP.md`](Docs/Project/ROADMAP.md)는 한 번에 한 항목씩, 완료 기준과 함께 진행합니다.
- [`.githooks/`](.githooks/)는 `.proto`를 고치고 생성 코드를 다시 만들지 않은 커밋과, 문서 링크가 끊기거나 스킬 짝이 맞지 않는 커밋을 막는 pre-commit 훅입니다. 켜는 방법은 [빌드와 실행](#빌드와-실행) 2번에 있습니다.
