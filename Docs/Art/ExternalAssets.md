# 외부 에셋

외부(Fab·Poly Haven·Mixamo)와 VARCO에서 가져오거나 직접 만든 에셋의 출처, 저장소에 없는 팩을 설치하는 법, 커밋 규칙을 다룹니다.

화풍 기준은 [ArtConcept.md](ArtConcept.md), 에셋 이름은 [AssetNaming.md](AssetNaming.md), VARCO 장비 제작은 [VarcoArmor.md](VarcoArmor.md)에 있습니다.

## 커밋 규칙

- Fab 출처 에셋은 새로 커밋하지 않습니다. 저장소가 공개라 커밋하면 재배포가 됩니다. 커밋하는 것은 CC0·VARCO·직접 만든 에셋뿐입니다.
- Fab 팩 폴더는 `.gitignore`로 빼고, 팩 에셋은 git 제외 팩 폴더 경로(`Content/ParagonProps` 등)를 그대로 참조하며, 재설치 방법을 이 문서에 적습니다.
- 이미 커밋된 Fab 출처 에셋(`Content/_ThirdParty`·`Content/Character/Rampage`)은 그대로 씁니다. 사용자가 두기로 한 것이므로 임의로 지우거나 옮기지 않습니다.

팩 원본을 고치지 않는 규칙과 커밋하는 텍스처의 크기 상한은 [UEClient/JM/AGENTS.md](../../UEClient/JM/AGENTS.md#외부-에셋과-텍스처)에 있습니다.

## 에셋 고르기

- Megascans는 쓰지 않습니다. 자연물·지면은 `KiteDemo`(대륙이 쓰는 것은 `Content/_ThirdParty/KiteDemo`에 git으로 추적하는 사본), 바위·석재는 `ParagonProps`(`Monolith/Rocks`·`Monolith/Ruins`), 소품은 VARCO로 만듭니다.
- `ParagonProps`의 `Dawn`·`Dusk`·`Agora`(MOBA 구조물)는 중세 판타지와 맞지 않아 쓰지 않습니다.

## 설치할 팩

외부 에셋은 용량과 라이선스 때문에 저장소에 올리지 않으므로 clone 뒤 직접 설치합니다. 엔진 버전은 Unreal Engine 5.8이고, 설치는 Fab 라이브러리 → Add to Project → `JM`입니다.

### `Content/ParagonRampage`

- `Content/ParagonRampage`(Paragon: Rampage)는 설치해야 합니다. 몬스터 메시와 일부 몬스터 스킬의 바위 메시·이펙트가 팩 경로를 그대로 참조합니다.
- 쓰던 이펙트 의존 대부분은 `Content/_ThirdParty/ParagonFX/Rampage`(git 포함)로 옮겼습니다.

### `Content/ParagonProps`

- `Content/ParagonProps`(Paragon: Props)는 던전 맵 `Continent01_Dungeon`과 대륙의 던전 입구 문틀이 `Monolith/Ruins` 메시를 팩 경로 그대로 참조하므로 설치해야 합니다. Fab 에셋이라 공개 저장소로 옮겨 커밋하지 않으며, 없으면 Ruins 장식이 보이지 않습니다.
- `Continent01`의 바위 메시·재질은 `Content/_ThirdParty/ParagonProps`(git 포함, 텍스처 2K)로 옮겨 팩이 없어도 보입니다.

### `Content/CoreC`

- `Content/CoreC`(Stylized Handpainted Modular Character Starter Kit: Male & Female + Outfit, 무료, https://fab.com/s/485d4e7206ec)는 플레이어 몸(남·여)이며 몸 부위는 키트 메시를 그대로 씁니다.
- `Content/CoreC`를 다시 설치하면 `SKM_CoreC_M/F_Base_Body_Combined`의 `hand_r`에 자식 소켓 `FX_Weapon_Bottom` (-9.611, 5.198, 1.949)과 `FX_Weapon_Top` (-39.772, -2.779, 69.161)을 다시 넣습니다(회전 0, 배율 1, 남녀 같음). 폴더가 git 제외라 소켓이 함께 사라지고, 빠지면 무기 궤적 이펙트가 나오지 않습니다.
  - 추가는 `SkeletalMeshTools.add_socket` → `set_socket_transform` → 저장입니다.
  - 무기·방패를 붙이는 장비 소켓 7개도 함께 사라지므로 `world_step`의 `sk_apply`로 되돌립니다. 위치 원본은 `UEClient/JM/Content/Python/jm_kit/kit_sockets.json`이고, 빠지면 장비가 손과 등에 붙지 않습니다.

## CC0 텍스처

던전 바닥·벽 재질(`Content/Environment/Dungeon/Materials/`)의 텍스처는 Poly Haven CC0(2K JPG 색·DirectX 노멀·ARM)입니다.

| 에셋 | Poly Haven 이름(제작자) | 쓰는 곳 |
|---|---|---|
| `T_FloorSlate_*`, `MI_Dungeon_FloorSlate` | Stone Tiles 02(Charlotte Baglioni) | 던전 바닥(같은 텍스처의 `MI_Dungeon_StationSlate`는 정거장 바닥) |
| `T_WallBlock_*`, `MI_Dungeon_WallBlock` | Medieval Blocks 03(Rob Tuytel) | 던전 벽 |
| `T_WallBrick_*`, `MI_Dungeon_WallBrick` | Stone Brick Wall 001(Dimitrios Savva, Rico Cilliers) | 예비 |

## VARCO로 만든 에셋

- `Content/Environment/{Village,Dungeon}/Props/<이름>/`은 VARCO 3D로 만든 소품입니다. 마을 6종(Banner, Cart, InnTent, LeatherCrate, MarketStall, TradeAwning)과 던전 6종(WallTorch, Brazier, Sarcophagus, BonePile, WeaponRack, GuardianStatue)입니다.
  - 마을·사냥터·던전 꾸미기로 더한 것은 건물 4종(`Village/Architecture/{Smithy,Inn,Storehouse,RuinedTower}`), 마을·사냥터 소품 11종(`Village/Props/{Well,NoticeBoard,LampPost,TrainingDummy,Fence,FlowerBed,Anvil,BeastHut,BeastTotem,WreckedWagon,Rowboat}`), 던전 제단(`Dungeon/Props/RuinedAltar`)입니다. 원화는 `SourceArt/Concept/NpcMap/`에 있습니다.
  - 성벽·문 4종(`Village/Architecture/{Palisade,Rampart,GateFrame,ClosedGate}`)과 공용 소품 2종(`Common/Props/{Campfire,CratesBarrels}`)도 VARCO로 만들었습니다.
  - 컨셉·멀티뷰는 마을 소품이 `SourceArt/Concept/`(git 포함), 던전 소품이 `UEClient/JM/SourceArt/Concept/`(git 제외)에 있습니다.
- `Content/Character/Npc/{GeneralMerchant,AuctionClerk,WatchCaptain,Blacksmith,Innkeeper,Storekeeper,GateGuard,Ferryman}/`은 VARCO 3D로 만든 마을 NPC의 몸·부착물·동작입니다. 원화는 `SourceArt/Concept/NpcMap/`에 있습니다.
- `Content/Character/Monster/{Goblin,Priest}/`는 VARCO 3D로 만든 고블린과 사제의 몸·부착물·동작입니다. 원화는 `SourceArt/Concept/NpcMap/`에 있습니다.
- `Content/Character/Monster/{Wolf,HornBeast,Guardian}/`은 VARCO 3D로 만든 늑대·짐승인·수호자의 몸입니다. 늑대·짐승인 동작은 VARCO 동작과 직접 만든 키이고, 수호자 동작은 매니퀸용 동작을 `RTG_Mannequin_Guardian`으로 리타깃한 것입니다.
- `Content/FX/Proj/LightArrow/SM_Proj_LightArrow`는 VARCO 3D로 만든 빛의 화살 메시입니다. 원본 FBX는 `UEClient/JM/SourceArt/SK2/LightArrow.fbx`(git 제외)입니다.
- 스킬 아이콘 `Content/UI/Icons/Skill/T_Icon_Skill_{2002,2003,3002,3003,4002,4003}`과 아이템 아이콘 `Content/UI/Icons/Item/T_Icon_Item_{8001~8004,8051~8055}`는 VARCO GenerateImage로 자체 디자인한 그림이고, 원본은 `SourceArt/UI/Icons/{Skill,Item}/*.png`입니다.
- 로그인 배경 `Content/UI/Login/T_LoginBackground`는 VARCO GenerateImage로 만든 그림입니다.
- 아이템 아이콘 그림은 흰 배경을 투명 처리(테두리에서 채우기 + 1px 줄임·흐림)하고 여백 8%로 가운데 맞춥니다. 가져오기는 `world_step` `ui_import_texture`(`compress` `ui`)입니다.

## 직접 그린 이미지

- 하드웨어 커서 `Content/Slate/Cursors/Cursor_{Default,Hand,Talk}{,@1.5x}.png`(핫스팟 화살표 끝)는 `SourceArt/Cursors/draw_cursors.py`로 Python(PIL)으로 그린 것입니다. 커서 설정(`DefaultEngine.ini`의 `HardwareCursors`)은 [Client/UI.md](../Client/UI.md#커서)에 있습니다.
- `Content/UI/Frame/T_UI_*`는 `SourceArt/UI/out/*.png`이며 생성 스크립트는 `SourceArt/UI/draw_ui_frame.py`(Claude가 PIL로 그림, 시안 `SourceArt/UI/mock.png`)입니다. 가져오기는 `world_step` `ui_import_texture`입니다.

## 글꼴

- 본문·숫자 글꼴 Pretendard(SIL OFL 1.1, `LICENSE.txt` 함께): `Content/UI/Fonts/FF_Pretendard_{Regular,Medium,Bold}`, `F_Body`, 원본 `SourceArt/Fonts/Pretendard/`.
- 창 제목·NPC 이름표 글꼴 Noto Serif KR SubsetOTF(SIL OFL 1.1, `LICENSE.txt` 함께): `FF_NotoSerifKR_{SemiBold,Bold}`, `F_Title`, 원본 `SourceArt/Fonts/NotoSerifKR/`.

## 애니메이션

- 모션 출처는 이 문서에 기록합니다.
- Mixamo 원본 FBX(`UEClient/JM/SourceArt/Mixamo/`)는 재배포할 수 없어 `.gitignore`(`UEClient/**/SourceArt/**/*.fbx`)로 뺍니다. 가져온 uasset과 리타깃 결과는 커밋합니다.
- Mixamo 다운로드 설정은 모두 같게 합니다. 캐릭터 업로드 없이 기본 Y Bot, Format FBX Binary, 30fps, Keyframe Reduction none, 애니메이션은 Without Skin, 이동 동작은 In Place를 켭니다. Y Bot 메시만 한 번 With Skin·T-Pose로 받습니다. 파일 이름은 Mixamo 동작 이름 그대로 두면 `MX_<CamelCase>`로 가져옵니다.
- Mixamo 팩 다운로드에는 In Place 옵션이 없으므로, 가져온 뒤 `retarget_strip_drift`로 제자리 처리합니다.

가져오기·리타깃 순서는 `editor-mcp` 스킬, 시퀀스 이름 규칙은 [AssetNaming.md](AssetNaming.md#애니메이션)에 있습니다.
