---
name: gen-packets
description: .proto를 고친 뒤 Protobuf 코드를 재생성하고 두 사본(서버·UE)이 맞는지 확인할 때 사용. 새 패킷 추가 흐름의 생성 단계. protoc 준비, GanPackets.bat 실행과 검사, 새 패킷 추가 순서.
---

# 프로토콜 재생성과 새 패킷 추가

프로토콜에서 지킬 규칙은 [Common/Protocol/AGENTS.md](../../../Common/Protocol/AGENTS.md)에 있습니다.

## 준비

새로 받은 저장소에서는 protoc가 없으므로 `Server/Scripts/Setup/setup_deps.ps1`을 먼저 한 번 실행합니다. protoc는 서버 vcpkg가 받아 두는 `Server/vcpkg_installed/x64-windows/tools/protobuf/protoc.exe`라서 서버 빌드로도 생깁니다.

```bash
powershell -NoProfile -ExecutionPolicy Bypass -File Server/Scripts/Setup/setup_deps.ps1
```

## 생성 절차

1. `.proto` 수정(`Enum.proto` → `Struct.proto` → `Protocol.proto`)을 모두 끝낸 뒤에 생성합니다. 중간 상태에서는 생성하지 않습니다.
2. `GanPackets.bat`을 실행해 서버와 UE의 생성 코드를 함께 다시 만듭니다. 종료 코드가 1이면 출력의 protoc 오류를 고치고 다시 실행합니다.

   ```bash
   cmd //c "Common\\Protocol\\GanPackets.bat nopause"
   ```

   - 사람이 더블클릭할 때는 인자 없이(끝에 `pause`) 돌리고, Claude·스크립트는 인자를 하나 주어(`GanPackets.bat nopause`) `pause`를 생략합니다.
   - `GanPackets.bat`은 스스로 자기 폴더로 이동하고 protoc를 전체 경로로 부르므로 어느 폴더에서 실행해도 됩니다. 실패하면 종료 코드 1과 실패 메시지를 냅니다.
3. 서버와 UE 두 곳의 생성 코드가 `.proto`와 맞는지 확인합니다. 이 검사는 `.proto`를 임시 폴더에서 다시 생성해 두 사본과 줄바꿈을 무시하고 비교합니다.

   ```bash
   python -I Common/Protocol/check_generated.py
   ```

- UE 사본은 `UEClient/JM/ThirdParty/JMProtocol/`에 있고, 게임 코드는 래퍼 `UEClient/JM/Source/JM/Protocol/JMProtocol.h`를 씁니다.

## 새 패킷 추가 순서

1. 새 패킷은 먼저 `Common/Protocol/Enum.proto`의 `PacketId`에 방향에 맞는 새 번호를 추가합니다.
2. `Protocol.proto`에 새 `PacketId`와 짝이 되는 `CS_*_PACKET` 또는 `SC_*_PACKET` 메시지를 추가합니다.
3. 위 "생성 절차"대로 생성하고 검사합니다.
4. 생성 뒤에는 서버 → UE → 봇 → 시험 해석 순서로 고칩니다.
   - 서버·봇·시험 해석(`movekit.py`)에서 고칠 곳과 개발용 패킷의 `DevCommands` 검사는 [Server/AGENTS.md](../../../Server/AGENTS.md#패킷-추가)의 "패킷 추가"를 따릅니다.
   - UE는 `FPacketHandler`·`UJMNetworkManager`에 넣습니다.
5. 서버와 UE를 모두 다시 빌드합니다(`run-server`·`ue-build` 스킬).

## 함정

- 커밋 때 생성 파일 `git add`를 빠뜨리면 pre-commit 훅이 거부하고, 낡은 채로 응답을 끝내려 하면 Stop 훅이 막습니다. 두 검사가 도는 조건은 [Common/Protocol/AGENTS.md](../../../Common/Protocol/AGENTS.md#자동-검사)에 있습니다.
- `git status`에서 `.pb.*`가 `M`인데 `git diff`와 `git diff --cached`가 모두 비어 있고 위 검사를 통과하면 줄바꿈(LF)만 바뀐 것이라 무시해도 됩니다.
