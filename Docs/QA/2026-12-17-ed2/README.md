# 몬스터 AI 반경·서버 시야 표시 결과 시트 (ED2, 2026-12-17)

에디터 스폰 마커의 AI 반경 원과 PIE 개발 명령 `ShowView`·`ShowMonsterAi`를 확인한 결과입니다. 캡처(`img/`)는 커밋하지 않습니다(로컬). 결정은 D-373.

## Claude 확인

| 항목 | 방법 | 결과 |
|---|---|---|
| 에디터 AI 반경 원 | `Continent01` 숲 우두머리 마커 위 65m에서 내려다본 캡처(`e_boss_ai_radius.png`, 격자 10m) | 배회 300 초록·어그로 1200 빨강·추격 제한 4000 노랑이 `MonsterTable` 1003 값과 같은 크기. 옆 숲 구역 마커에 짐승인·돌 던지는 짐승인 반경(어그로 800·1200, 추격 제한 3000, 거리 유지 500 청록) |
| 에디터 끄기·켜기 | `world_step` `marker_preview` `{"ai_radius": 0}` → 같은 자리 캡처(`e_boss_ai_off.png`) → 1로 되돌림 | 끄면 ED1 스폰 반경 원만 남음 |
| PIE 시야 원 | 서버 PIE(Test1), `ShowView 1` 뒤 초원 북쪽 늑대 무리로 걸어 들어갔다 나옴. 들어옴·나감 순간의 수평 거리 로그(`LogJMCheat`) | 들어옴 4,888~4,982cm(R 5,000), 나감 5,479~5,629cm(R+H 5,500). 클라이언트가 서버보다 앞서 걷는 만큼(약 70cm) 차이 — 원이 서버 판정과 맞음. 에디터가 뒤에 있어 초당 3프레임일 때는 들어옴 4,700대(스로틀을 끄고 다시 잼) |
| PIE AI 반경 | `ShowMonsterAi 1` 캡처(`p_view_ai_1.png`·`p_view_ai_2.png`) | 늑대마다 배회 초록·무리 호출 주황·추격 제한 노랑 원, 먼 곳에 시야 원(파랑) |
| PIE 끄기 | `ShowView 0`·`ShowMonsterAi 0` 캡처(`p_off.png`) | 원이 모두 사라짐 |

## 사용자 확인이 남은 것

- **화면 글자**: `ShowView`의 왼쪽 위 숫자 줄(`monsters N players N npcs N drops N`, 시야 반경 안내)과 `ShowMonsterAi`의 `home? <id>` 글자는 엔진 디버그 캔버스에 그려져 MCP·창 캡처에 찍히지 않습니다(같은 경로의 `stat unit`도 안 찍힘 — ED1 이름표와 같은 한계). PIE에서 `ShowView 1`·`ShowMonsterAi 1`을 입력해 글자가 보이는지 봐 주세요.
- 엔진 디버그 글꼴에 한글이 없어 화면 글자는 영문입니다.
