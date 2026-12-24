# 맵 이동과 파티·던전 화면

포털, Room 이동과 레벨 로딩, 던전 상태 표시, 파티 화면을 클라이언트가 받아 보여 주는 방식을 다룹니다. 지킬 규칙은 [UEClient/JM/AGENTS.md](../../UEClient/JM/AGENTS.md)에 있고, 이 문서는 구조와 그 이유를 설명합니다.

서버가 포털·Room 이동·파티·던전을 처리하는 방식은 [Server/World.md](../Server/World.md), 게임 규칙은 [Design/World.md](../Design/World.md)와 [Design/PartyDungeon.md](../Design/PartyDungeon.md)에 있습니다.

## 포털

- 포털 위치·반경·종류는 서버가 방 입장 직후 `SC_PORTAL_LIST`로 알려 줍니다. 레벨의 마커 액터는 에디터 전용이라 런타임에 읽지 않고, 도착지는 서버만 압니다.
- 안내 문구는 종류(일반·던전 입구·던전 출구)로 고릅니다.
- 죽었거나 포털에서 멀면 클라이언트가 안내를 띄우지 않고 요청도 보내지 않습니다. 시전 중이면 클라이언트가 시스템 메시지로 알리고 요청을 보내지 않습니다. 서버는 시전 중·재사용 대기를 응답 없이 버리므로 재사용 대기는 안내가 없습니다. `MoveResult` 사유만 `SC_MOVE_RESULT`로 받아 시스템 메시지를 띄웁니다.

## Room 이동

### 같은 레벨

- 같은 레벨의 Room 이동(마을 ↔ 사냥터)은 레벨을 다시 열지 않습니다. 내 캐릭터를 뺀 캐릭터·몬스터·드랍·NPC 액터와 포털 목록을 지우고 내 캐릭터를 받은 자리로 옮깁니다.
- 내 캐릭터를 오브젝트 목록에 남겨 두므로 뒤따르는 본인 `SC_ADD_OBJECT`는 무시되고 `SC_REVIVE`는 그대로 동작합니다.

### 다른 레벨

- 다른 레벨로 가는 Room 이동(던전 입장·퇴장)은 대기 창을 먼저 띄우고 Tick 두 번 뒤 레벨을 엽니다.
- 새 레벨의 `AJMPlayerController::BeginPlay`가 에셋 미리 읽기를 마친 뒤 보내는 `CS_ENTER_ROOM`이 서버의 로딩 끝 신호입니다.
- 맵을 읽는 동안에도 하트비트가 나가는 구조는 [Architecture.md](Architecture.md#송수신-스레드)에 있습니다.
- 레벨 전환 너머로 이어지는 값은 보정 순번(`SC_ROOM_CHANGE.correction_seq`)·공격 순번·조준 순번·스킬 쿨타임·카메라 거리입니다. `FRoomTravelCarry`에 담았다가 새 레벨의 본인 `SC_ADD_OBJECT` 때 새 액터에 넣습니다.
  - 보정 순번은 `SC_ADD_OBJECT`에 없어 `SC_ROOM_CHANGE`에서 받아 두고, 나머지는 옛 액터가 레벨과 함께 사라지기 전에 꺼내 둡니다.
  - 이런 값을 추가할 때 함께 고칠 곳은 [UEClient/JM/AGENTS.md](../../UEClient/JM/AGENTS.md)에 있습니다.
- 죽은 채 다른 Room에 도착하면(파티장 따라가기·죽은 채 내보내짐) 서버가 `SC_DEAD`를 다시 보내지 않습니다. 본인 `SC_ADD_OBJECT`의 hp 0으로 판단해 사망 자세와 부활 창을 띄우고, 남은 대기 시간은 죽을 때 적어 둔 시각으로 계산합니다.

## 던전 상태

- `SC_DUNGEON_STATE`는 HUD 한 줄로 보여 주고, 나갈 때 해제 패킷이 없으므로 `SC_ROOM_CHANGE`마다 지웁니다.

## 파티

- 파티 창은 파티원 이름·레벨·있는 곳(마을·사냥터·던전), 파티장 표시, 탈퇴 버튼을 보입니다. 파티원은 다른 Room에 있을 수 있어 액터가 아니라 패킷(`SC_PARTY_STATE`) 값으로 그립니다.
- 초대를 받으면 창이 열려 수락·거절 화면(거래 요청과 같은 꼴)을 띄웁니다.
- `SC_PARTY_RESULT.request`는 초대한 쪽에는 `CS_PARTY_INVITE`, 초대받은 쪽에는(시간 초과·보낸 사람이 떠남·답할 초대 없음) `CS_PARTY_RESPOND`입니다. 클라이언트는 뒤의 것을 받으면 초대 화면을 닫습니다.

## 채팅 명령

- 채팅 입력이 `/`로 시작하면 클라이언트가 명령으로 처리하고 채팅으로 보내지 않습니다(`UChatWidget::HandleCommand`).
