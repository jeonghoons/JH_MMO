# 아트·장비 컨셉 (Phase MC)

목표 기준만 기록합니다. 근거와 결정 이력은 [DECISIONS.md](DECISIONS.md) 2026-11-04 항목에 있습니다. 이 문서의 값은 모두 확정값이며, 바꿀 때는 DECISIONS에 새 항목을 추가합니다.

## 1. 스타일
- **반실사 판타지 — 스타일라이즈드와 실사의 중간**(2026-11-04 MC2.1b에서 고사실을 수정), 서양 중세 판타지 세계관. 기준은 베이스 바디 키트(Fab CoreCharacters)의 얼굴·피부다. 특징:
  - 인체 비율과 조명 반응은 실사(PBR), 텍스처는 손으로 다듬은 듯한(painterly) 질감 — 만화 윤곽선·셀 셰이딩·망점은 쓰지 않는다(단, 몸·헤어는 키트 원본 머티리얼을 그대로 써서 그림자 망점이 있음 — 2026-11-04 MC1.2 사용자 결정).
  - 장식은 또렷하게: 금속 세공, 자수, 천·가죽·금속의 겹침, 술·끈. 형태가 읽히는 정도로 단순화한다.
  - 몸에 맞는 우아한 실루엣, 미형 얼굴.
- **디자인은 자체 제작**: 참고 게임의 이름을 프롬프트에 넣지 않고, 실제 갑옷 세트·캐릭터·로고·문양을 따라 만들지 않는다. 위 시각적 특징만 기준으로 삼는다.
- 비율은 UE 매니퀸(Manny/Quinn) 체형 그대로. 머리를 키우거나 팔다리를 늘리지 않는다(리타게팅 없이 매니퀸 모션을 쓰기 위해). 몬스터 Rampage(Paragon)와 같은 화면에 서도 어색하지 않아야 한다.
- 화면 기준: 기본 카메라(붐 4.5m, 피치 −15°, FOV 90°)에서 **10m 거리(약 110px)에서 티어가 구분**되고, 50m(약 33px, 시야 한계)에서는 실루엣만 보이면 된다(수치는 DECISIONS 2026-10-31 A1.3b 측정값).

## 2. 장비 티어 — 외형은 재질로, 등급은 데이터로
| 티어 | 1차 제작 | 재질·실루엣 | 주조색 |
|---|---|---|---|
| 천 (Cloth) | O | 여행자·수도사풍. 리넨·양모를 겹쳐 입고 자수 테두리, 가죽 벨트·끈. 몸에 붙는 실루엣, 금속은 버클 정도 | 생지 베이지·흙갈색, 포인트 짙은 청색 |
| 가죽 (Leather) | 후속 | 두꺼운 가죽·스터드, 어깨·무릎 덧댐, 실루엣 약간 넓어짐 | 적갈색·암갈색 |
| 판금 (Plate) | O | 세공 문양을 새긴 강철 판금, 금 트림, 가죽 끈. 각진 실루엣, 어깨·팔꿈치·무릎 보호대 | 회색 강철 + 금색 트림 |

- 1차 범위 = **천·판금 2세트 × 6슬롯**(머리/상의/하의/장갑/장화/무기), 세트마다 **한손검·활**을 포함 → 세트당 7개, 합계 14개.
- 티어끼리는 **실루엣이 먼저 다르고**(천은 몸에 붙음, 판금은 각지고 넓음) 색은 그다음이다. 같은 세트의 6부위는 주조색·트림을 맞춰 한 벌로 보이게 한다.
- 등급(Common/Uncommon/Rare)은 `ItemTable` 데이터에만 있고 **외형은 바꾸지 않는다**. 아이콘 테두리 색으로만 구분: Common 회색 `#9D9D9D`, Uncommon 녹색 `#1EFF00`, Rare 청색 `#0070DD`, Epic(03등급) 보라 `#A335EE`(D-271). 실제 값은 `UIStyleTable`의 `Grade_*` 행.
- 맨손(무기 없음)은 `ItemTable` 행이 없고 외형 변화도 없다.

## 3. 슬롯별 제작 기준
예산은 DECISIONS 2026-11-04 "모듈형 범위·예산"과 MC2.1b 수정. 장비 합계 약 2.5만 + 몸(얼굴·눈·이·헤어) LOD0 남 약 3.7만 / 여 약 4.9만, **LOD 3단계(100·50·25%)**로 멀리 있는 캐릭터는 가볍게. 텍스처 2048.
**장식 디테일은 지오메트리가 아니라 노멀·러프니스 맵으로 표현**한다(장비 예산 유지). Remesh 후 디테일이 얼마나 남는지는 MC2.2 첫 아이템에서 확인한다.

| 슬롯 | 메시 종류 | 삼각형 예산 | 가리는 몸 부위 | 제작 메모 |
|---|---|---|---|---|
| 몸(얼굴·헤어 포함) | 스켈레탈(키트 부위) | 키트 원본 유지(LOD0 남 3.7만 / 여 4.9만) | — | Face·Eyes·Teeth·Hair·Torso(팔 포함)·Hands·Legs·Feet. Fab CoreCharacters 키트 부위 메시 그대로(2026-11-04 재작업) |
| 머리 | 정적, `head` 본 | 4천 | hair | 천 = 두건·후드, 판금 = 투구. 정면 방향 확인(프로토타입에서 뒤를 봄) |
| 상의 | 스켈레탈 | 6천 | torso (+arms는 아이템별 데이터) | A-포즈 팔 각도(약 45°)로 생성. 칼라가 목 경계를 덮을 것 |
| 하의 | 스켈레탈 | 5천 | legs | 밑단이 장화 윗부분과 겹칠 것(발목 틈 방지) |
| 장갑 | 스켈레탈 | 2천 | hands | 손목 경계를 소매와 함께 덮을 것 |
| 장화 | 스켈레탈 | 3천 | feet | 발목 위까지 올라올 것 |
| 무기 | 정적, 손/등 소켓 | 5천 | — | 한손검·활. 비전투 시 등 소켓. 쥐는 각도·등 위치는 소켓 오프셋 데이터 |

- 어떤 부위를 숨기는지는 아이템마다 데이터로 둔다(예: 천 상의 = torso+arms, 판금 흉갑 = torso). 아이템별 값은 MC 데이터 단계에서 정한다.
- 단단한 것(머리·무기)은 정적 메시, 구부러지는 의상만 스켈레탈. 겹쳐 입기·어깨/망토는 후속.

## 4. 머티리얼·텍스처
- PBR 금속성/거칠기 워크플로, 텍스처 2048. **아이템 하나 = 머티리얼 1개**(드로우콜).
- 피부·헤어는 키트 원본 머티리얼(MC1.2). 피부 톤 선택 기능은 범위 밖.
- 의상 머티리얼은 프로토타입처럼 `two_sided`를 켜고(안쪽 면), 구멍 메움(`fill_all_mesh_holes`)은 쓰지 않는다(정상적인 소매·목 구멍까지 막힘).

## 5. 아이콘
- 최종 메시를 UE **SceneCapture**로 같은 각도·조명·투명 배경으로 촬영. 테두리(등급 색)는 UI에서 그린다.
- 규격: **512×512 PNG**, 원본은 `SourceArt/Icons/`, 임포트 이름 `T_Icon_<Item>`. 각도는 슬롯별 고정 — 무기 대각선 45°, 방어구 정면 3/4.
- 스킬 아이콘은 VARCO 2D 그림. 에셋 `Content/UI/Icons/Skill/T_Icon_Skill_<WeaponType>_<Slot>`, 원본 `SourceArt/Icons/`(같은 이름, 제작 원본 `Original/`), SkillTable `Icon` 열로 연결(DECISIONS 2026-11-10).

## 6. 이펙트
- 스킬 이펙트는 Paragon 이펙트를 `Content/FX/`로 **Duplicate**해 재사용하고, 부족하면 Fab 무료 에셋. 원본 팩 파일은 직접 고치지 않는다(DECISIONS 2026-10-19 방침).
- 선별 목록·역할·근거·제외 규칙·네이밍(`Content/FX/<분류>/P_<역할>_<이름>`)은 [FX_CATALOG.md](FX_CATALOG.md) (2026-11-10, Paragon 193개 분석 → 복제 89개: 공용 82 + 몬스터 전용 7).

## 7. 제작 파이프라인 (VARCO 기준)
1. 컨셉 이미지: VARCO `GenerateImage`. 원본은 `SourceArt/Concept/`에 보관.
2. 3D: `Generate3D`. 폴리 감소는 맞춤 도구가 UE `apply_simplify_to_triangle_count`로 슬롯 예산까지 줄인다(MC2.1 검증, 노멀 맵으로 겉모습 유지). VARCO `Remesh`는 첫 아이템에서 품질만 비교.
3. 임포트: FBX를 짧은 경로로 복사해 가져오고, 크기 정규화·정면 방향을 아이템마다 확인.
4. 맞춤·스키닝: MC2.1에서 다시 만든다(이전 `jm_modular.garment_fit`은 2026-11-04 삭제). 원칙 — 키트 기본 의상을 복제해 형상만 교체(뼈대·바인드 포즈·PA 상속, 가중치는 키트 의상에서 전이). 생성 이미지는 키트 의상 사진을 `EditImage` 원본으로 넣어 실루엣·비율을 유지한다(MC2.2 첫 시도에서 효과 확인). 큰 어깨 보호대는 몸통과 한 메시로 만들면 팔을 들 때 늘어나므로 작게 디자인한다.
5. 시각 검증: SceneCapture 시트(정면/측면/후면 × Idle·Walk·Attack)를 사용자가 승인하고 `TESTING.md`에 기록.

**프롬프트 공통 규칙** (프로토타입 부록 G에서 효과가 확인된 표현 + 스타일):
- 공통 끝말: `game asset, semi-realistic stylized fantasy MMORPG style, painterly hand-crafted PBR textures, clear ornate details, layered cloth leather and metal, isolated object, no background, plain white background` (MC2.2 첫 아이템에서 키트 바디와 나란히 보고 조정)
- 참고 게임 이름이나 실제 아이템 이름은 넣지 않는다.
- 의상: `ghost mannequin style with hollow invisible body, no person`, 상의는 `sleeves extended downward at about 45 degrees from the body in an A-pose`
- 정적 물체: 무기는 `side view, blade pointing up, no hand`, 투구·두건은 `front three-quarter view, no head`
- 세트 재질 문구(같은 세트는 고정):
  - 천: `layered undyed linen and wool with embroidered trim and leather belts and straps, earthy beige and brown with dark blue accents`
  - 판금: `polished steel plate with engraved filigree patterns, gold trim and leather straps`
- `Generate3D`: `topology` tri, `tPose` 0, `usePbrTexture` 1, `textureSize` 2048, `license` PRIVATE.

**비용 추정** (프로토타입 측정 약 250포인트/개, Remesh 0포인트): 1차 14개 ≈ 3,500포인트 + 재생성 여유. VARCO 포인트는 단계마다 예상 비용을 알리고 승인 후 사용.

### 7-1. VARCO 플로우 나누기 (D-279)
VARCO에는 플로우 속 플로우(서브플로우)가 없으므로 플로우를 여러 개로 나눕니다. 기준은 다음과 같습니다.
- **플로우 하나 = 한 화면에 함께 보이는 묶음 × 같은 제작 공정**
  - 화풍 차이가 눈에 띄는 것은 같은 화면에 나란히 있을 때입니다. 지역끼리(마을 ↔ 던전)는 달라도 되고, 달라야 구분됩니다.
  - 같은 지역 소품끼리, 한 벌로 입는 장비끼리는 맞아야 합니다.
- **이름은 UE 폴더(D-245)와 맞춥니다.** 플로우당 노드는 약 50개 이하로 두고, 넘으면 위 기준으로 한 단계 더 나눕니다.
- **플로우는 필요할 때 만듭니다.**
  - 새 지역(사막·설원 등)은 `JH_MMO_Style`에 그 지역의 기준 이미지와 문구를 먼저 승인받은 뒤 `JH_MMO_Env_<지역>`을 만듭니다.
  - 여러 지역이 함께 쓰는 소품은 `JH_MMO_Env_Common`(`Environment/Common`)에 둡니다.
- 지금 쓰는 플로우:

| 플로우 | 묶음 |
|---|---|
| `JH_MMO_Style` | 기준 이미지와 문구 메모만 둠, 생성 노드 없음 |
| `JH_MMO_Equip_00`~`03` | 등급 한 벌(천·가죽·강철·근위) |
| `JH_MMO_Env_Village` | 첫 대륙 마을·정거장·성벽 |
| `JH_MMO_Env_Dungeon` | 첫 대륙 던전 |
| `JH_MMO_NPC` | 마을 NPC와 몬스터(사람형·동물형, §7-3) |

- 옛 `JH_MMO`는 `JH_MMO_Archive`로 이름을 바꿔 보관하고 새 노드를 넣지 않습니다. 이미 만든 모델은 다시 만들지 않으며, 새 플로우는 새로 만드는 에셋에만 씁니다.
- 플로우끼리는 노드를 이을 수 없습니다. 기준 이미지는 출력 URL을 각 플로우의 `ImageInput`에 복사해 넣습니다. flowId와 노드 기록 방식은 `varco-gear` 스킬에 있습니다.

### 7-2. 화풍 맞추기 (D-279)
- **기준 이미지는 2단입니다.**
  - 1단 = 세계 공통: 마을 여관 천막 컨셉(베이지·남색 천, 나무, 쇠)과 00 천 상의 컨셉
  - 2단 = 묶음 기준: 그 플로우의 승인 컨셉 1~2장
  - 생성 노드의 참조 입력(최대 4개)에 1단 1~2장과 2단 1~2장을 연결합니다.
  - 장비는 모든 지역에서 보이므로 지역 기준 이미지 대신 1단 + 세트 기준을 씁니다.
- **수치 검사:** `.claude/skills/varco-gear/scripts/lineup.py --stats`로 배경을 뺀 물체의 평균 채도를 잽니다.
  - 세계 기준 채도는 **0.36**입니다(2026-11-23 마을·던전·00등급 컨셉 평균).
  - 새 컨셉의 통과 조건: 같은 묶음 승인 컨셉 평균과 채도 차이 **±0.08** 이내 + 눈으로 D-228의 세 항목(색·톤 / 질감·화풍 / 시대감) 각 **17/20** 이상.
  - UE 아이콘은 조명이 달라 채도가 높게 나오므로 컨셉 기준값과 비교하지 않고 아이콘끼리 비교합니다.
- **2026-11-23 측정 결과:** 마을 0.38 · 던전 0.35 · 00 천 0.36 · 02 강철 0.28은 통과, 03 근위 0.45는 경계(최고 등급이라 화려함은 의도한 것)입니다.
  - 01 가죽은 0.53(편차 0.18)으로 불합격이었고, UE 아이콘에서도 0.69로 00(0.47)보다 크게 높았습니다.
  - 그래서 01은 공용 머티리얼 `M_Equip_PBR`의 `Desat` 매개변수를 **0.4**로 맞춰 아이콘 채도를 0.54로 낮췄습니다.
  - `Desat`·`Tint` 매개변수는 기본값(0·흰색)이면 외형이 바뀌지 않습니다. 01의 하의·장갑·신발은 02와 공유하므로 02 착용 때도 같이 바뀝니다.
- **문구 끝말(원문, 같은 묶음에는 고정):**
  - 마을: `single isolated game prop, semi-realistic stylized western medieval fantasy MMORPG style, painterly hand-crafted textures, ... eye-level three-quarter front view, whole object fully visible and centered, plain white background, soft even lighting, no people, no text, no modern objects`
  - 던전: `One object only, eye-level three-quarter view, centered, plain solid light gray background, no text. semi-realistic stylized fantasy MMORPG style, painterly hand-crafted PBR textures, weathered and worn`
  - 01 가죽 추가 생성 때: `muted desaturated brown-red leather`
- 이미지 모델은 플로우마다 고정합니다(지금 `gpt-image-2.5-flare`). 모델이 바뀌면 화풍이 달라집니다.

### 7-3. NPC — 마을 NPC와 몬스터 (D-280)
- **"NPC" = 마을 NPC와 몬스터를 통틀어 부르는 말**이고, 사람형과 동물형 모두 될 수 있습니다. 세계와 같은 컨셉을 써야 하므로 §7-2의 기준 이미지와 통과 규칙을 그대로 적용합니다. 참조 기준 이미지는 NPC가 나오는 지역(마을 또는 던전)의 것을 씁니다.
- **사람형 = VARCO 통짜 캐릭터 → 사람형 `Rig` → 매니퀸 동작 리타깃 (D-351 — 처음 설계의 "매니퀸 몸 + VARCO 의상을 메시 하나로 굽기"를 바꿈)**
  - 플레이어처럼 파츠를 따로 붙이면 캐릭터 하나에 메시 컴포넌트가 십여 개, 드로우콜도 그만큼 생깁니다. 장비가 바뀌지 않는 NPC에는 낭비이고, 몬스터는 한 화면에 수십 마리가 나옵니다.
  - 스켈레탈 메시 병합으로 구워도 의상 부위마다 머티리얼이 남아 드로우콜이 부위 수(4~6)만큼 생깁니다(텍스처 아틀라스까지 해야 1~2개). 그래서 의상까지 입은 캐릭터를 VARCO로 **통짜(머티리얼 1개)** 생성하고(`tPose` 1), 사람형 `Rig`(0포인트)를 씌운 뒤 매니퀸 동작을 리타깃합니다 — GP1 수비병(1004)에서 검증한 공정(`jm_kit/monster.py` `mn_*`).
  - 마을 NPC(GP5)는 액터(`AJMPlayer` — 이름표·F 상호작용)를 그대로 두고, `NpcTable` 클라이언트 전용 열 `Mesh`·`IdleAnim`에 값이 있으면 모듈 장비 부위를 숨기고 그 메시로 대기 동작만 반복 재생합니다. 무기·방패 같은 소품은 통짜 메시에 포함합니다.
  - **품질 표준(D-352, 2026-12-16)**: `Generate3D`는 **면 15만·텍스처 4096**으로 만들고(노멀맵은 4096을 줘도 2048로 나옴), UE에서 머리·손 뼈 우선 간소화로 **20%(약 3만 면)**까지 줄인 판을 그립니다. 공용 설정 `/Game/Character/Npc/LODS_Npc`(LOD1 = 20%, `Head`·`Neck`·양손·손가락 우선 가중 8, 최소 LOD 1 — 쿠킹 때 원본 LOD0은 빠짐)를 메시의 `LODSettings`에 넣고 `world_step` `mn_lod_regen`(`count` 2)을 부릅니다. 금속성은 `Tools/Art/npc_orm_fix.py`로 정리합니다(0.4 미만 0, 0.6 이상 유지, 피부 0·금빛 유지).
    - 근거(경매 관리인 시험, Astra 교차 조사): 얼굴이 일그러지는 원인은 반사 재질이 아니라 형상입니다 — 3만 면 생성은 얼굴 정중앙에 183면뿐이고 텍스처는 얼굴·옷이 같은 밀도. 15만 면으로 생성한 뒤 20%로 줄인 판은 15만 원본과 거의 같고 3만 면 생성보다 확실히 낫습니다(품질을 가르는 것은 최종 면 수가 아니라 생성 설정). 머리를 묶은 컨셉 시험은 나빴습니다(1회).
    - 원래 VARCO 금속성은 피부·천·가죽에도 0.2~0.3이 들어가 번들거립니다.
- **동물형 = VARCO 통짜 캐릭터 → `Rig`(`quadruped`) → `Animate`**
  - `Generate3D`의 `tPose`는 **사람형 뼈대(사람·괴수형)에만 1**로 둡니다. 네발 동물에 1을 주면 두 발로 선 사람형 T자세로 만들어져 네발 리그에 쓸 수 없습니다(2026-12-15 늑대 1회 낭비) — 네발은 0. 리깅은 0포인트, 동작(`Animate`)은 1개 10포인트입니다(2026-12-15 요금). **VARCO 동작의 몸 전체 이동(높이 포함)은 뼈대 위 `Root` 노드에 있는데 UE FBX 가져오기가 이 노드를 버립니다** — 그대로 쓰면 사망이 공중에 뜨고 걷기의 위아래 흔들림이 사라지며 발이 묻힙니다(2026-12-15). 같은 동작의 GLB에서 `.claude/skills/varco-gear/scripts/glb_root_delta.py`로 Root 이동을 뽑아 `world_step` `mn_root_fix`(jm_kit.monster)로 UE 뿌리 뼈에 더합니다(한 시퀀스에 한 번만). `inPlace`는 이동·공격·피격은 1, 사망은 0(쓰러지며 밀려나는 거리 50cm 안팎이 남음).
  - VARCO 동물 동작은 걷기·대기·사망뿐이고(개·말·사슴·고양이), **공격·피격 동작이 없습니다**. 공격 동작이 있는 것은 고릴라·늑대인간·드래곤 등 일부뿐입니다.
- **동물 문구:** `full body, standing neutral pose, side three-quarter view, one creature only, plain white background` + 공통 화풍 끝말
- **게임 연결(2026-12-15 GP1, D-344)**: 뼈대가 다른 몬스터는 공용 템플릿 AnimBP `ABP_MonsterBase` 하나와 `MonsterTable` 외형 열(`AnimClass`·`Locomotion`·`HitMontage`·`DeathMontage`·`WeaponMesh`)로 붙입니다 — 몬스터마다 블렌드스페이스·몽타주 3개만 만들면 됩니다.
  - 동작 출처: 늑대 = VARCO 네발 동작 + 직접 만든 물기·피격, 짐승인 = VARCO 괴수형 동작, 수비병 = 매니퀸 동작 리타깃 + VARCO 사망. VARCO 동작은 방향이 돌아가 있어 `jm_kit/monster.py` `mn_crop`으로 다시 자릅니다.
  - 짐승인 공격은 `GPunch`의 한 손 강타 구간입니다(2026-12-15 교체). 양손을 번갈아 치면 0.4초 피해가 어느 손인지 흐려지고, 머리 위 양손 내려찍기·두 손 동시 후보는 몸을 젖혀 포효처럼 읽혔습니다. 후보는 GLB 손목 높이를 훑어 찾고 TestLevel 전시로 고릅니다.
  - 이동 재생 배율은 실행 중 자동입니다(D-346). 블렌드스페이스에는 동작별 자연 속도(크기 1, 발 디딤 속도)만 두고 `UMonsterAnimInstance`가 '실제 속도 ÷ 크기 ÷ 가장 빠른 샘플'로 배율을 정합니다 — 서버 `MoveSpeed`·`Scale`을 바꿔도 고칠 것이 없고, 동작 파일을 바꾸면 `jm_kit/monster.py` `mn_fit_locomotion`(`dry_run` false)을 한 번 돌립니다. VARCO 달리기는 보폭이 짧아 400cm/s에서 배율이 1.7~2.9배이고, 3배를 넘으면 경고 로그가 더 빠른 걸음 동작을 넣을 때라고 알립니다.
  - **빠른 네발 이동(GP9, D-361)**: VARCO 개 동작에는 구보 `dog_canter_left_lead`·질주 `dog_gallop_left_lead`도 있습니다(자연 속도 약 379·412cm/s). 늑대 리그에 구보를 넣으면 배율은 2.9 → 1.0이 되지만, 몸을 크게 뻗는 동작에서 스킨 가중치 때문에 몸통이 구겨지고 꺼져 보여 사용자 확인에서 탈락했습니다. 늑대는 Trot 그대로입니다. 몸을 크게 쓰는 동작은 멈춘 프레임 시트만 보지 말고 반복 재생 전시(`mn_showcase`)로 확인합니다.
  - 드로우콜(서버 없는 TestLevel, 같은 시점, 10마리): Rampage 1,229 → VARCO 한 종 655(수비병은 검 포함 687), 몬스터가 없을 때 562. 대신 삼각형은 VARCO 쪽이 마리당 약 2배입니다(Rampage 약 4.7만 → 약 9.9만).
  - 사람형 의상 굽기 도구는 GP5(마을 NPC)에서 만듭니다.
- **실루엣 다듬기(GP9, D-361)**: 어두운 통짜 텍스처는 그늘에서 팔다리가 몸과 뭉칩니다. 메시를 다시 만들지 않고 `Tools/Art/beast_arm_tone.py`처럼 리그 GLB의 뼈 가중치로 UV 마스크를 그려 부위별 밝기를 선형 공간에서 곱합니다(짐승인: 아래팔 ×5·손 ×8, 상한으로 표백 방지, 어깨 ×0.75, 채도 유지). 판정은 같은 자세로 멈춘 전시물(`mn_showcase` `t`)을 실제 맵 조명에서 찍어 그늘 바닥 휘도와 비교합니다. 짐승인·늑대의 머티리얼은 `M_Equip_PBR`이 아니라 FBX Lambert(`DiffuseColorMap`)이므로 `mn_basecolor`에 `param`을 넘깁니다(빼면 쓰이지 않는 `BaseColor` 항목이 생김).

## 8. 열린 항목 (다음 단계에서 결정)
- 프로토타입 의상(VARCO, 고사실 프롬프트)은 시험용일 뿐이고, 장비는 반실사 스타일로 새로 생성한다(MC2.2).
- 여성 헤어 1.66만 삼각형 — LOD0 부담이 크면 헤어만 단순화 검토.
- Remesh 결과가 예산 안에서 장식 디테일을 유지하지 못하면 폴리 예산 또는 생성 설정을 재검토(MC2.2 첫 아이템).
