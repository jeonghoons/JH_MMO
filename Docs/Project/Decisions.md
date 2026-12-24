# 큰 결정

여러 영역에 걸치거나 되돌리기 어려운 결정만 적습니다. 작은 결정은 해당 문서의 그 자리에 고쳐 씁니다.

결정 하나를 절 하나로 쓰고, 절마다 아래 항목을 둡니다.

- 날짜
- 상태: 유효 또는 대체됨. 대체됨이면 바꾼 결정의 절로 링크합니다.
- 배경
- 결정
- 이유
- 버린 대안
- 영향받는 문서

## 자체 IOCP 게임 서버와 Protobuf 프로토콜

- 날짜: 2026-06(프로젝트 시작, protobuf 버전과 UE 생성 코드 위치는 2026-11-30)
- 상태: 유효
- 배경: 서버·클라이언트 구조를 보여 주는 포트폴리오 MMORPG이고, 위치·전투·아이템 같은 런타임 상태는 서버가 권위를 가집니다.
- 결정
  - 게임 서버는 UE 네트워크(데디케이티드 서버·리플리케이션)를 쓰지 않고 C++ IOCP 서버(`ServerCore`·`GameServer`)로 직접 만듭니다.
  - 서버와 UE는 `Common/Protocol/*.proto` 한 벌에서 생성한 Protobuf 코드로 주고받습니다. protobuf 버전은 `Server/vcpkg.json` 한 곳에서 정해 서버와 UE가 같은 버전을 씁니다.
  - UE 쪽 생성 코드는 별도 모듈로 빼지 않고 `JM` 모듈 안에서 컴파일합니다.
- 이유
  - 포트폴리오의 목표가 네트워크 코어·잡 큐·DB 정합 같은 서버 구조를 직접 보여 주는 것입니다.
  - `.proto` 한 벌에서 두 사본을 만들면 서버와 클라이언트의 패킷 정의가 어긋나지 않고, 생성 코드 검사로 확인할 수 있습니다.
  - UE 생성 코드를 전용 모듈로 빼면 에디터에서 DLL이 둘이 되어 protobuf가 두 DLL에 따로 링크되고 전역 상태가 두 벌이 됩니다.
- 버린 대안
  - UE 데디케이티드 서버와 리플리케이션: 서버 구조가 엔진 안에 묻혀 직접 보여 줄 수 없습니다.
  - UE 생성 코드 전용 모듈 `JMProtocol`: 위 DLL 두 벌 문제가 있습니다.
- 영향받는 문서: [Common/Protocol/AGENTS.md](../../Common/Protocol/AGENTS.md), [Server/Architecture.md](../Server/Architecture.md), [Client/Architecture.md](../Client/Architecture.md), [`gen-packets` 스킬](../../.agents/skills/gen-packets/SKILL.md)

## 만들지 않는 범위

- 날짜: 2026-10-20(2026-11-30·2026-12-22 목록 조정)
- 상태: 유효
- 배경: 포트폴리오 MMORPG를 혼자 만듭니다. 목표는 몬스터 사냥 → 아이템 드랍 → 유저 거래 → 동접 시험으로 이어지는 흐름으로 서버·클라이언트 구조를 보여 주는 것입니다.
- 결정: 다음은 만들지 않습니다.
  - 다른 대륙 레벨
  - 남녀 두 영웅 밖의 영웅·콤보·스킬 트리
  - 점프·회피(서버 이동 검증의 높이·무적 처리까지 바꿔야 함)
  - 로그인 토큰
  - 다중 머신 확장
  - Prometheus/Grafana 모니터링
  - 큰 UI 연출
- 이유: 포트폴리오를 서버·클라이언트 구조 시연에 맞춰 범위를 묶었습니다.
- 버린 대안: 해당 없음. 만들 방법을 고른 결정이 아니라 범위를 묶은 결정입니다.
- 영향받는 문서: [Design/World.md](../Design/World.md#원칙과-범위), [Design/PartyDungeon.md](../Design/PartyDungeon.md#범위), [Design/CharacterEquipment.md](../Design/CharacterEquipment.md#캐릭터-구성), [Design/ControlCamera.md](../Design/ControlCamera.md#액티브-칸)·[이동과 카메라](../Design/ControlCamera.md#이동과-카메라), [ROADMAP.md](ROADMAP.md)

## 이동은 클라이언트 예측과 서버 검증

- 날짜: 2026-10-31
- 상태: 유효
- 배경: 위치는 서버가 권위를 갖는 런타임 상태라 클라이언트가 보낸 위치를 그대로 받아들일 수 없습니다. 클라이언트의 내 캐릭터는 UE CharacterMovement로 움직입니다.
- 결정
  - 이동은 클라이언트 예측 + 서버 검증·보정 방식입니다. 입력을 보내 서버가 매 틱 위치를 계산하는 방식은 쓰지 않습니다.
  - 허용치는 `MovementTable`의 `Server*` 열, 속도 기준은 서버 스탯 `MoveSpeed`입니다.
- 이유
  - 작업량에 비해 이동 느낌을 지킬 수 있습니다. 클라이언트는 입력 즉시 움직이고, 서버는 속도·지형을 검사해 어긋난 이동만 본인에게 보정합니다.
  - 보정 순번이 시간 값에 기대지 않고 연쇄 보정을 막습니다.
- 버린 대안: 입력을 보내고 서버가 매 틱 위치를 계산하는 방식
- 영향받는 문서: [Server/Movement.md](../Server/Movement.md), [Client/ControlCamera.md](../Client/ControlCamera.md#내-캐릭터-이동-전송), [Design/ControlCamera.md](../Design/ControlCamera.md#이동과-카메라), [Design/DataTables.md](../Design/DataTables.md#movementtable)

## 아이템·골드는 DB 트랜잭션이 확정한 뒤 반영

- 날짜: 2026-11-16(장비 변경 즉시 저장은 2026-11-07)
- 상태: 유효
- 배경: 아이템·골드는 줍기·장착·버리기·거래·상점·경매·퀘스트로 소유가 바뀌고, 서버가 강제로 꺼지거나 DB 결과가 늦게 와도 복제·손실이 없어야 합니다.
- 결정
  - 소유가 바뀌는 동작은 소유 Room에서 검증 → DB 한 트랜잭션 → 성공을 확인한 뒤에만 서버 메모리와 클라이언트에 반영합니다.
  - 아이템 한 묶음은 `Player_Item` 한 행이고, 플레이어당 아이템 작업은 동시에 한 건입니다(진행 중에 온 요청은 앞선 검사를 통과하면 `BUSY`로 거부).
  - 골드는 진행 스냅숏에서 빼고 트랜잭션 안에서만 증감합니다.
  - 커밋 여부를 알 수 없는 결과는 롤백으로 보지 않고 영향받은 플레이어의 연결을 끊어, 다음 로그인에서 DB의 소유 상태를 다시 읽게 합니다.
- 이유
  - 주기 저장이나 퇴장 저장에 기대면 강제 종료 때 손실·복제가 생깁니다. 장비를 퇴장 때만 저장하는 방식은 측정에서 동시 퇴장 때 요청부터 완료까지 p99 173~201ms가 걸려 바로 재접속하면 옛 값을 읽을 수 있었고, 변경 즉시 저장의 추가 비용은 서버 CPU 1.5~2%p였습니다.
  - 결과를 알 수 없을 때 롤백처럼 다루면 이미 커밋된 변경을 메모리에서 되돌려 복제가 생깁니다.
- 버린 대안: 인벤토리를 접속 해제나 주기 저장 때 스냅숏으로 저장하기. 위 손실·복제 위험이 있습니다.
- 영향받는 문서: [Server/AGENTS.md](../../Server/AGENTS.md#아이템골드), [Server/ItemsTrade.md](../Server/ItemsTrade.md), [Server/Auction.md](../Server/Auction.md), [Design/ItemsTrade.md](../Design/ItemsTrade.md)

## Room 분할과 채널

- 날짜: 2026-11-19(Room을 복제하지 않는 원칙은 2026-11-18)
- 상태: 유효
- 배경: Room은 잡 큐 하나와 그 큐가 처리하는 데이터라 한 번에 코어 하나만 쓰고, 서로 다른 Room의 대상은 보거나 상호작용할 수 없습니다. 첫 대륙 레벨 `Continent01`에는 벽으로 둘러싼 마을과 그 밖의 사냥터가 함께 있습니다.
- 결정
  - Room을 복제해 인원만 늘리지 않습니다. 인원은 채널(맵별 Room의 묶음) 단위로 나눕니다.
  - 같은 레벨 안이라도 마을과 사냥터는 포털을 경계로 다른 Room이고 던전은 파티마다 인스턴스 Room입니다.
- 이유
  - 같은 맵의 Room 여러 개는 서로 만나지 않는 작은 서버와 같습니다.
  - 벽으로 막아도 같은 Room이면 벽 너머 캐릭터가 시야(50m) 안에 들어오기 때문입니다.
  - 포털·부활·던전 퇴장 같은 명시적 전환에서만 Room이 바뀌므로 경계를 넘는 추격·투사체·드랍 규칙이 필요 없습니다.
- 버린 대안
  - 같은 공간의 Room을 더 만들어 인원만 늘리기: 서로 만나지 않는 작은 서버를 늘리는 것과 같습니다.
  - 레벨 전체를 Room 하나로 두기: 마을 벽 너머 캐릭터가 시야에 들어옵니다.
  - 걸어서 넘는 Room 경계: 경계를 넘는 추격·투사체·드랍 규칙이 필요합니다.
- 영향받는 문서: [Server/World.md](../Server/World.md#room-구성), [Server/Architecture.md](../Server/Architecture.md#잡-큐와-room), [Design/PartyDungeon.md](../Design/PartyDungeon.md#채널), [Design/World.md](../Design/World.md#원칙과-범위)

## 이어진 공간 분할과 틱 병렬화는 하지 않음

- 날짜: 2026-11-18
- 상태: 유효
- 배경: Room 하나는 한 번에 코어 하나만 쓰므로, Room 하나가 맡는 일이 커질 때 일을 나누는 방법으로 Room 분할 말고도 이 두 가지가 후보였습니다.
- 결정
  - 경계 너머를 서로 보여 주는 이어진 공간 분할과 Room 내부 틱 병렬화는 하지 않습니다.
  - 틱 병렬화는 측정으로 틱 계산이 병목임이 확인될 때만 다시 봅니다.
- 이유
  - 이어진 공간 분할은 유령 오브젝트·인계가 필요해 복제·손실 위험이 가장 큽니다. Room 상태를 자기 잡 큐에서만 읽고 쓰는 규칙도 깨집니다.
  - 틱 병렬화는 Room 데이터에 락이나 단계 분리가 필요해 동시성 버그 위험이 있고, 틱 계산이 병목임이 측정으로 확인되기 전에는 효과가 불확실합니다.
- 버린 대안: 이 절의 두 안이 버린 대안입니다. 일은 [Room 분할과 채널](#room-분할과-채널)대로 나눕니다.
- 영향받는 문서: [Server/Architecture.md](../Server/Architecture.md#잡-큐와-room), [Server/AGENTS.md](../../Server/AGENTS.md#스레드와-잡-큐), [Design/PartyDungeon.md](../Design/PartyDungeon.md#범위)

## 서버 데이터 형식 유지

- 날짜: 2026-12-16
- 상태: 유효
- 배경: 스폰 위치·맵 마커 같은 콘텐츠를 에디터에서 바로 보고 고쳐 서버 데이터로 내보내는 도구를 만들 때 정했습니다.
- 결정: 서버 연동 값은 기존 형식을 유지합니다. 표는 `Common/DataTable/*.csv`, 맵은 `Server/Data/Map/<맵>/<맵>_Logic.json`이며 새 서버 데이터 형식은 만들지 않습니다.
- 이유: 서버와 UE가 같은 CSV를 읽고 서버가 시작할 때 표를 검사하는 경로가 이미 있으므로, 에디터 도구는 이 형식을 읽고 내보내기만 합니다.
- 버린 대안: 에디터 도구에 맞춘 새 서버 데이터 형식. 서버 로더와 시작 검사를 함께 새로 만들어야 합니다.
- 영향받는 문서: [Design/DataTables.md](../Design/DataTables.md#원본과-읽는-쪽), [Server/World.md](../Server/World.md#구역과-맵-마커), [`nav-export` 스킬](../../.agents/skills/nav-export/SKILL.md)

## 게임 서버를 층으로 더 나누지 않음

- 날짜: 2026-12-16
- 상태: 유효
- 배경: 단위 시험이 게임 코드를 링크하도록 게임 서버를 `GameServerLib`(정적 lib)과 `GameServer`(exe)로 나눌 때 정했습니다.
- 결정
  - 게임 서버는 코어·콘텐츠·DB 층으로 더 나누지 않습니다.
  - 범용 DB 연결·풀은 `ServerCore`에 있습니다.
- 이유: 게임용 DB 작업기(`Server/GameServer/Db/DatabaseWorker.cpp`)가 결과를 Room·로비·경매 잡 큐로 직접 돌려주고 콘텐츠가 `GDbWorker`를 직접 불러 서로 의존하기 때문입니다. 층을 나누려면 이 의존을 끊는 큰 변경이 필요한데 단위 시험에는 필요하지 않습니다.
- 버린 대안: 코어·콘텐츠·DB·main 네 층으로 나누기. 위 의존을 끊는 위험한 변경이 필요합니다.
- 영향받는 문서: [Server/Architecture.md](../Server/Architecture.md#빌드-구성), [Server/AGENTS.md](../../Server/AGENTS.md#빌드와-프로젝트-구성)

## AI 협업 구조

- 날짜: 2026-12-14(재적립으로 2026-12-21 넓힘)
- 상태: 유효
- 배경: Claude Code와 Codex가 같은 저장소에서 함께 일하고, 규칙·절차·결정이 `CLAUDE.md`·자동 메모리·여러 문서에 흩어져 서로 어긋났습니다.
- 결정
  - 지킬 규칙은 영역마다 `AGENTS.md`(모든 에이전트 공용)에 두고, 같은 폴더의 `CLAUDE.md`에는 `@AGENTS.md`와 Claude 전용 내용만 둡니다.
  - 공용 실행 절차(스킬)의 원본은 `.agents/skills/`이고 `.claude/skills/`에는 같은 이름의 안내 파일만 둡니다. Claude만 쓰는 `codex-review`는 본문을 `.claude/skills/`에 둡니다.
  - 구조와 그 이유는 역할별 `Docs/`(Project·Design·Server·Client·Art·QA)에, 큰 결정은 이 문서에 둡니다.
  - Claude 자동 메모리는 끕니다.
  - 시험 계정·UE 에디터·실행기 포트는 `Server/Saved/locks/`의 잠금으로 한 담당만 씁니다.
- 이유
  - 두 에이전트가 같은 규칙 파일을 읽어야 한쪽만 바뀌는 일이 없습니다.
  - 메모리에 쌓인 규칙은 다른 에이전트와 사람이 볼 수 없고 문서와 어긋나므로, 규칙의 원본을 문서로 모읍니다.
  - 둘이 같은 계정·에셋·포트를 함께 쓰면 시험 결과를 믿을 수 없습니다.
- 버린 대안
  - 에이전트마다 규칙 파일을 따로 두기: 같은 규칙을 두 벌 고쳐야 해 어긋납니다.
  - 스킬을 `.claude/skills/`에만 두기: Codex가 읽지 못합니다.
  - 자동 메모리 유지: 규칙이 메모리와 문서 두 곳에 생깁니다.
- 영향받는 문서: [AGENTS.md](../../AGENTS.md), [CLAUDE.md](../../CLAUDE.md), [README.md](../../README.md), [ROADMAP.md](ROADMAP.md#규칙문서도구-재정비)
