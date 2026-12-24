# 캐릭터 외형과 장비 표시

플레이어 캐릭터의 몸 구성, 장비 슬롯별 표시, 피부 마스크와 헤어, 장착 변경 반영을 다룹니다. 지킬 규칙은 [UEClient/JM/AGENTS.md](../../UEClient/JM/AGENTS.md)에 있고, 이 문서는 구조와 그 이유를 설명합니다.

슬롯과 장착 규칙은 [Docs/Design/CharacterEquipment.md](../Design/CharacterEquipment.md), 장착 검증과 방송은 [Docs/Server/ItemsTrade.md](../Server/ItemsTrade.md#장착)에 있습니다.

## 몸 구성

- 몸은 Fab CoreCharacters 키트의 체형별 `Body_Combined`가 얼굴과 몸을 함께 그리고, 눈·이·헤어만 따로 메시입니다. 키트는 `Content/CoreC`(git 제외)에 설치하고 경로와 기본 재질은 `BodyTable`에서 읽습니다.
- 보이는 몸이 Leader입니다. 캐릭터 기본 `Mesh`가 키트 `Body_Combined`(얼굴과 몸)를 그리며 애니메이션을 재생하고, 눈·이·헤어와 스켈레탈 장비 슬롯 4개는 Leader Pose로 따라갑니다.
- 정적 장비 슬롯 3개(머리·무기·보조손)는 본·소켓에 붙이고, 소켓과 상대 변환은 `ItemTable`의 `AttachSocket`·`AttachM`·`AttachF`가 정합니다.
- 부위 컴포넌트는 리더 기준 bounds(`bUseBoundsFromLeaderPoseComponent`)를 씁니다. 부위 메시 자체 bounds는 기준 자세라 팔을 뻗는 동작에서 잘못 컬링될 수 있습니다.
- 장비 표시 방식은 `UEquipmentAppearance`(추상) 뒤에 있고 지금 구현은 `ULeaderPoseAppearance`입니다. 메시 병합·Mutable로 바꿀 때는 이 클래스만 바꿔 끼웁니다(`AppearanceClass`).

## 슬롯별 표시

- 머리(Head)는 정적 메시를 `head` 본에 붙이고, 체형별 전용 헤어로 바꾸거나 없으면 헤어를 숨깁니다.
- 상의(Top)는 스켈레탈 메시를 Leader Pose로 붙이고 몸통을, 아이템에 따라 팔도 숨깁니다.
- 하의(Bottom)는 스켈레탈 메시를 Leader Pose로 붙이고 다리를 숨깁니다.
- 장갑(Gloves)은 스켈레탈 메시를 Leader Pose로 붙이고 손을 숨깁니다.
- 장화(Boots)는 스켈레탈 메시를 Leader Pose로 붙이고 발을 숨깁니다.
- 무기(Weapon)는 정적 메시를 전투 중에는 손 소켓, 비전투에는 등 소켓에 붙입니다.
- 보조손(Offhand, 방패)은 정적 메시를 `hand_l` 본의 `ShieldSocket_L` 소켓에 붙입니다. 앞면이 손등 쪽, 팔뚝에 찬 자세입니다.

## 무기와 방패

- 파지 보정은 장갑에 지정된 무기 ID가 장착 무기와 같을 때만 체형별 값으로 손 소켓 기준 회전·이동을 더합니다. 등 부착과 보조손은 원래 변환을 씁니다.
- 무기 레이어의 왼팔은 방패를 든 자세이므로, 방패가 있으면 `UJMAnimInstance.LeftArmOverrideAlpha` = 0으로 그대로 두고 없으면 1로 맨손 포즈를 덮습니다.

## 피부 마스크와 헤어

- 피부 마스크는 전신의 몸 재질에 적용합니다. 상의는 몸통과 팔, 하의는 골반과 다리, 장갑은 손, 장화는 발을 가릴 수 있습니다.
  - Hide 값은 가장 큰 값을 쓰고, 손목·발목 길이는 그 영역을 숨기는 아이템에서 읽습니다.
  - 지정된 상의와 장갑을 함께 입으면 그 조합의 손목 길이(`SleeveKeepCm`)를 우선합니다.
- 손목·발목 근처는 남겨 옷 끝과 손·발 사이에 틈이 보이지 않게 합니다. 목·손목·발목 경계는 옷이 덮어야 하고(칼라·소매·장갑·밑단·장화 겹침), 경계 수치는 체형마다 다릅니다.
- 장착 변경마다 최종 장착 목록에서 피부 마스크를 다시 계산합니다. 장갑을 벗으면 상의의 손목 길이가 돌아옵니다.
- 헤어는 투구의 체형별 전용 메시(`HelmetHairM`·`HelmetHairF`)가 로드되면 그것을 보이고, 없으면 `HideHair`를 따릅니다. 투구를 벗으면 원래 헤어가 돌아옵니다.

## 장착 변경 반영

- 장착이 바뀌면(`SC_CHANGE_EQUIP`) 클라이언트는 받은 itemId로 `ItemTable`을 조회해 메시를 바꾸고 몸 마스크를 다시 계산합니다. 스탯은 계산하지 않고 서버가 준 값을 그대로 씁니다.
- 늦게 끝난 옛 에셋 로드는 요청 번호로 버려 새 외형을 덮지 않게 하고, 방에 들어가기 전에 체형 2개와 장비 전체를 미리 로드합니다.

## 장비 메시 기준

- 스켈레탈 장비 메시(무기·방패 같은 스태틱 메시는 제외)는 키트 의상과 같은 뼈대(본 89개, 이름·순서·바인드 포즈)여야 하고 `jm_kit.skeleton_check`로 검사합니다. 검사를 반드시 통과시키는 규칙과 뼈대가 다를 때 생기는 일은 [UEClient/JM/AGENTS.md](../../UEClient/JM/AGENTS.md#장비와-아이템-외형)에 있습니다.
  - 남녀는 바인드 포즈가 달라 장비 메시를 체형별로 따로 만듭니다.
- 장비 설정 `UEClient/JM/Content/Python/jm_kit/items.json`의 `row_id`는 기존 행의 슬롯을 확인한 뒤 새 메시로 교체할 때 씁니다. 지정하지 않은 행은 기존 메시 경로로 찾습니다.
