# 클라이언트 코딩 규칙

`UEClient/JM/Source/` 아래 C++ 코드의 이름 규칙과 작성 관례를 다룹니다. 지킬 규칙은 [UEClient/JM/AGENTS.md](../../UEClient/JM/AGENTS.md)에 있고, 이 문서는 코드를 쓰는 형식과 그 이유를 설명합니다. 서버 코딩 규칙은 [Docs/Server/CodingStyle.md](../Server/CodingStyle.md)에 있습니다.

## 이름

- UE 접두를 지킵니다: `U`(UObject)·`A`(Actor)·`F`(구조체·UObject가 아닌 클래스)·`E`(열거형)·`I`(인터페이스).
- UObject가 아닌 클래스도 `F`를 붙입니다(`FNetworkSession`·`FSendBuffer`·`FRecvWorker`·`FSendWorker`·`FPacketHandler`).
- 파일 이름은 클래스 이름에서 UE 접두를 뺀 것입니다(`UJMDataManager` → `JMDataManager.h`). UObject가 아닌 클래스도 같습니다.
  - 엔진에 같은 이름의 헤더가 있으면 폴더를 붙여 include합니다(`Network/PacketHandler.h`).
- 멤버·함수는 PascalCase, bool은 `b` 접두(`bIsDead`)입니다.
- 패킷 핸들러는 `Handle_SC_<패킷>`(`FPacketHandler`), 매니저의 처리 함수는 `HandleX`입니다.

### `JM` 접두

`JM` 접두는 역할로 정합니다. 게임의 뼈대 클래스에는 붙이고 개별 기능 클래스에는 붙이지 않습니다.

- 붙이는 것: GameInstance·PlayerController·CheatManager·캐릭터 베이스와 플레이어, GameInstanceSubsystem 매니저 전부, 공용 부모(`UJMUserWidget`·`UJMAnimInstance`), 설정(`UJMDataSettings`), 매니저가 가진 사본 구조체(`FJMInventoryItem`), 로그 카테고리(`LogJM*`), 델리게이트(`FOnJM<X>Changed`)
- 붙이지 않는 것: 개별 위젯(`UInventoryWidget`), 부품(`UMyCastComponent`), 데이터 행(`FItemTableRow`), 게임 액터(`ADropItemActor`·`ANpcCharacter`), 애님 노티파이, 에디터 모듈 도구

### 허용 예외

- 멤버 이름 규칙의 허용 예외는 `Network/SendBuffer`의 `_buffer`·`_writePos`입니다. 서버 코드와 같은 꼴로 옮겨 온 버퍼이기 때문입니다.

## 작성 관례

- 로그 카테고리(`JMLog.h`)별 쓰임은 [UEClient/JM/AGENTS.md](../../UEClient/JM/AGENTS.md#빌드와-소스), 개발 콘솔 명령(`UJMCheatManager`)을 두는 곳과 추가할 때 함께 고칠 곳은 [같은 문서](../../UEClient/JM/AGENTS.md#개발-명령과-시험)에 있습니다.
- 순서·조건이 얽힌 흐름은 델리게이트·가상 함수로 흩지 않고 한 함수에 목록으로 두고 이유를 주석에 적습니다(예: `ReturnToLogin`·`SwitchGameMapLevel`의 매니저 정리).
- UE 리플렉션 대상을 지우기 전에 에셋·ini에서 이름을 찾아보는 규칙은 [루트 AGENTS.md](../../AGENTS.md#코드)에 있고, 이름을 바꾸기 전에도 같이 찾아봅니다. 에셋·ini에서 쓰던 것이면 블루프린트가 깨지거나 설정이 조용히 무시됩니다.
- 매니저의 서버 사본을 어디에 두고 누가 바꾸는지는 [UEClient/JM/AGENTS.md](../../UEClient/JM/AGENTS.md)에 있습니다.
