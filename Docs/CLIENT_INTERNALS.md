# CLIENT_INTERNALS

이 문서는 UE 클라이언트(`UEClient/JM/Source/JM/`) 공통 기반(폴더와 매니저·부품, HUD 갱신 델리게이트, 서버 접속·송신 워커, 개발용 콘솔 명령·변수, UI 확인 도구, 위젯 BP 커맨드렛 조작)의 구현 상세입니다. 작업할 때 지켜야 할 규칙과 함정은 [UEClient/JM/CLAUDE.md](../UEClient/JM/CLAUDE.md)에, 기능별(Room 이동·던전·파티·경매·퀘스트·조작·UI 화면) 상세는 각 설계 문서의 "구현 메모" 절([DESIGN_PARTY_DUNGEON.md](DESIGN_PARTY_DUNGEON.md)·[DESIGN_ITEMS_TRADE.md](DESIGN_ITEMS_TRADE.md)·[DESIGN_CONTROL_CAMERA.md](DESIGN_CONTROL_CAMERA.md)·[DESIGN_UI.md](DESIGN_UI.md))에 있습니다.

## 1. 폴더와 매니저·부품·Tick 순서 (CC9, D-327)

- 폴더(CC9, D-327): `Managers/` = 서버 사본을 들고 있는 GameInstanceSubsystem 8개(`JMDataManager`·`JMObjectManager`·`JMInventoryManager`·`JMTradeManager`·`JMShopManager`·`JMAuctionManager`·`JMPartyManager`·`JMQuestManager`) + 전투 연출 `JMFxManager`(CC12, D-340 — 스킬·피격 이펙트, 투사체 연출, 공격자별 마지막 스킬·맞으면 멈출 투사체 기록. `UJMObjectManager`는 `PlayAttack`에서 `NoteAttack`(시전자가 없어도 기록)·`PlayAttackFx`(방향·몽타주 다음), `HandleDamage`에서 `OnHit`을 알리고, 내 시전 선반영은 `UMyCastComponent`가 `SpawnSkillFx`를 직접 부름. FxManager는 `UJMObjectManager::FindObject`로 읽기만 함), `Game/` = 게임 모드·GameInstance·드랍·투사체 액터. **내 캐릭터 `AJMMyPlayer`는 입력·카메라·외부 호출 창구만 두고 일은 `Player/Components/`의 부품이 합니다** — `UMyMoveSyncComponent`(이동 송신·보정 순번·이동 입력·레벨 전환 잠금), `UMyCastComponent`(시전 선반영·롤백·조준·쿨타임·이동 잠금·범위 표시), `UMyInteractionComponent`(F 안내·NPC·포털·줍기·커서 피킹·플레이어 메뉴·자동 걷기). 부품 Tick은 꺼져 있고 `AJMMyPlayer::Tick`이 상호작용 → 조준 → (사망·전환이면 멈춤) → 자동 공격 → 이동 송신 순서로 부릅니다. BP에 값이 든 입력 UPROPERTY·카메라·범위 표시 데칼은 액터에 있습니다(옮기면 `BP_MyPlayer` 값이 사라짐). 밖에서 부르는 함수(`ConfirmCast`·`PickAtScreen` 등)는 액터의 래퍼를 씁니다.

## 2. HUD·채팅 갱신 델리게이트 (CC9, D-327)

- HUD·채팅 갱신(CC9, D-327): 패킷 처리·매니저·부품은 HUD·채팅 위젯을 직접 찾지 않습니다. 내 캐릭터 표시는 `UJMObjectManager`의 `OnMyStatsChanged`(`FJMMyStats` — 정체·HP·MP·경험치 중 넣은 항목만)·`OnMyQuickSlotsChanged`·`OnMyCooldown`·`OnDungeonStateChanged`·`OnInteractPromptChanged`, 채팅 기록 줄은 `UJMUIManager::AddChatLine`(`OnChatLine`)으로 알리고 `UCombatHudWidget`·`UChatWidget`이 `NativeConstruct`에서 구독합니다. **HUD에 새 표시를 넣으면 같은 방식(델리게이트 + 위젯 구독)으로 넣습니다.** 한 곳에서만 쓰는 1:1 창(가입 결과·부활 창·플레이어 메뉴)은 지금처럼 `GetWidget`으로 찾습니다.

## 3. Network — 서버 접속·하트비트·송신 워커 (CC2, D-326 · D-220·D-226)

- 서버 접속(CC2, D-326): 주소·포트·타임아웃은 `Config/DefaultGame.ini` `[/Script/JM.JMNetworkManager]` `ServerHost`·`ServerPort`·`ConnectTimeoutSec`(명령줄 `-ServerHost=`·`-ServerPort=`가 우선 — 다른 PC 서버에 붙을 때). `ConnectToServer`는 바로 돌아오고 백그라운드 스레드가 접속한 뒤 결과만 게임 스레드로 넘깁니다(`IsConnecting()`, 실패 이유는 로그 `Connect host:port -> refused|timeout|bad address|cancelled`). **연결되지 않은 동안 로그인 화면은 아무 요청도 보내지 않습니다**(로그인·가입 버튼 꺼짐) — 로그인 화면에 서버 요청을 추가하면 `ULoginWidget::GetConnectedNetManager`를 거칩니다. 시험용 자동 로그인은 연결된 순간(`RefreshServerStatus`) 실행됩니다.
- 하트비트(`CS_PING`, D-220·D-226)는 **송신 워커 스레드**(`FSendWorker::Run`)가 보냅니다 — 게임 스레드가 맵 로딩으로 멈춰도 서버의 유휴 타임아웃에 걸리지 않게. 송신 큐는 생산자 하나(게임 스레드)·소비자 하나(워커) 구조이므로 워커에서 큐에 넣지 않고 소켓으로 직접 보냅니다. 받은 패킷의 처리는 게임 스레드(`UJMNetworkManager::Tick`)입니다.

## 4. 개발용 콘솔 명령·콘솔 변수 (CC7, D-328 · CP1, D-211~D-214)

- 개발용 콘솔 명령(`Debug/JMCheatManager`의 `UJMCheatManager` — `AJMPlayerController`의 `CheatClass`, 엔진이 출시(Shipping) 빌드에서는 CheatManager를 만들지 않으므로 출시 빌드에 없음(CC7, D-328) — `Give`·`Equip`·`Shop*`·`Portal`·`Party*`·`Auction*`·`MailClaim`·`Quest*`·`NetMoveStats`·`AutoAttack`·`AttackStats`, D-160 — 지우지 않음): 인자는 코드 참고, `Give`는 서버 `[Debug] DevCommands=true`가 필요합니다. `Portal [id]`는 포털 사용 요청(생략하면 가장 가까운 포털 — 서버가 거리를 검사하므로 포털 반경 안에 있어야 함). `PartyInvite <이름>`·`PartyRespond <0|1>`·`PartyLeave`·`PartyShow`(내 파티를 로그로)는 파티 창·플레이어 메뉴가 보내는 것과 같은 요청입니다. `AuctionOpen [0|1]`(0 = 조회 모드, 1 = 시야 안 경매 NPC)·`AuctionSearch [검색어] [정렬 0~2] [내림 0|1]`·`AuctionSort <정렬> [내림]`·`AuctionPage <쪽>`·`AuctionMy`·`AuctionRegister <itemId> <수량> <1개당 가격>`·`AuctionBuy <id> [수량]`·`AuctionCancel [id]`(0이면 내 첫 등록)·`MailClaim`(id 0 = 목록의 첫 것)·`AuctionTab <0~3>`·`AuctionShow`(목록을 로그로)·`AuctionClose`는 경매 창이 보내는 것과 같은 요청입니다. `QuestTalk`(시야 안 퀘스트 NPC의 대화 창)·`QuestRequest <questId>`·`QuestLog`·`QuestShow`(내 퀘스트를 로그로)·`QuestClose`는 퀘스트 창·F·L 키와 같은 요청입니다. `CursorMode <0|1>`·`FreeLook <0|1>`·`RClick [x y]`·`LClick [x y]`(뷰포트 픽셀, 생략하면 화면 가운데)·`RClickObject <id> [portal 0|1]`·`PlayerMenu <trade|party|close>`·`InteractShow`(커서·자동 걷기 상태와 화면 안 대상의 id·화면 좌표)는 UI6 커서 모드 조작과 같은 처리입니다(고정 카메라 `pie_view`에서 `InteractShow`로 좌표를 얻어 `RClick`). `ShowView [0|1]`·`ShowMonsterAi [0|1]`(ED2, D-373 — 인자를 빼면 켜고 끄기를 바꿈)은 `UJMDebugDrawSubsystem`이 PIE 화면에 그리는 개발 표시입니다: `ShowView` = 내 발밑에 서버 시야 원 R(들어옴, 하늘)·R+H(나감, 파랑, `DT_WorldTable`의 지금 레벨 행)와 화면 왼쪽 위에 받은 몬스터·플레이어·NPC·드랍 수, 켜져 있는 동안 캐릭터가 시야에 들어오고 나갈 때 그 순간 수평 거리를 `LogJMCheat`에 남김(죽어서 사라진 것도 나감으로 찍힘). `ShowMonsterAi` = 몬스터마다 어그로(빨강)·무리 호출(주황)·거리 유지(청록) 원은 몬스터 자리, 배회(초록)·추격 제한(노랑) 원은 처음 받은 자리(`home?` — 서버 홈은 패킷에 없어 추정, 시야 밖에서 움직이다 들어온 몬스터는 어긋남). 색은 에디터 마커 미리보기의 AI 반경과 같고, 엔진 디버그 글꼴에 한글이 없어 화면 글자는 영문이고, 디버그 캔버스라 MCP·창 캡처에는 원만 찍히고 글자는 안 찍힙니다(확인은 들어옴·나감 로그). `Interact`(F 키와 같음 — 줍기·NPC·포털)·`QuickSlotSet <칸 1~5> <itemId>`(HUD 칸에 끌어 놓기)·`QuickSlot <칸>`(숫자 키)·`TradeOffer <itemId> [수량]`(거래 제시 단계의 인벤토리 우클릭)은 A7.4 시연 자동 플레이(D-311)용 — 아이템 요청은 서버의 최소 간격(`ItemMinIntervalMs`) 때문에 같은 프레임에 둘을 보내면 뒤의 것이 거부됩니다. `Give`·`Equip`·`Shop*`·`Portal`·`Party*`·`Auction*`·`MailClaim`·`Quest*`·`NetMoveStats`·`AutoAttack`·`AttackStats`·`AimProbe`·`ApproachMonster`와 `jm.` 콘솔 변수(CP1)는 `WorldTools.world_step`의 `pie_exec`로도 보낼 수 있습니다(Claude가 PIE에서 마우스 없이 확인할 때 — 명령을 추가하면 `jm_kit/world.py`의 `_PIE_EXEC_EXACT`에도 넣음).
- 스킬·공격 선반영(CP1, D-211~D-213) 개발용(출시 빌드 제외): 콘솔 변수 `jm.NetLagMs`(왕복 지연)·`jm.NetLagJitterMs`(± 흔들림) — `FNetworkSession`이 게임 스레드에서 송신·수신을 절반씩 늦춤(같은 프로세스의 PIE 창 전부에 적용), 콘솔 명령 `AutoAttack <횟수> [칸]`(시전할 수 있게 되는 첫 프레임마다 시전)·`AttackStats [reset 0/1]`(보낸·확정·거부·사유별 수를 로그로). 조준 거리 점검(GP6): `AimProbe [칸]`(가까운 몬스터마다 XY 거리·클라이언트 기준(사거리 + 몸 반경)·서버 허용(사거리 × 1.1 + 몸 반경)·속도와 지금 고를 대상 id를 로그로), `ApproachMonster <id> <cm> [칸]`(그 몬스터 중심까지 XY 거리 cm에 ±3cm로 서서 그쪽을 봄 — 평소 이동 패킷, 칸을 주면 몬스터가 멈춰 있을 때만 도착으로 보고 다음 틱에 점검을 남긴 뒤 시전. 높낮이는 바꾸지 않으므로 먼 활 시험은 카메라 높이를 따로 맞춤). PIE 측정 때는 에디터가 뒤에 있으면 초당 3~4프레임으로 떨어져 결과가 틀리므로 `bThrottleCPUWhenNotForeground`를 끄고 잽니다([UEClient/JM/CLAUDE.md](../UEClient/JM/CLAUDE.md) "알려진 함정"의 백그라운드 스로틀, 끝나면 되돌림).

## 5. UI 확인 도구 (UI1·UI3·UI7)

- PIE 위젯 조작(`ui_pie`, UI7, D-275): Claude가 PIE 위젯을 조작할 때는 `world_step` `ui_pie`(`{"actions": [["set", 이름, 글자], ["type", 이름, 글자](바뀜 이벤트까지), ["click", 이름](꺼진 버튼은 누르지 않음), ["enter", 이름], ["read", 이름]]}`, 2인 PIE에서 같은 이름의 위젯이 다른 창에도 있으면 `"owner": "WBP_Auction"`처럼 창을 정함 — 한 호출 안에서는 프레임이 진행되지 않으므로 서버 응답은 다음 호출에서 읽음), 창 틀 확인은 `ui_frame`(UI9 — `{"world", "owner": "WBP_Quest", "move": [dx, dy], "close": true}`, 지금 레벨의 창 틀만 골라 `MoveBy`·`CloseByButton`을 부르고 옮긴 거리를 돌려줌, 크기 값은 0으로 나와 쓰지 않음), 에디터 월드 촬영은 `ui_shot`, PNG → UI 텍스처는 `ui_import_texture`.
- 공용 UI 스타일(UI1, D-270): 확인은 개발 콘솔 `UIToggle <창 이름>`(`WidgetNames`)·`Shot showui`(UI 포함 캡처, PIE를 1920×992 별도 창으로)·`world_step` `pp_fonts`.
- 창 틀(UI3, D-271): WBP 위젯 이름·색은 `world_step` `ui_tree`로 덤프.

## 6. 위젯 블루프린트 C++ 조작 (커맨드렛, UE 5.6에서 확인)

- **위젯 블루프린트 C++ 조작**(커맨드렛, UE 5.6에서 확인): 새 위젯은 변수 여부와 관계없이 **모두** `WidgetBP->OnVariableAdded(Name)`로 GUID를 등록해야 컴파일 ensure가 나지 않습니다. 삭제는 `WidgetTree->RemoveWidget` → `Rename(nullptr, GetTransientPackage())` → `OnVariableRemoved` 순서. WBP 생성은 `FKismetEditorUtilities::CreateBlueprint(Parent, Package, Name, BPTYPE_Normal, UWidgetBlueprint::StaticClass(), UWidgetBlueprintGeneratedClass::StaticClass())`, 텍스처 가져오기는 `UAssetImportTask` + AssetTools(`Build.cs`에 `AssetTools`, 위젯이면 `UMG`·`UMGEditor`·`Slate`·`SlateCore` 임시 추가).

## 7. 키 배치 (2026-12-03 기준)

키 이름은 입력 매핑 에셋 `Content/Input/IMC_Default`에 있고(에디터에서 확인), 받는 함수는 C++입니다. 새 키를 쓰기 전에 이 표와 `IMC_Default`를 함께 봅니다. 키를 바꾸거나 더하면 이 표도 고칩니다.

| 키 | 입력 | 받는 곳 | 하는 일 |
|---|---|---|---|
| W·A·S·D | `IA_Move` | `AJMMyPlayer::Move` | 이동(자동 걷기를 멈춤) |
| 마우스 이동 | `IA_MouseLook`·`IA_Look` | `AJMMyPlayer::Look` | 카메라 회전 |
| 좌클릭 | `IA_Attack` | `AJMMyPlayer::OnAttackInput` | 기본 공격(커서 모드에서는 공격 없음) |
| 우클릭 | `IA_CancelAim` | `AJMMyPlayer::OnRightClickInput` | 조준 취소, 커서 모드면 NPC·포털 자동 걷기·플레이어 메뉴(UI6) |
| 1~5 | `IA_Skill1`·`IA_QuickSlot2`~`5` | `AJMMyPlayer::OnQuickSlotInput` | 액티브 칸(스킬·소비 아이템) |
| F | `IA_Interact` | `AJMMyPlayer::OnInteractInput` | 줍기·NPC·포털 |
| I | `IA_Inventory` | `AJMMyPlayer::OnInventoryInput` | 인벤토리 창 |
| P | `IA_Party` | `AJMMyPlayer::OnPartyInput` | 파티 창 |
| K | `IA_Auction` | `AJMMyPlayer::OnAuctionInput` | 경매 창 조회 모드 |
| L | `IA_Quest` | `AJMMyPlayer::OnQuestInput` | 퀘스트 목록 |
| 왼쪽 Ctrl | (BindKey) | `AJMPlayerController::OnCursorModeToggle` | 커서 모드 켜고 끄기(D-274) |
| 왼쪽 Alt(누르는 동안) | (BindKey) | `AJMPlayerController::OnFreeLookPressed`·`Released` | 둘러보기 |
| Esc | (BindKey) | `AJMPlayerController::OnEscapePressed` | 플레이어 메뉴·시스템 메뉴 닫기 |

- `IA_Trade`·`IA_PartyInvite` 에셋은 남아 있지만 C++가 바인딩하지 않습니다(T·G 키는 D-274에서 없앰 — 거래·파티 초대는 플레이어 메뉴).
- 시험 캐릭터 `ATestPlayer`는 `IA_Skill1`·`IA_QuickSlot2`를 스킬 1·2로 따로 받습니다.
- 서버 없는 시험 명령(`ATestPlayer`, TestLevel 전용): `TestEquip`·`TestFx`, 그리고 `TestMonster <종류|0> <동작> [값]`(GP1) — 가짜 `ObjectInfo`로 `BP_Npc`를 만들어 서버 스폰과 같은 외형 경로를 탐. 동작 `spawn [배율]`(내 앞 3m부터 2.5m씩 한 줄)·`attack`·`hit`·`dead`·`move <cm/s>`·`stop`·`scale <배율>`·`clear`, 보스 패턴 미리보기(ED4, D-375) `pattern <MonsterSkillTable 행|0 = 지금 단계 행 차례로>`·`phase <단계>`·`reset`(경고 데칼·돌진·몽타주 지연을 실제 게임 함수로, 왼쪽 위 `[BossPreview]` 줄과 몬스터 둘레 선택 사거리 원, 로그 `BossPreview:`), 종류 0 = 전부. `TestDeath <attack 초|dead|revive>`(GP8) — 실제 게임과 같은 `OnDead`·`OnRevive`로 사망·부활 연출(`attack`은 기본 공격 뒤 그 초에 사망, 넣기 동작 도중 사망 재현용). `AutoScript`(또는 `Saved/TestAuto.txt`)에서는 `monster <종류> <동작> [값]`·`slomo <배율>`·`shot <이름>`(UI 없이 `Saved/Screenshots`에 저장)도 씁니다.

