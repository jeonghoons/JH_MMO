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

## 만들지 않는 범위

- 날짜: 2026-10-20(2026-11-30 목록 조정)
- 상태: 유효
- 배경: 포트폴리오 MMORPG를 혼자 만듭니다. 목표는 몬스터 사냥 → 아이템 드랍 → 유저 거래 → 동접 시험으로 이어지는 흐름으로 서버·클라이언트 구조를 보여 주는 것입니다.
- 결정: 다음은 만들지 않습니다.
  - 다른 대륙 레벨
  - 남녀 두 영웅 밖의 영웅·콤보·스킬 트리
  - 로그인 토큰
  - 다중 머신 확장
  - Prometheus/Grafana 모니터링
  - 큰 UI 연출
- 이유: 포트폴리오를 서버·클라이언트 구조 시연에 맞춰 범위를 묶었습니다.
- 버린 대안: 해당 없음. 만들 방법을 고른 결정이 아니라 범위를 묶은 결정입니다.
- 영향받는 문서: [Design/World.md](../Design/World.md#원칙과-범위), [Design/PartyDungeon.md](../Design/PartyDungeon.md#범위), [Design/CharacterEquipment.md](../Design/CharacterEquipment.md#캐릭터-구성), [Design/ControlCamera.md](../Design/ControlCamera.md#액티브-칸), [ROADMAP.md](ROADMAP.md)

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
  - 포털에서만 Room이 바뀌므로 경계를 넘는 추격·투사체·드랍 규칙이 필요 없습니다.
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
