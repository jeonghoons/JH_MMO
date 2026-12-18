# 플레이어·몬스터 이름표 결과 시트 (UI12, 2026-12-18)

다른 플레이어·몬스터 머리 위 이름표(D-379)를 서버 2인 PIE(Test1·Test2)로 확인한 결과입니다. 캡처(`img/`)는 커밋하지 않습니다(로컬).

## Claude 확인

| 항목 | 방법 | 결과 |
|---|---|---|
| 다른 플레이어 이름표 | Test2를 Test1 앞으로 걸림, `Shot showui`(`b2_test1_ui.png`·`b2_crop.png`) | Test2 머리 위 `Lv.5 Test2`, 내 캐릭터(Test1)에는 없음 |
| 파티원 색 | `PartyInvite Test2` → `PartyRespond 1`(`c1_party_view.png`), `PartyLeave` 뒤(`c2_party_left.png`) | 파티를 맺으면 초록, 풀면 흰색으로 돌아옴 |
| 벽 가림 | `pie_view`로 카메라를 동문 안쪽(`e1_inside_view.png`)과 바깥(`e2_outside_view.png`)에 두고 문 앞 Test2를 봄 | 안쪽에서는 보이고 문 너머에서는 숨음 |
| 몬스터 이름표 | 사냥터 늑대를 한 대 침(`f1_monster.png`·`f1_zoom.png`) | 맞은 늑대만 HP 바 위에 `Lv.5 늑대`, 맞지 않은 늑대에는 없음. 몬스터가 돌아가면 HP 바와 함께 사라짐 |
| NPC 이름표 가림(D-380) | 가림 검사를 모든 이름표의 기본으로 바꾼 뒤 1인 PIE, 같은 동문 바깥(`h1_npc_outside.png`)·안쪽(`h2_npc_inside.png`) | 바깥에서는 경비대장·잡화 상인 이름표가 숨고 안쪽에서는 보임 |
| 몬스터 HP 바 가림(D-381) | 늑대를 맞힌 뒤 지상 시점(`i1_hpbar_visible.png`)과 땅속 시점 — 지형이 가림(`i2_hpbar_occluded.png`) | 지상에서는 `Lv.5 늑대`와 HP 바가 보이고, 지형 너머에서는 둘 다 숨음 |
| 높이 조정 | 6m 거리 캡처(`g1_close.png` → 수정 뒤 `g2_height_fixed.png`·`g2_zoom.png`) | 캡슐 위 +30cm는 머리 위 약 45cm에 떠 보여 +5cm로 낮춤 → 머리 위 약 20cm |

## 확인하지 못한 것

- **레벨업 반영**: Lv.5 → 6에 경험치 2,500이 필요하고 클라이언트에 경험치 개발 명령이 없어 화면으로 보지 못했습니다. 코드 경로(`HandleLevelUp` → `RefreshPlayerNameplate`)만 확인했습니다.

## 사용자 확인이 남은 것

- 이름표 글자 크기·색·높이가 보기 좋은지(본문 14, 다른 플레이어 `Name_Player`·파티원 `Name_Party`·몬스터 `Name_Monster` — `UIStyleTable`에서 바꿈)
