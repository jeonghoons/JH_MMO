# 서버 코딩 규칙

`Server/` 아래 C++ 코드의 이름 규칙, 구조 원칙과 예외, 작성 관례를 다룹니다. 지킬 규칙은 [Server/AGENTS.md](../../Server/AGENTS.md)에 있고, 이 문서는 코드를 쓰는 형식과 그 이유를 설명합니다. 클라이언트 코딩 규칙은 [Docs/Client/CodingStyle.md](../Client/CodingStyle.md)에 있습니다.

## 이름

- 줄임말은 널리 쓰는 것만 쓰고 첫 글자만 대문자로 씁니다(`Id`·`Db`·`Npc`·`Hp`·`Mp`·`Aoi`). 예외는 `DB_` 구조체와 SQL·DB 객체 이름입니다.
- 같은 뜻의 이름이 이미 있으면 그 표기를 따릅니다.

| 대상 | 형식 | 예 |
|---|---|---|
| 클래스·구조체 | PascalCase, 접두 없음(`C`·`I` 없음) | `Room`, `GameSession`, `RoomCombat` |
| 타입 별칭 | `using` + PascalCase, `typedef`는 쓰지 않음 | |
| 함수·메서드 | PascalCase | `CastSkill`, `PushJob` |
| 패킷 핸들러 | `Handle_<패킷 이름>` | `Handle_CS_LOGIN` |
| 값을 꺼내는 함수 | `GetX()`, bool은 `IsX`·`HasX`·`CanX` | |
| 비공개 멤버 변수 | `_camelCase` | `_players`, `_closed` |
| static 멤버 변수 | `_camelCase`(인스턴스 멤버와 같음) | `_alive` |
| 데이터 구조체의 공개 필드 | 접두 없는 camelCase | `ServerConfig::workerThreads` |
| 지역 변수·매개변수 | camelCase | |
| 함수 안의 static 상수 표 | `kPascal` | `kEquipColumns` |
| 전역 변수(파일 전용 익명 네임스페이스 포함) | `GPascal` | `GRoomManager` |
| `thread_local` 변수 | `LPascal` | `LCurrentJobQueue` |
| `constexpr` 상수·매크로 | UPPER_SNAKE | `MAX_PACKET_SIZE`, `LOG_INFO` |
| 열거형 | `enum class` + PascalCase 값 | `MonsterState::Trace` |
| 네임스페이스 | PascalCase | `Metrics`, `ServerPaths` |
| 파일 | 담은 클래스 이름 그대로(PascalCase) `.h`/`.cpp` | `RoomCombat.h` |
| 폴더 | PascalCase | `Game/Room/` |

- 객체의 내부 상태는 public에 두지 않고 private + `_`로 둡니다.

## 이름 규칙의 허용 예외

- `DB_` 접두 구조체(`DB_PlayerInfo`, `DB_ItemOp` 등)는 DB 행·DB 작업과 1:1인 구조체임을 표시하는 허용 예외입니다.
- `ITEM_LOC_*`처럼 DB 값과 맞춘 상수, protobuf 생성 이름, `pch.h`, DummyClient의 진입점 `main.cpp`도 허용 예외입니다.
- 이미 있는 짧은 명사형 접근 함수는 그대로 둡니다. 이 목록 밖의 새 접근 함수는 `GetX`·`IsX`로 짓습니다.
  - 버퍼: `ReadPos`·`WritePos`·`DataSize`·`FreeSize`·`Buffer`
  - 파일 래퍼: `Path`·`Rows`·`Line`
  - 컨테이너·계수: `Items`·`Entries`·`Count`·`NumPlayers`·`UsedSlots`·`NodeCount`·`MaxDepth`·`LoadingCount`·`StartCount`
  - 상태: `Active`·`BossAlive`·`LeveledUp`·`CurrentWorldData`
  - 시각: `LastRecvMs`·`LastFlushMs`·`RemainMs`
- `Metrics`·`NetStats` 네임스페이스 안의 `inline atomic` 계수기(120여 개)는 `G` 없이 PascalCase로 둡니다. 네임스페이스 이름이 전역임을 드러내기 때문입니다.
- `operator<<`가 내는 로그 문자열은 이름과 별개입니다(`MonsterState::Trace` → `"TRACE"`).

## 구조 원칙과 예외

- 바꿀 곳은 한 곳에 둡니다. 한 변경이 여러 곳에 흩어질 수밖에 없으면 컴파일러가 빠뜨림을 잡게 합니다.
  - 모든 값을 처리해야 하는 열거형 `switch`가 그 예입니다. `default`가 없으면 새 값을 넣고 빠뜨린 case를 컴파일러가 오류 C4062로 잡습니다. `default`를 두는 경우를 포함한 규칙은 [Server/AGENTS.md](../../Server/AGENTS.md)의 "빌드와 프로젝트 구성"에 있습니다.
- 컴파일러로 못 잡으면 그 영역 `AGENTS.md`에 "추가할 때" 목록으로 적습니다.
- 의도된 예외는 다음과 같습니다.
  - Room 부품의 `friend`와 부품을 추가할 때 `Room.h` 여러 곳을 고치는 것(부품이 Room 목록을 락 없이 바로 읽음)
  - 몬스터 상태 switch FSM
  - ServerCore의 `SessionFactory` 주입(ServerCore가 게임 헤더를 모르게)
  - 서버 `Player`의 기능별 공개 필드

## 작성 관례

- `SerializeToArray` 등 `[[nodiscard]]` 반환값을 버릴 때는 이유를 주석으로 적고 `(void)`로 밝힙니다.
- 서버(GameServer·ServerCore) 로그는 `cout`/`printf` 대신 `LOG_DEBUG/INFO/WARN/ERROR("카테고리", "형식 {}", 값)`을 씁니다. 직접 출력하면 로그 파일에 남지 않고 게임 스레드가 콘솔 출력에 묶입니다.
- 로그 수준은 플레이어·연결·패킷마다 남는 것은 Debug, 시작·로드·지표는 Info, 비정상 입력은 Warn, 실패는 Error입니다. 기본 수준이 Info(`ServerConfig.ini`의 `[Log] Level`)라 접속자 수만큼 로그가 넘치지 않게 하려는 것입니다.
