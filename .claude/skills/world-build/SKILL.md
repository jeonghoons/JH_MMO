---
name: world-build
description: 맵(대륙·마을·던전 레벨)을 만들거나 고칠 때 사용. jm_kit.world와 MCP WorldTools로 지형 정의 → Landscape, 블록아웃, 마커, 지면·풀, 자연물·소품 배치와 충돌, 실내 던전, 조명, PIE 걷기 확인·성능 측정.
---

# 맵 제작 (jm_kit.world, MCP WorldTools)

설계는 `Docs/DESIGN_WORLD.md`, 내보내기·내비메시는 `nav-export` 스킬.

## 먼저 지킬 것

- 실행 전에 `SceneTools.get_current_level`로 열린 레벨을 확인합니다. 마커 배치는 열린 레벨의 `PlayerStart`를 지웁니다.
- 보이는 메시의 충돌은 프로필을 `NoCollision`으로 바꿔서 끕니다. `set_collision_enabled`만 하면 PIE·로드 때 다시 켜집니다.
- 충돌은 숨긴 도형이 맡고, 윗면은 지면 위 1m 이상입니다. 낮으면 서버 내비메시와 UE가 걸어 넘는 곳으로 봅니다.
- 배치 뒤 `world_step check_dress`가 0이어야 합니다.
- 지형 경사: 걸을 곳 30° 이하, 막을 곳 60° 이상. 정점 수 - 1은 63의 배수.

## 흐름

1. 지형은 손으로 조각하지 않고 정의 `jm_kit/world_<이름>.json`(m 단위, x = 북·y = 동)에서 만듭니다: `world_new_level` → `world_basic_lighting` → `world_build_landscape(이름, 재질, replace)`.
2. `world_blockout(이름)` — 정의의 `blockout`대로 `BO_*` 기본 도형
3. `world_place_markers(이름)` — 스폰·포털·안전 구역·시작 지점 마커. 마커 원본은 레벨이므로, 에디터에서 고친 뒤 `world_export_markers(이름)`로 정의에 되받습니다. 다시 놓을 때만 `force=true`. 미리보기 `world_marker_preview`.
4. 그 밖은 `world_step(name, step, args_json)`: `grass` → `material` → `apply_material`, `dress`(자연물·소품, `NA_*`), `clear_dress`, `prop_import`·`prop_info`(소품 가져오기, `jm_kit/props.py`), `ws_*`(길가 데칼), `lighting`, `check_dress`, `show_colliders`, `near`, `probe`
5. 저장 → `nav-export`

VARCO 소품은 긴 변 1m로 정규화돼 오고 앞면 방향이 제각각이므로 `probe`로 확인한 뒤 `yaw_off`를 정합니다.

## 실내 던전 (`jm_kit.dungeon`)

정의는 손으로 쓰지 않고 `Tools/World/dg4_layout.py`가 만듭니다. 다시 돌리면 마커 `points`가 빠지므로 끝나면 `world_export_markers`로 되받습니다. 순서: `dg4_layout.py` → `dg_surface` → (레벨 확인) `dg_build` → `world_place_markers` → `lighting` → 저장 → `nav-export`. 몬스터 인식은 벽을 보지 않으므로 스폰 자리에서 이웃 방까지 직선 거리가 `AggroRangeCm`보다 멀어야 합니다.

## 확인·측정

- 서버 없는 걷기: `Saved/TestAuto.txt`에 `0.5:move 1 0;3.0:move 0 0` → `StartPIE`(`startTransform`) → `world_step pie_pawn`. 끝나면 파일을 지웁니다.
- PIE 조회: `pie_chars`(캐릭터 위치·발 높이), `pie_exec`(`{"cmds": [...]}`, 허용 목록은 `jm_kit/world.py` `_PIE_EXEC_EXACT`), `pie_view`(카메라 고정)
- 성능: `Saved/World/perf.py <라벨> <x> <y> <z> <pitch> <yaw>`(로컬). 측정 전 백그라운드 스로틀을 끕니다.
- 화면: `Saved/World/shot.py`로 파일 저장 후 읽습니다(base64가 대화에 들어오지 않게).

## 함정

- Python `unreal.Rotator`의 위치 인자는 (roll, pitch, yaw)입니다. 이름으로 넘깁니다.
- 노출 EV는 해 세기 8~10 기준 -1~0 부근입니다. 12~14면 화면이 검게 나옵니다.
- `delete_all_material_expressions`는 한 번에 절반만 지우므로 0이 될 때까지 반복합니다.
- 풀은 카메라 주변에 천천히 생기므로 스로틀을 끄고 카메라를 옮긴 뒤 10초쯤 기다렸다 찍습니다.
