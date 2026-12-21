# Common/DataTable

서버와 UE 클라이언트가 공용으로 읽는 데이터 테이블의 **단일 진실 공급원**입니다. 규약 전체는 [Docs/Design/DataTables.md](../../Docs/Design/DataTables.md)를 참고하세요.

- `<Table>.csv`: 서버/UE가 읽는 **기준 파일** (UTF-8, 쉼표 구분)
- `<Table>.xlsx`: 편집용(선택, 지금은 없음). CSV와 같은 이름
- 편집은 xlsx 또는 UE DataTable에서 하고, **끝나면 항상 CSV와 일치**시킵니다.
  - xlsx 편집: CSV UTF-8로 저장 → UE에서 DataTable Reimport
  - DataTable 편집: Export as CSV로 이 폴더에 덮어쓰기 → xlsx도 갱신
- 첫 컬럼 `Name` = 정수 ID(1001부터), 컬럼명은 Row 구조체 프로퍼티명(PascalCase)과 동일
- `QuestTable.csv`(Q1, 2026-11-22)는 서버·UE 공용이고 `Tools/Balance/balance.py --write`가 통째로 다시 씁니다(값은 스크립트 맨 위 `QUESTS` — CSV를 직접 고치지 않습니다). ID는 1부터입니다. `Description`은 클라이언트 전용이라 서버가 읽지 않으며 쉼표를 쓰지 않습니다. 열과 로더 검사는 [Docs/Design/DataTables.md](../../Docs/Design/DataTables.md) "QuestTable".
- `MonsterSkillTable.csv`(2026-12-06 몬스터 AI 유형, D-336)는 서버 전용이고 `Tools/Balance/balance.py --write`가 통째로 다시 씁니다(`MONSTER_SKILL_ROWS`). 몬스터가 기본 공격 말고 언제 어떤 스킬을 쓰는지(단계·거리·가중치·쿨타임·조준)를 적습니다. 열은 [Docs/Design/DataTables.md](../../Docs/Design/DataTables.md) "MonsterSkillTable".
- `SkillTable.csv`의 `AnimMs`(행동 시간 = 몽타주 1회 길이)와 `HitDelayMs`는 `Montage` 열이 있는 행에 한해 몽타주에서 뽑습니다(`HitDelayMs`는 **Skill Hit** 노티파이 시각, 노티파이가 없으면 기존 값 유지). `Montage`가 빈 행(몬스터 기본 공격)은 두 값을 직접 관리합니다. 기본 공격(`Slot` 0)은 `CooldownMs` 0이고 행동 시간·타격 시점이 공격 속도(`PlayerStatTable`·`MonsterTable`의 `AttackSpeed`)로 나뉩니다. 몽타주를 고친 뒤 에디터를 닫고 `ExportSkillTiming.bat`을 실행하면 CSV와 `DT_SkillTable`이 함께 갱신되고, 서버를 재시작하면 판정 시점에 반영됩니다.
