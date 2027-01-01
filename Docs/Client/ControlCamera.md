# 조작과 카메라

내 캐릭터의 이동 전송, 원격 캐릭터의 위치 따라가기와 애니메이션 입력, 캐릭터 몸 충돌을 클라이언트가 처리하는 방식을 다룹니다. 지킬 규칙은 [UEClient/JM/AGENTS.md](../../UEClient/JM/AGENTS.md)에 있고, 이 문서는 구조와 그 이유를 설명합니다.

서버가 이동을 받아들이거나 보정하는 방식은 [Server/Movement.md](../Server/Movement.md), 게임 규칙은 [Design/ControlCamera.md](../Design/ControlCamera.md), 키 배치는 [Architecture.md](Architecture.md#키-배치)에 있습니다. 수치는 [MovementTable.csv](../../Common/DataTable/MovementTable.csv)에 있습니다.

## 내 캐릭터 이동 전송

- 내 캐릭터는 CharacterMovement로 바로 움직이고(예측), 움직이는 동안 `MoveSendIntervalMs`마다, 그리고 입력이 바뀌거나 완전히 멈춘 순간·방향이 `MoveSendTurnDeg` 넘게 바뀐 순간에 `CS_MOVE`(위치·yaw·속도·상태 + `correction_seq`)를 보냅니다.
  - 정지 중에는 주기로 보내지 않고, 조준 중 제자리에서 방향이 `MoveSendTurnDeg` 넘게 바뀔 때와 위치 보정·순간이동·부활·Room 도착·이동 잠금 뒤에 한 번씩만 보냅니다.
- 이동 패킷은 `MoveMinIntervalMs`보다 자주 보내지 않고, 그 안의 전송은 미뤘다가 보냅니다.
- 이동·공격·조준 패킷에는 보낸 순간의 경과 시각 `client_time_ms`를 싣습니다. 서버는 이 시각의 간격으로 속도를 잽니다([Server/Movement.md](../Server/Movement.md#보낸-시각)).
- `MaxWalkSpeed`는 서버 스탯 `move_speed`에 조준 배율을 곱한 값이며, 서버도 같은 값으로 이동을 검증합니다.

## 원격 캐릭터

- 원격 캐릭터는 서버 위치로 `RemoteInterpSpeed` 보간하고 이동 스탯으로 `RemoteSnapMs` 동안 가는 거리보다 멀면 순간이동합니다. 따라잡는 속도는 이동 스탯 × `RemoteCatchUpSpeedMul`로 자릅니다.
  - 보스 돌진 동안의 예외와 몬스터의 높이는 [Combat.md](Combat.md#몬스터-표시)에 있습니다.
- 원격 플레이어는 마지막 패킷 이후 `RemoteExtrapolateMaxMs`까지만 속도로 외삽하고 멈춥니다. 멈춤 패킷이 빠져도 미끄러지지 않게 하려는 것입니다. 이동 전송 간격(`MoveSendIntervalMs`)에 서버 틱 100ms가 더해진 소식 간격(최대 약 317ms)보다 길어야 달리는 중에 멈칫하지 않습니다. 몬스터는 서버가 방향이 바뀔 때·멈출 때만 보내므로 상한을 두지 않습니다.
- 원격 캐릭터의 `ObjectInfo.position`은 서버 값을 그대로 둡니다. 화면 트랜스폼을 `ObjectInfo`에 되쓰는 것은 내 캐릭터뿐입니다.
- 원격 캐릭터의 블렌드 입력(`GroundSpeed`·`Direction`)은 이동 컴포넌트 속도가 아니라 서버가 내려준 속도로 계산합니다. 원격은 가속도가 0이라 이동 컴포넌트 값으로는 다리가 움직이지 않습니다.

## 몸 충돌

- 서버는 캐릭터끼리 막거나 밀지 않으므로 클라이언트도 내 캡슐만 Pawn을 무시합니다(`AJMCharacterBase::PreInitializeComponents`). 막히거나 밀리면 서버 위치와 어긋납니다.
  - BeginPlay가 아니라 여기서 하는 것은 스폰 위치 조정보다 먼저여야 다른 Pawn이 선 자리에도 서버 좌표로 생성되기 때문입니다.
- 충돌·밀기를 새로 넣지 않는 규칙과, 몬스터 캡슐의 `Pawn` 응답을 조준 보조 검색 때문에 끄지 않는 규칙은 [UEClient/JM/AGENTS.md](../../UEClient/JM/AGENTS.md#캐릭터와-조작)에 있습니다.
