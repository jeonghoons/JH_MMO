# Common/Protocol/AGENTS.md

`Common/Protocol/`은 네트워크 프로토콜(`.proto`)의 단일 진실 공급원이고, 이 문서는 여기서 `.proto`와 생성 코드를 다룰 때 지킬 규칙과 함정입니다. 재생성·검사 명령과 새 패킷을 추가하는 순서는 [`gen-packets` 스킬](../../.agents/skills/gen-packets/SKILL.md)에 있고, 서버와 UE가 protobuf 한 버전을 함께 쓰는 구조는 [Docs/Server/Architecture.md](../../Docs/Server/Architecture.md)에 있습니다.

## 생성 코드와 두 사본

- **서버와 UE는 생성된 protobuf 소스를 각자 컴파일하고 공유 빌드 참조가 없으므로, `.proto`를 고친 뒤 `GanPackets.bat`으로 두 사본을 다시 만드는 것이 둘을 맞추는 유일한 방법입니다.** 빠지면 서버와 클라이언트 프로토콜이 조용히 어긋납니다. 두 사본은 `GanPackets.bat`이 복사하는 것으로만 맞추고 한쪽만 손으로 복사하지 않습니다.
- 생성된 `.pb.h`/`.pb.cc`는 `Server/GameServer/Protocol/Generated/`와 `UEClient/JM/ThirdParty/JMProtocol/` 두 곳에 복사됩니다. 이 두 곳에만 두고, `Common/Protocol/`에는 원본 `.proto`만 둡니다.
- **생성된 `.pb.h`·`.pb.cc`는 손으로 고치지 않습니다.** 다시 생성하면 사라지고 다른 사본과 어긋납니다.
- UE 게임 코드는 래퍼 `Protocol/JMProtocol.h`만 include합니다. UE 사본을 감싸서 컴파일하는 구조는 [Docs/Client/Architecture.md](../../Docs/Client/Architecture.md#생성된-protobuf-코드)에 있습니다.
- DummyClient는 생성 코드를 `Server/GameServer/Protocol/Generated/`에서 직접 컴파일하므로 `GanPackets.bat` 뒤에 봇 쪽으로 따로 복사할 것이 없습니다.
- `GanPackets.bat`은 vcpkg가 받아 둔 protoc(`Server/vcpkg_installed/x64-windows/tools/protobuf/protoc.exe`)를 씁니다. 런타임과 버전이 같은 protoc이며([Architecture.md](../../Docs/Server/Architecture.md#빌드-구성)), 다른 protoc로 만들면 생성 코드가 런타임 버전 검사에 걸려 빌드가 깨집니다.

## 자동 검사

- **pre-commit 훅**(`.githooks/pre-commit`)은 스테이징된 `.proto`와 서버·UE 생성 파일이 서로 맞지 않으면 커밋을 거부하므로 셋을 같은 커밋에 함께 add합니다.
  - 훅은 클론마다 한 번 `git config core.hooksPath .githooks`를 실행해야 켜지고, python이나 protoc가 없으면 안내만 남기고 검사 없이 통과합니다.
- **Stop 훅**: Claude(`.claude/settings.json`)와 Codex(`.codex/hooks.json`)의 Stop 훅은 프로토콜 파일이 HEAD와 다르고 protoc가 있을 때 작업 폴더의 생성 코드를 검사하고, `.proto`와 어긋나 있으면 종료를 한 번만 막고 재생성을 요청합니다.
  - 응답 끝에만 검사하므로 여러 `.proto`를 차례로 고치는 도중에는 걸리지 않습니다.

## 파일 나누기

- 여러 패킷이 함께 쓰는 값 타입은 `Struct.proto`에 둡니다.
- `Protocol.proto`에는 방향별로 묶은 패킷 메시지(`CS_*_PACKET` 다음 `SC_*_PACKET`)와 한 패킷만 쓰는 하위 메시지를 둡니다.

## 패킷 번호와 필드 형식

- `PacketId`는 클라이언트에서 서버로 보내는 `CS_*`에 1000부터, 서버에서 클라이언트로 보내는 `SC_*`에 2000부터 방향별로 번호를 배정합니다.
- **새 패킷은 `Enum.proto`에서 같은 방향의 마지막 배정 번호 뒤에 추가하고, 사용을 중단한 번호는 재사용하지 않습니다.** 어기면 서버와 클라이언트가 같은 번호를 다른 메시지로 해석합니다.
- `item_db_id`, `listing_id`, `mail_id`, 골드와 가격은 `int64`를 사용합니다.
- 수량은 패킷별 기존 형식을 유지합니다. 상점 구매·판매와 경매 등록은 `int32`, 경매 구매와 거래 제시 수량은 `int64`입니다.
- `CS_CHANGE_EQUIP_PACKET`의 필드 번호 `2`는 예약 상태로 둡니다.
- `PlayerType`은 플레이어 체형 전용입니다. 몬스터·NPC 종류를 여기에 추가하지 않고 `ObjectType`으로 구분한 뒤 종류는 `ObjectInfo.template_id`로 보냅니다.

## 결과 열거형과 결과 패킷

- 아이템·장착·거래·경매·퀘스트 결과는 기능별 열거형으로 두고 `*_NONE = 0`, `*_SUCCESS = 1` 뒤에 사유를 추가합니다. **이미 배정한 번호는 변경하거나 재사용하지 않습니다.** 사용을 중단한 사유까지 번호를 보존해야 기존 수신 측의 해석이 유지됩니다.
- 거부만 알리는 결과 패킷(`SC_ITEM_RESULT`·`SC_TRADE_RESULT`·`SC_QUEST_RESULT`)은 요청 패킷 id와 사유를 싣고, 성공은 상태 패킷(`SC_INVENTORY_UPDATE` 등)으로 알립니다. `SC_AUCTION_RESULT`만 성공도 알립니다.

## 함정

- `GanPackets.bat`은 CP949 파일이라 편집 도구로 고치지 않고 바이트 단위로 고칩니다. UTF-8로 저장되면 한글이 깨져 배치가 오동작합니다.
- protobuf well-known types(`Timestamp`·`Any` 등 `google/protobuf/...` import)를 쓰게 되면 원본 `.proto`를 `Common/Protocol` 아래에 두고, `GanPackets.bat`과 `check_generated.py`가 모두 그 원본을 찾게 고칩니다. `check_generated.py`의 `PROTOS`는 C++를 생성해 비교하는 목록이라 가져오기만 하는 파일은 넣지 않고, 임시 폴더에 하위 경로째 복사하고 감시 목록에 넣는 처리를 따로 더합니다. 저장소에는 그 원본이 없어 그대로는 protoc가 실패합니다.
