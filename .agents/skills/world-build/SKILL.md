---
name: world-build
description: 맵(대륙·마을·던전 레벨)을 만들거나 고칠 때 사용. jm_kit.world와 MCP WorldTools로 지형 정의 → Landscape, 블록아웃, 마커, 풀, 자연물·소품, 실내 던전, 조명.
---

# 맵 제작

`jm_kit.world`(`UEClient/JM/Content/Python/jm_kit/world.py`)와 MCP `WorldTools`로 맵을 만드는 절차와 규칙입니다. 설계는 [Docs/Design/World.md](../../../Docs/Design/World.md), 내보내기·내비메시는 `nav-export` 스킬입니다. PIE 걷기 확인·캡처·성능 측정은 `pie-check` 스킬, MCP 연결과 공통 함정은 `editor-mcp` 스킬을 따릅니다.

## 원본과 이름

- 지형·블록아웃·지면·자연물·소품·조명은 정의 파일 `jm_kit/world_<레벨>.json`(`ground`·`dress`·`lighting` 등)이 원본이며 손으로 조각하지 않습니다. 마커만 레벨이 원본입니다.
- 레벨 이름은 대륙 단위로 짓고 던전 레벨은 `<대륙 레벨>_Dungeon`입니다. 서버 맵 리소스 폴더(`Server/Data/Map/<레벨>/`)와 지형 정의 파일(`world_<레벨 소문자>.json`)이 레벨 이름을 따릅니다.
- 레벨은 World Partition을 쓰지 않는 일반 레벨로 만듭니다. 내보내기 커맨드렛이 불러온 레벨의 액터를 통째로 읽기 때문입니다.

## 먼저 지킬 것

- 맵 도구를 부르기 전에 `SceneTools.get_current_level`로 열린 레벨을 확인합니다. 마커 배치는 열린 레벨의 `PlayerStart`를 지웁니다.
- 보이는 메시는 충돌 프로필을 `NoCollision`으로 두고 충돌은 숨긴 도형(`NA_*_Col`)이 맡습니다: 나무는 줄기 원기둥, 바위는 타원 기둥, 소품은 상자. 서버 내보내기는 충돌이 켜지고 Pawn을 막는 스태틱 메시(삼각형 충돌 자료가 있는 것)와 지형을 담으므로, 보이는 메시의 충돌을 켜 두면 내비메시 입력에 함께 들어갑니다.
  - 충돌을 끌 때의 함정은 [`editor-mcp` 스킬](../editor-mcp/SKILL.md#메시머티리얼)에 있습니다.
  - 숨긴 충돌 도형의 윗면은 둘레 지면 위 1m 이상으로 합니다. 낮으면 UE(걸음 높이 45cm)와 서버(단차 50cm)가 걸어 넘습니다.
- 나무는 길·바위·마커·던전 입구·정거장을 피하고 바위는 길에서 비켜 놓습니다. 배치 뒤 `world_step check_dress`의 위반이 0이어야 합니다.
- 지형 경사는 걸을 곳 30° 이하, 막을 곳 60° 이상 또는 바위로 하고 그 사이는 만들지 않습니다. 서버 내비메시는 50°, UE 캐릭터는 약 45°까지 올라 그 사이에서 둘이 어긋납니다. 걷는 구역 기복은 완만하게 둡니다(내비메시가 한 타일이라 폴리곤 메시 정점 65,534가 상한).
- 지형 정점 수 - 1은 63의 배수여야 합니다.
- 평지는 그 자리의 자연 지형 높이에 맞춥니다. 안 맞추면 평지 둘레 경사가 가파라집니다.
- 조명은 동적 조명만 쓰고 라이트맵을 굽지 않습니다. 확장 휘도 범위를 쓰므로 노출은 EV100 값이고, 필드는 주간 고정, 던전은 어두운 고정 조명과 횃불입니다.

## 흐름

1. 지형은 손으로 조각하지 않고 정의 `jm_kit/world_<이름>.json`(m 단위, x = 북·y = 동)에서 `world_new_level` → `world_basic_lighting` → `world_build_landscape(이름, 재질, replace)`로 만듭니다.
2. `world_blockout(이름)`: 정의의 `blockout`대로 `BO_*` 기본 도형을 놓습니다.
3. `world_place_markers(이름)`은 스폰·포털·안전 구역·시작 지점 마커를 놓습니다. 다시 놓을 때만 `force=true`를 줍니다. 미리보기는 `world_marker_preview`입니다. 마커를 고치는 법은 아래 "마커"를 봅니다.
4. 그 밖은 `world_step(name, step, args_json)`으로 합니다: `grass` → `material` → `apply_material`, `dress`(`NA_*`), `clear_dress`, `prop_import`·`prop_info`, `ws_*`(길가 데칼), `lighting`, `check_dress`, `show_colliders`, `near`, `probe`.
5. 저장한 뒤 `nav-export` 스킬로 내보냅니다.

- VARCO 소품은 긴 변 1m로 정규화돼 오고 앞면은 대개 +Y지만 다를 수 있으므로 `probe`로 확인한 뒤 `yaw_off`를 정합니다.
- 건물처럼 큰 소품은 그늘진 벽에 검은 얼룩이 생기면 `dress` 항목에 `df_ao: false`를 줍니다. 거리장이 거칠어 스스로 그늘지는 것입니다.
- 야외 모닥불·화로의 불은 `dress`의 `kind: "fire"`(점광원 + 불 이펙트)로 놓고, 불꽃 자리는 `fx_at`(땔감 윗면)으로 따로 적습니다. 이펙트만 바꿀 때는 `world_step(name, "fire_fx")`로 다시 놓습니다. 소품과 점광원은 그대로 둡니다.
- 던전 정의를 `dg4_layout.py`로 다시 만들면 에디터에서 옮긴 스폰 지점(`markers`의 `points`)이 옛값으로 돌아갑니다. 만든 뒤 `markers`를 되살립니다.

## 마커

- 마커(`ALevelMarker`)의 원본은 레벨이며 에디터에서 직접 옮기고 고칩니다. 정의 파일의 `markers`는 `world_export_markers`로 되받는 사본이고, `world_place_markers`는 레벨에 마커가 있으면 `force=true` 없이는 아무것도 놓지 않습니다. 지우고 다시 놓으면 손으로 옮긴 자리가 사라지므로, 정의대로 다시 놓을 때만 `force=true`를 줍니다.
- 마커를 고치면 아래 순서로 반영합니다.
  1. 에디터에서 고칩니다.
  2. `world_export_markers`로 정의 파일에 되받습니다.
  3. 레벨을 저장합니다.
  4. `nav-export` 스킬로 내보냅니다.
  5. 서버를 다시 시작합니다.
- 구역 값은 `jm_kit.world`의 마커 배치가 정의 파일에서 쓰고 `MapExportCommandlet`이 JSON에 내보냅니다.

### 마커 종류

- MonsterSpawn 마커는 위치·반경·구역 이름(`ZoneName`)을 갖고, 구역이 있으면 서버가 종류·지점당 수·리스폰을 `SpawnTable.csv`에서 읽어 마커의 `MonsterTemplateId`·`MaxCount`는 쓰지 않습니다. 정의 파일에서는 그룹 속성(`zone`·`template_id`·`radius_cm`·`max_count`)과 `points`(지점마다 다를 때만 개별 값)로 적고, `points`가 있으면 흩뿌리지 않고 그 자리에 놓습니다.
  - 스폰 그룹의 흩뿌림 범위(`half_x`·`half_y`)는 맵 네모보다 (스폰 반경 + 1m)만큼 안쪽으로 잡습니다. 빠지면 스폰 원이 이웃 맵으로 넘어갑니다.
  - 스폰 그룹에 `flat_margin_m` 22를 주어 스폰 중심을 마을 평지·문 앞·던전 입구·정거장 가장자리에서 22m 넘게 떨어뜨립니다.
- Npc 마커는 위치·방향과 종류(`NpcTemplateId`)만 갖고 이름·상점·외형은 `NpcTable.csv`에서 읽습니다.
- PortalTrigger 마커는 대상 레벨(`TargetMap`)과 도착 마커(`TargetPointId`)를 가집니다. 같은 레벨 안의 짝 포털은 `TargetMap`이 자기 레벨입니다.

### 마커 미리보기

- 마커 미리보기는 레벨에 저장되지 않는 에디터 전용 표시입니다. 에디터 월드에만 그려지므로 저장된 레벨과 PIE에는 나오지 않습니다.
- 콘솔 `jm.MarkerPreview`(0 끔, 1 원·선·이름표, 2 외형까지)와 `jm.MarkerPreview.AiRadius`·`.Refresh`·`.Stats`로 다룹니다.
- 미리보기는 종류별 색 반경 원·방향선·포털 연결선·이름표를 그리고, 스폰 마커에는 `SpawnTable`·`MonsterTable` 기준 정지 자세 외형(대표 배치)과 몬스터 AI 반경 원을 그립니다. 구역이나 몬스터가 표에 없으면 서버 ERROR 조건과 같게 빨간 경고 이름표가 뜹니다.
- AI 반경 원은 마커 중심 기준의 대표값입니다(서버는 배회·추격 제한을 실제 스폰 자리에서, 나머지를 몬스터 자리에서 잽니다). 서버 시야 격자는 그리지 않습니다(시야 판정은 수평 거리 원뿐이고 격자 원점이 내비메시 범위라 클라이언트가 맞출 수 없음).

## 실내 던전 (`jm_kit.dungeon`)

- 실내 던전 정의는 손으로 쓰지 않고 `Tools/World/dg4_layout.py`가 만듭니다. 다시 돌리면 마커 `points`가 빠지므로 끝나면 `world_export_markers`로 되받습니다.
- 던전은 아래 순서로 만듭니다.
  1. `Tools/World/dg4_layout.py`
  2. `world_step dg_surface`
  3. 열린 레벨을 확인한 뒤 `world_step dg_build`
  4. `world_place_markers`
  5. `world_step lighting`
  6. 저장
  7. `nav-export` 스킬
- 몬스터 스폰 자리는 이웃하지 않은 방·통로까지의 직선 거리를 인식 범위보다 멀게 잡습니다. 이유는 [Docs/Design/World.md](../../../Docs/Design/World.md#던전-레벨-continent01_dungeon)에 있습니다.

## 함정

- 노출 EV는 해 세기 8~10 기준 -1~0 부근입니다. 12~14면 화면이 검게 나옵니다.
