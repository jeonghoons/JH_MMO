# DESIGN_CONTROL_CAMERA

Test 프로젝트에서 확정한 조작/카메라 방침입니다. 쿼터뷰 조준 입력은 [DESIGN_COMBAT_SKILL.md](DESIGN_COMBAT_SKILL.md)와 함께 봐야 하며, 두 문서가 충돌하면 병합 시 사용자에게 확인합니다.

## 확정 사항 (Test)
- 검은사막식 조작/카메라를 참고합니다 (모작 아님). 입력은 Enhanced Input.
- 이동 입력은 **WASD뿐**이며 달리기 전용 키가 없습니다. 속도 기반 블렌드 스페이스로 Idle → Walk → Run을 자동 블렌딩합니다(자동 달리기).
- WASD는 카메라 기준 이동, 마우스 이동으로 카메라가 캐릭터 중심으로 회전합니다.
- 이동/카메라 수치는 MovementTable에서 읽습니다.
- 스킬은 숫자키 1~5, 콤보 공격 없음.

## 서버 권위 관련
- ~~이동은 서버가 위치를 계산하고 `ObjectInfo`로 반영합니다.~~ → 아래 "서버 권위 이동(S1)"으로 구체화(2026-10-30). 클라이언트의 자동 달리기 블렌드 스페이스 입력(Speed/Direction)은 서버가 내려준 값 기준으로 계산합니다.

## 서버 권위 이동 (S1, 2026-10-30 구현)
방식은 **클라이언트 예측 + 서버 검증·보정**입니다(`DECISIONS.md`). 입력을 보내고 서버가 매 틱 위치를 계산하는 방식은 쓰지 않습니다.

1. **내 캐릭터(클라이언트)**: CharacterMovement로 바로 움직이고(예측), 움직이는 동안 `MoveSendIntervalMs`마다, 입력이 바뀌거나 완전히 멈춘 순간에 한 번 `CS_MOVE`(위치·yaw·속도·상태 + `correction_seq`)를 보냅니다. 정지 중에는 보내지 않습니다. 서버가 `ServerMinMoveIntervalMs`보다 잦은 패킷을 버리므로 그 안의 전송은 미뤘다가 보냅니다. 이동 속도 `MaxWalkSpeed`는 서버 스탯 `move_speed`.
2. **서버 검증**(`Room::PlayerMove`, 순서대로): ① `correction_seq`가 현재 보정 순번과 다르면 조용히 버림(보정 전에 보낸 이동) ② 너무 잦으면 버림 ③ NaN/Inf → 보정 ④ **속도**: 토큰 버킷 — 예산 += 경과 × `move_speed` × `ServerSpeedTolerance`(상한 `ServerMoveBudgetMs` 분량), 2D 이동 거리 > 예산 + `ServerMoveSlackCm`이면 보정 ⑤ **지형**(`NavmeshManager::CanMove`): 내비메시 레이캐스트(경계 밖 `ServerNavToleranceCm`까지 허용, 수평 거리). 직선이 막혀도 목표가 걷는 영역에서 허용치 안이고 걷는 영역 위로 돌아가는 길이 ≤ 이동 거리 + 허용치 × 2이면 통과(장애물에 붙어 도는 이동 — 2026-11-18, D-186). 둘 다 아니면 보정 ⑥ 통과하면 속도 벡터를 허용 속도로 자르고 저장·AOI 방송.
3. **보정**: 서버는 순번을 +1하고 서버 위치를 본인에게 `SC_MOVE_OBJECT`(`correction_seq`)로 보냅니다. 클라이언트(`AJMMyPlayer::ApplyServerCorrection`)는 그 위치로 텔레포트하고 이후 이동에 새 순번을 싣습니다. 순번 덕분에 이미 날아가던 옛 이동이 연쇄로 보정되지 않습니다.
4. **원격 캐릭터**: 서버 위치로 `RemoteInterpSpeed` 보간, `RemoteSnapDistCm`보다 멀면 순간이동. 원격 **플레이어**는 마지막 패킷 이후 `RemoteExtrapolateMaxMs`까지만 속도로 외삽하고 멈춥니다(멈춤 패킷이 빠져도 미끄러지지 않게). 몬스터는 서버가 방향이 바뀔 때·멈출 때만 보내는 방식이라 상한을 두지 않습니다. 원격 캐릭터의 `ObjectInfo.position`은 서버 값을 유지합니다(`SyncTransformToInfo`는 내 캐릭터만).
5. **맵 데이터**: 서버 내비메시는 UE에서 캐릭터가 실제로 부딪히는 메시(충돌 켜짐 + Pawn Block)로만 만듭니다(`MapExportCommandlet` → `NavGenerator`). 충돌 없는 풀·덤불이 장애물로 들어가면 UE에서는 지나갈 수 있는 곳에서 서버가 이동을 거부해 끌려갑니다. 지오메트리는 Detour 좌표(UE (x,y,z) → (y,z,-x))와 뒤집은 정점 순서로 저장해야 NavGenerator가 바르게 읽습니다.
7. **서버 오브젝트 생성**: 서버 z는 바닥 높이라 캡슐이 지형과 겹치므로 클라이언트는 `AdjustIfPossibleButAlwaysSpawn`으로 항상 생성합니다(`UJMObjectManager::HandleSpawn`). 기본값이면 몬스터·다른 플레이어가 보이지 않을 수 있습니다.
6. **관측**: 서버 `[metrics]`의 `move(total ok/speed/nav/bad/stale/rate zfix zdiffMax)` — 앞 여섯은 누적, `zfix`는 높이를 바로잡은 수(누적), `zdiffMax`는 5초 구간의 |클라이언트 z − 서기 높이| 최대.
8. **몸 충돌 없음**(D-376): 서버는 캐릭터끼리 막거나 밀지 않으므로(플레이어·몬스터·마을 NPC) 클라이언트도 내 캡슐만 Pawn을 무시합니다(`AJMCharacterBase::PreInitializeComponents`). 내 캡슐이 다른 Pawn에 막히거나 밀리면 그만큼 서버 위치와 어긋납니다(보스 돌진에 2~4m 밀리던 문제). 몬스터 캡슐의 Pawn 응답은 조준 보조 검색이 쓰므로 두고, 몬스터끼리 겹치는 것은 서버 그대로입니다(공격 자리 나누기는 ROADMAP 백로그).
9. **높이**(SV8, D-377): 지형 검사를 통과하면 `CanMove`가 목표 x·y의 내비메시 바닥을 줍니다(시작점에서 이어 간 폴리곤 — 층이 겹친 곳도 이어진 바닥). 직선 통과는 클라이언트 z와 무관하고, 돌아가는 길 규칙의 목표 폴리곤 찾기만 클라이언트 z를 시작점 바닥 ± 300으로 잘라 씁니다(정직한 이동의 기존 판정 보존 — 시작점 바닥으로 바꾸면 맵 가장자리 능선 등에서 다른 폴리곤이 골라져 거부가 늘었음. 엉터리 z면 바닥 차이 최대 64cm). 클라이언트 z가 서기 높이(바닥 + `ServerStandUpCm`)에서 `ServerHeightToleranceCm`(150) 넘게 어긋나면 서버가 서기 높이로 바로잡아 저장하고 **보정은 보내지 않습니다** — 실제 지면과 내비메시가 크게 다른 곳에서 정직한 클라이언트가 끌림을 반복하지 않게(서버 판정은 x·y만). 안이면 클라이언트 값을 그대로 둡니다(내비메시가 지형을 성기게 찍어 덮어쓰면 원격 캐릭터가 뜨거나 묻힘). 허용치 근거: 에디터 캡슐 떨어뜨리기 측정에서 정직한 차이 대륙 p99 43·최대 99cm(맵 가장자리 능선), 던전 최대 10cm(`jm_kit.world` `ground_z` 단계 + `NavGenerator --query near`).

알려진 한계: z(높이)는 서기 높이 ± 150cm 안에서 클라이언트 값을 믿습니다(그 안의 거짓 높이는 다른 사람 화면에만 보이고 판정에는 영향 없음 — 9번, 옛 "3m 넘게 어긋난 z 뒤 이동 전부 거부"는 SV8에서 해결. 봇은 A5.1부터 내비메시로 바닥 z를 보내고 보정의 z를 받아들임, D-293). 봇(당시 LoadTest, 지금 DummyClient)은 직선 이동만 해서 벽으로 둘러싸인 PlayerStart(궁수 계정)에서는 몬스터에게 가지 못합니다 — 길 찾기는 하지 않습니다(사용자 결정).
- 공격 중 이동 잠금은 [DESIGN_COMBAT_SKILL.md](DESIGN_COMBAT_SKILL.md)를 따릅니다.

## 구현 메모 (UI6, D-274)
- 조작(UI6, D-274): **Ctrl = 커서 모드 켜고 끄기**(커서는 숨겨져 있다가 나타날 때 항상 화면 가운데 — `ShowCursorCentered`, 커서를 보이게 하는 코드는 이 함수를 씀; `UJMUIManager::SetCursorMode` — `UpdateInputMode`가 "창 열림 또는 커서 모드"면 커서·게임+UI 입력, `IsCursorShown()`이면 마우스 카메라 회전·월드 좌클릭 공격을 막음), **Left Alt = 둘러보기**(`AJMMyPlayer::SetFreeLook` — 누른 순간의 카메라 yaw로 이동 방향 고정). 우클릭 `IA_CancelAim` → `OnRightClickInput`: 조준 중이면 취소, 커서가 보이면 `HandleCursorClick` → `PickAtScreen`(NPC·다른 플레이어·포털, 몬스터·드랍은 고르지 않음) — NPC·포털은 직선 자동 걷기(`TickAutoWalk`, 도착하면 NPC는 `InteractWithNpc`(F와 같은 분기), 포털은 멈추고 F 안내), 플레이어는 `UPlayerMenuWidget`/`WBP_PlayerMenu`(`WidgetNames::PlayerMenu`, `BP_GameMode.PlayerMenuWidgetClass`). 결과 없는 곳 클릭 = 메뉴 닫고 창이 없으면 커서 모드 끔, 숫자키(스킬 칸) = 커서 모드 끄고 조준. **자동 걷기를 멈춰야 하는 새 상태를 추가하면 `StopAutoWalk`(`UMyInteractionComponent`)를 부릅니다**(지금: 방향키·공격·숫자키·F·사망·순간이동·Room 이동·레벨 전환). 수치는 `MovementTable`의 `AutoWalk*`·`Pick*`.

## 미정
- 현재 JH_MMO 클라이언트의 카메라(쿼터뷰)와 Test의 검은사막식 마우스 회전 카메라 중 무엇을 쓸지
- 줌 범위, 점프/회피 도입 여부 (커서 모드 전환 키는 Ctrl로 정함 — UI6, D-274)
