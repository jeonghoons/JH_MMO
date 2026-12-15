# ROADMAP

포트폴리오 MMORPG(서버·클라이언트 구조 시연: 몬스터 사냥 → 아이템 드랍 → 유저 거래 → 동접 테스트)의 진행 순서입니다. 설계는 `DESIGN_*.md`, 지금 유효한 결정은 [DECISIONS_CURRENT.md](DECISIONS_CURRENT.md)(경위·번복은 원본 [DECISIONS.md](DECISIONS.md)), 시험 기록은 [TESTING.md](TESTING.md)에 둡니다.
마일스톤 1 "한 바퀴"(태그 `ms1`, 2026-11-19)와 마일스톤 2 "수치"(경매장·던전·콘텐츠 다듬기·동접 5,000 부하·산출물, 태그 `ms2`, 2026-11-30)는 끝났고, 지금은 **마일스톤 3**(D-315)입니다. 끝난 항목은 맨 아래 "완료 이력", 끝난 항목이 남긴 미해결 사항은 "백로그"에 있습니다.

## 상태 표기와 완료 기준
- 표기: `- [예정]`·`- [진행]`·`- [확인 대기]`·`- [완료]`·`- [보류]`·`- [폐기]` + ID 작업명 + (이유 또는 비고). 아이콘은 쓰지 않습니다.
- 한 번에 한 항목만 진행하고, 상태가 바뀌면 즉시 갱신합니다. 끝난 항목은 한 줄로 줄여 맨 아래 "완료 이력"으로 옮깁니다(상세는 `TESTING.md`·`DECISIONS.md`). 끝난 항목이 남긴 것은 "백로그"에 한 줄씩 적습니다.
- 남은 항목마다 "완료:"를 둡니다. 확인 종류는 `Claude 테스트`(빌드·원시 소켓·DummyClient 봇 등) / `사용자 PIE` / `사용자 승인`.
- 검증 게이트(D-147): 서버 기능 항목은 각 항목의 완료 기준에 **더해** 오류 테스트(비정상 입력, 중간 접속 해제, 중복·상태 불일치 요청) + **200명 짧은 부하 램프**를 통과하고 `TESTING.md`에 기록해야 `[완료]`입니다. 완료 기준에 "부하 테스트"라고만 적힌 것은 200명 램프를 뜻합니다. 설계 문서·UI·산출물 항목은 해당 없음.

## 현재 위치 (2026-12-15)
- **지금**: 마일스톤 3 — 1단계 정리 + 필수 수정(CC) → 2단계 게임성(GP) → 3단계 서버 보강(SV). CC4 서버 저장소 구조 정리 끝(2026-12-01, D-319~D-325). CC5 문서 정리·CC2 클라이언트 접속·CC9 `AJMMyPlayer` 분리·CC7 로그·디버그 명령·CC1 DB 연결 버그·CC8 Room 구성 분리·CC3 정상 종료 끝(2026-12-01~03, D-318·D-326~D-330). CC11 명명 규약·CC10 CLAUDE.md 줄이기 끝(2026-12-03, D-331~D-333) — 1단계(CC) 끝. 2단계 게임성(GP) 시작: 순서 GP2 → GP3 → GP1 → GP5 → GP4. CC12 코드 구조 정리(2026-12-10, D-340)와 GP2 몬스터 AI 유형(2026-12-14 마무리)은 사용자 PIE만 남음 — GP3 보스 전투가 끝난 뒤 한 번의 PIE에서 함께 확인. CC13 AI 협업 기반 끝(2026-12-15 사용자 확인, D-341). GP3 보스 전투(2026-12-15, D-342)도 사용자 PIE만 남음 — CC12·GP2·GP3 세 항목을 한 번의 PIE로 확인. 다음은 GP1(순서 GP2 → GP3 → GP1 → GP5 → GP4).
- 브랜치: 개발은 `Jeonghoon` 하나, `main`은 마일스톤 끝에 병합(+태그)하는 안정판, 시험은 짧은 `exp/…` 브랜치(`DECISIONS.md` 2026-11-12).
- 참고: 동시성 감사 F1~F10은 [AUDIT_2026-11-06_CONCURRENCY.md](AUDIT_2026-11-06_CONCURRENCY.md), DB 작업 경로 점검은 [AUDIT_2026-11-24_DB_PATHS.md](AUDIT_2026-11-24_DB_PATHS.md) — 코드가 바뀌었을 수 있으니 함수명으로 찾아 다시 확인. 성능 기준·재측정 방법은 [BENCHMARK.md](BENCHMARK.md)(§7 다시 재기).
- Claude가 못 보는 것: 에디터의 애니메이션·이펙트 모양 — SceneCapture PNG, 스크린샷, 블루프린트 노드 복사 텍스트(Ctrl+C)로 확인.
- 절차(UE 빌드·서버 실행·PIE 준비·프로토콜 재생성·VARCO·Mixamo·부하 시험)는 `.claude/skills` 참고. 봇 체형은 `--body male|female`.

## 마일스톤 3 — 정리 → 게임성 → 서버 보강 (2026-11-30 신설, D-315~D-318)
포트폴리오 평가(2026-11-30) 뒤 구성. 항목은 필수·권장·선택으로 고르고(선택은 하지 않고 "알려진 한계"로 적음), 단계 안에서 위에서부터 한 항목씩 합니다. 기간은 1단계를 마친 뒤 실제 속도로 정합니다. 서버 코드 항목의 공통 완료 기준 = Debug·Release 빌드 + 회귀 62/62 + 정상 종료 `shutdown` 4/4(`Server/Tests/Integration/regress.sh` — 돌리기 전 Test1~4 상태 조회) + 200명 짧은 램프(`Server/Tests/Load/load.sh hunt_200 200 50 75 "--profile hunt"`) + `TESTING.md` 기록. 클라이언트 항목 = `ue-build` + Claude 2인 PIE(Test 계정) + 마지막에 사용자 PIE.
범위 제외(알려진 한계로 문서화): 다중 맵·포털(인스턴스 던전 1개는 예외 — D-171), 3명 이상 영웅·콤보·스킬트리, 토큰, 다중 머신 확장, Prometheus/Grafana, UI 연출.

### 3-1. 폴더·코드 정리 + 필수 수정 (전부 필수)
- [폐기] CC6 PerfData 정리 (CC4g로 흡수, D-319·D-322)
- [확인 대기] CC12 코드 구조 정리 (사용자 PIE — 다음 플레이 때 다른 플레이어 시점 이펙트·원거리 몬스터 1006 돌 투사체 멈춤 확인, 나머지는 Claude 시험 통과 `TESTING.md` 2026-12-10) (2026-12-10, D-340 — SOLID 점검 뒤 `CODING_STYLE.md` §6 구조 규칙, GP2 보류 뒤 GP3 앞에 끼움): 서버 C4062 오류화(열거형 switch 빠진 case = 컴파일 오류)·`DataManager::Init` 표별 `LoadXxxTable` 분리, 클라이언트 FX → 새 `UJMFxManager`·`UJMObjectManager` 사본 private + const 조회. 완료: 서버 공통(회귀는 GP2의 `growth_main` 간헐 실패를 알려진 실패로 구분 — D-340) + 시작 로그 표별 행 수 전후 동일 + 클라이언트 공통(FX·피격·투사체 멈춤·상호작용·거래·Room 이동)
- 선택(하지 않음): 명명 일괄 통일, `SourceArt` 101MB 축소, `Equipment/_Archive/OldPlate` 97MB, git 이력 정리. `_ThirdParty`는 D-314대로 둠

### 3-2. 게임성 — NPC·맵 (전부 필수, 몬스터 AI = FSM 유지 + 데이터 행동 프로필)
순서는 착수할 때 계획합니다(안: GP2 → GP3 → GP1 → GP5 → GP4). 서버 기능은 검증 게이트(오류 테스트 + 200명 램프)를 따릅니다.
- [확인 대기] GP1 몬스터 외형 다양화 (2026-12-15 착수, D-343·D-344 — 사용자 서버 PIE만 남음, 코드 구조 정리·몬스터 AI 유형·보스 전투 PIE와 함께 — 1001·1002·1004 교체, 동물형 두 방식 시험)(옛 NPC1 — 백로그 "GP1 참고" 줄): 동물형 1~2종 + 사람형 1종으로 Rampage 스킨을 대체. 완료: 서버 스폰으로 보이고 대기·이동·공격·사망 동작 + 드로우콜 측정 기록 + 사용자 PIE
  - 2026-12-15 구현 끝: 늑대 `Monster/Wolf`·짐승인 `Monster/HornBeast`·수비병 `Monster/Guardian`(강철 양손검) — 공용 `ABP_MonsterBase` + `MonsterTable` 외형 열, 크기 1.3·2.6·2.4, 달리기 배율 3.0·2.0·1.7, 드로우콜 Rampage 10마리 1,229 → 655(TESTING). 사용자 PIE 확인 목록: 초원 늑대·숲 짐승인·던전 수비병(파티 입장)의 대기·이동·공격(타격 순간과 피해 숫자)·피격·사망(3초 뒤 제거), 1003·1005·1006은 Rampage 그대로. 안 쓰는 `AS_Guardian_Slash`·`AS_HornBeast_Headbutt`는 삭제(사용자 결정, 참조 없음 확인)
- [확인 대기] GP2 몬스터 AI 유형 (사용자 PIE — GP3 보스 전투 PIE 때 함께: 1006 임시 외형·몽타주·FX 교체 요청, 대상 접속 해제 때 다음 어그로로 넘어감, 부활이 잠든 몬스터를 깨움. 서버 시험은 통과 `TESTING.md` 2026-12-14) (2026-12-10 보류 → 2026-12-14 마무리, D-334~D-339, 설계 `DESIGN_MONSTER_AI.md`): 원거리 새 몬스터 1006(직선 투사체·유도 마법, 후퇴)·무리 호출(1001·1004)·피해 누적 어그로·AI 주기 데이터화, 몬스터 스킬 표 세 겹(`MonsterSkillTable`·`MonsterPhaseTable`), 공격 패킷 분리(`SC_PLAYER_ATTACK`/`SC_MONSTER_ATTACK`). 돌격 유형은 하지 않음. 완료: 서버 공통 + 원시 소켓·봇 시나리오 + 사용자 PIE
  - 보스 전투로 넘기는 범위: `MonsterPhaseTable`, `MonsterSkillTable`의 `Aim` Spread·Self·`Repeat`, `SC_MONSTER_ATTACK` 경고 칸(7~13)·`SC_BOSS_PHASE` 송신.
- [확인 대기] GP3 보스 전투 (사용자 PIE — 몬스터 AI 유형·코드 구조 정리 PIE와 한 번에: 난이도, 패턴 몽타주·경고 데칼 색 교체 요청. 서버 시험·회귀·200명 램프·Claude 2인 PIE 통과 `TESTING.md` 2026-12-15) (2026-12-14 착수, D-338·D-342 — 패턴 세기 "맞으면 아픔": 장판 Scale 200·돌진 250·큰 원 400, 물약 1003 3/3/5·1005 12/12/21, 서버 diff는 Codex 교차 검토 2회): 1005 = 경고 장판·돌진 + HP 50% 2단계(장판 3개·돌진 2연속·큰 원, 알림 문구), 1003 = 1단계만, 서버 판정 + 클라이언트 경고 데칼, 패턴은 `MonsterSkillTable`·`MonsterPhaseTable`, 시험용 개발 패킷 `CS_DEV_MONSTER`, 시험 `Server/Tests/Integration/boss.sh`. 완료: 사용자 PIE(난이도)
- [예정] GP4 사냥터 개성 (D-317): 사냥터별 테마·몬스터 구성·최소 소품, 퀘스트 2~3개 추가. 완료: 사용자 PIE
- [예정] GP5 마을 NPC 3명 외형(GP1의 사람형 도구). 완료: 사용자 PIE
- 선택(하지 않음): 상태이상, 사망 AnimBP 전환

### 3-3. 서버 보강
- [예정] SV1 비밀번호 해시 + 로그인 실패 제한 (D-316): salt + PBKDF2(Windows BCrypt API), 해시는 DB 스레드에서, 마이그레이션 + 봇 계정 SQL + Test1~4. 완료: 서버 공통 + 틀린 비밀번호 반복 시 제한
- [예정] SV2 단위 테스트 + CI (D-316): GoogleTest(피해 공식·AOI·이동 검증·인벤토리 칸 계획·JobQueue), GitHub Actions 서버 빌드·테스트. 완료: CI 통과
- [예정] SV3 DB 재연결: 끊김 코드를 감지해 그 연결을 다시 엶, 처리 중이던 작업은 실패로(아이템 작업은 "결과 불명" 규칙). 완료: 서버 공통 + 실행 중 DB 서비스 재시작 뒤 복구
- [예정] SV5 AcceptEx 여러 개: N개 미리 걸기 + 재귀 호출 제거. 완료: 서버 공통 + A5.4b 방식 로그인 처리량 전후 기록
- [예정] SV8 이동 높이 서버 결정: 통과한 이동의 z를 내비메시 바닥 높이로(백로그 "이동 높이 z" 해결). 완료: 서버 공통 + 어긋난 z 입력 시험
- [예정] SV4 메모리(권장): 세션 수신 버퍼 64KB → 16KB 안팎, 송신 버퍼 풀. 완료: 서버 공통 + `BENCHMARK.md` 메모리 행 재측정
- [예정] SV6 오브젝트 id 발급 일원화(권장, 백로그 "플레이어 ID 충돌"). 완료: 서버 공통
- 선택(하지 않음): 틱 타이머 정밀도, 이동 보정 입력 재적용, 멀티 프로세스 설계 문서

---

## 백로그 (순서 미정)
차례가 정해지면 위 항목으로 올립니다. 근거·위치는 괄호 안, 마일스톤 3 항목이 해결할 줄은 `(→ ID)`.

### 보류
- [보류] MC5.1 오류·부하 테스트, 클라이언트 성능 측정, SceneCapture 시트 승인(`TESTING.md`), `main` 병합(사용자 승인). 클라이언트 성능은 20명(남녀 각 10) 측정 → 기준 초과 시 `FSkeletalMeshMerge` 시험(`DECISIONS.md` 2026-11-05). 완료: 측정 전에 클라이언트 성능 기준 수치 결정(사용자 승인) + 테스트·측정 결과 `TESTING.md` 기록(Claude 테스트) + 시트·병합 사용자 승인 (2026-11-16 로드맵 재설계 — `main` 병합은 MS1 마감에서, 클라이언트 성능 측정·시트 승인은 영상 준비 때 판단)
- [보류] U8 Mutable 시험(남녀) (2026-11-05 보류, `DECISIONS.md` — 재검토 조건: Mutable Beta 해제 또는 그래프 공개 API): 천 세트 7개로 Customizable Object, 지금 방식과 틈·관통, 드로우콜, 장비 교체 시간, 메모리를 측정 비교 → 채택 시 `DESIGN_CHARACTER_EQUIPMENT.md` 개정·`body_mask` 대체. 완료: 비교 측정을 `TESTING.md`에 기록(Claude 테스트) + 채택 여부 사용자 승인

### GP1 참고 — 옛 NPC1 (D-280 → D-315)
- NPC1 NPC 외형 게임 연결(마을 NPC·몬스터, 사람형·동물형 — VARCO 플로우 `JH_MMO_NPC`와 규칙은 `DESIGN_ART_CONCEPT.md` §7-3): 사람형은 매니퀸 몸 + VARCO 의상을 메시 하나로 굽는 도구(스켈레탈 메시 병합)와 파츠 방식 대비 드로우콜 측정, 동물형은 뼈대별 AnimBP·`MonsterTable` 외형 열(지금 `ApplyMonsterAppearance`는 같은 뼈대 메시 교체만), 동물 공격·피격 동작 출처 결정(VARCO에는 걷기·대기·사망뿐). 범위·순서는 차례가 되면 계획. 완료: 사람형 1·동물형 1이 서버 스폰으로 게임에 보이고 대기·이동·공격·사망 동작, 드로우콜 측정 기록(`TESTING.md`)

### 그 밖
- 콘솔 창에서 직접 띄운 서버를 Ctrl+C로 끌 때 "종료 완료" 뒤 프로세스가 실제로 사라지는지 사용자 확인(CC3 Fable 리뷰 위험 2 — 표준 입력 읽기 스레드가 CRT 락을 쥔 채 막혀 있을 수 있음, 파이프·백그라운드 실행은 확인함). 멈추면 `ReadFile` + `CancelSynchronousIo`로 바꿈
- 중복 접속 킥(`AuthLobby`)도 `ForceClose`가 진행 중인 송신을 취소해 `SC_KICK`이 닿지 않을 수 있음(CC3에서 발견, 시험은 "끊김 또는 KICK"으로 판정) — 정상 종료처럼 송신 완료를 기다린 뒤 끊을지
- 몬스터 표시 높이를 클라이언트 지면에 맞춤(2026-12-02 CC7 플레이 확인, 사용자 "A로, 백로그"): 클라이언트는 몬스터를 서버 z(서버 내비메시 바닥) + 캡슐 반높이에 그려서(D-283, `AJMCharacterBase` `GetServerZOffset`) 초원 하급 몬스터(1001)가 지형보다 14~22cm 위에 측정됨(다른 사냥터 4~5cm, 풀에 가려 화면에는 안 보임). 원인은 내비메시가 지형 높이를 6m 간격으로만 찍음(`NavGenerator` `RecastNavMesh.cpp` `detailSampleDist = 600`). 서버 판정은 모두 x·y 거리라 로직 영향 없음 → 서버 내비메시 정밀도(B)는 손대지 않고, **표시만** 드랍 아이템처럼 서버 x·y에서 아래로 지면을 트레이스해 세움(`ADropItemActor::TraceGroundZ` 재사용 — 풀·소품·캐릭터 무시, 서버 z ±1m 안에서만, 못 찾으면 지금처럼 서버 z, 목표 높이는 서버 위치 갱신 때만 계산해 D-283 떨림 재발 방지). 전후로 발 높이(`pie_chars` `feet_minus_ground_cm`)와 서 있는 몬스터 떨림 측정. 서버 판정에 높이를 넣거나 SV8로 다른 플레이어 높이를 서버가 정하게 되면 같은 방식을 원격 플레이어 표시에도 적용 (→ GP1)
- `monster_ai.sh` 무리 호출 판정 `pack-called-someone`·`pack-call-inside`가 가끔 실패(2026-12-14 GP2 마무리에서 발견, 2026-12-15 보스 전투 회귀에서 다시 약 4회 중 1회 — 에디터가 함께 켜진 상태): 고른 동료가 때리는 순간 배회(400cm/s)로 호출 반경 600 밖에 나가 서버가 아무도 부르지 않음(그 회차 서버 로그에 `무리 호출` 없음, 거리 620 — 서버 동작은 맞음). 시험의 "반경 안 동료" 여유를 250으로 넓히면 대상 찾기가 길어져 먼 거리에서 때리는 다른 실패가 남. 고칠 안: 시험 중 그 지점 1001의 배회를 끄는 데이터 사본(`WanderRadiusCm` 0) 또는 서버 `CallPack` 후보 거리를 Debug 로그로 남겨 시험이 그 값으로 판정. 어그로 판정 둘(`aggro-first-target`·`aggro-switch-110`)은 2026-12-15에 "공격이 올 때까지 3초 기다림"으로 고침(그 뒤 8회 연속 통과)
- `growth_main` "Test2 사망"이 남음(2026-12-14 CC13 회귀 1회차 13/39 — GP2 마무리의 "싸움이 붙은 몬스터 마저 잡기" 도중 두 마리가 함께 붙어 5레벨 Test2가 죽음, 같은 날 최종 판 39/39). 서버 버그가 아니라 시험 전제(한 마리씩) 문제 — 고칠 때는 처치 대상 주변에 다른 몬스터가 없는 자리를 고르거나, 정리 단계에서 Test2 HP가 낮으면 물약·후퇴 (`Server/PerfResults/2026-12-14_224443_regress/growth_main/`)
- Room 부품 캡슐화(CC8 Fable 리뷰 ② 제안 3): 부품 11개가 Room의 `_players`·`_objects`·`_gameMap`·`_info`를 friend로 직접 읽고 씀 — 읽기 접근자로 좁힐지, `RoomTrade`의 `FindTrade`·`EndTrade`·`IsTradeRangeOk`를 `CheckRangeAfterMove` 하나로 묶을지(→ CC11 이후)
- **회귀 `auction_race`의 `list=db` 검사가 가끔 실패 — 조사 필요**(2026-11-30 CC4b·CC4d, 전체 회귀 2/5회, 두 번 모두 "목록 3 ≠ DB 판매 중 4" + 이어진 `cancelrace` 8번째 등록 실패, 단독 재실행은 모두 통과): 같은 숫자가 반복돼 비교 시점(검색 전 0.3초 고정 대기)만의 문제가 아니라 동시 구매 경쟁에서 서비스 목록과 DB가 어긋나는 **서버 경쟁 조건일 수 있음**. 먼저 실패 시점의 서버 로그·DB 등록 상태를 남기도록 시험을 고치고(`Server/Tests/Integration/scenarios/auction_test.py` `list_matches_db`), 서버 `AuctionService` 수량 예약·만료 경로를 점검
- 벽·바위 너머 몬스터의 머리 위 HP 막대가 가려지지 않음(`ANpcCharacter::HpBarComponent`가 화면 공간 위젯) — 마을 벽 너머는 맵별 Room 분할(D-204, DG3)로 사라짐, 그 밖(바위 뒤 등)이 거슬리면 시야선 검사로 숨김(L5, 2026-11-19 사용자 "우선 해결로")
- 내 공격 범위 표시를 디버그 도형에서 데칼 연출로 교체(스킬 조준 표시와 함께 — `AJMMyPlayer::DrawAimIndicator`, CB1·D-199). 몬스터 경고 데칼은 GP3에서 따로 만듦(`ATelegraphDecal`) — 같은 머티리얼 `M_SkillIndicator`라 옮겨 쓸 수 있음
- 사망 표현을 AnimBP 상태(`bIsDead`)로 전환: 지금은 사망 몽타주 + 끝 자세에서 멈춤, 부활 때 몽타주 해제(A2.4, D-149 — 콘텐츠 동결로 미룸). 사망·부활 이펙트(`P_Life_Death`·`P_Life_Resurrect`), 원격 플레이어 머리 위 HP도 같은 때 (마일스톤 3 선택 — 하지 않음)
- 죽은 플레이어만 시야에 있어도 몬스터가 잠들지 않음(`Monster::SleepIfNoPlayer`가 `_viewList`가 비었는지만 봄) — P4는 폐기(D-309) — GP2 몬스터 AI 때 함께 (A2.4 판독, 2026-11-16)
- 200명 램프의 틱 지연 p99가 구간에 따라 30~80ms로 튐(틱 본문 p99는 17ms 이하, 변경 전 서버도 같음 — 2026-11-16 A2.4 A/B). 아래 "유휴 상태 틱 지연" 항목과 같은 원인인지 마일스톤 2 기준선 재측정 때 확인
- 장착 지연 재측정(A3.3, D-163): 200명 램프(개별 계정 봇이 PlayerStart 한 곳에 몰림)에서 장착 요청 → 적용 p99가 75~230ms로 기준 50ms 초과. DB 실행은 p99 22ms 이하이고 같은 구간 틱 지연 p99와 같은 값이라 원인은 Room 잡 대기 — P1b(송신 묶기)와 A5.1(개별 계정 봇 흩어 배치) 뒤 같은 시나리오로 다시 잼 (`TESTING.md` 2026-11-16 A3.3)
- DB 재연결 없음: 실행 중 끊긴 연결을 다시 열지 않음(시작 때의 연결 실패 감지는 CC1에서 해결, 2026-12-02) (→ SV3)
- 스킬 판정 범위 재측정: 2001(반경 190·각도 180)·2002(각도 360) 수치의 측정 근거였던 Greystone 모션이 Downward Slash 등으로 바뀜 → 새 모션 기준으로 다시 재서 `SkillTable.csv` 확인 (DECISIONS D-034, 2026-11-12 W5)
- 로딩 화면 이미지: 사용자가 이미지를 구해 오면 `WBP_SystemMessage` 대기(Waiting) 배경에 적용 (수동 작업 기록, 2026-11-06 예정이었음)
- 연결 끊김 화면 처리(메시지·로그인 복귀): U1 시스템 메시지 창(`UJMUIManager::ShowSystemMessage`) 사용. 서버가 입장을 거부하거나 입장 중 끊기면 "방에 입장하는 중..." 창이 닫히지 않는 문제도 함께 (TODO, M0.5-1)
- 하드코딩 → 데이터: 캡슐/보간/카메라/이동 임계값(인게임 맵 이름은 L2e에서 해결 — D-185, 서버 주소/포트는 CC2에서 해결 — D-326), UI 위젯 이름·크기(`MovementTable`/`UITable`) (TODO 2026-10-20)
- 몬스터 데이터: `template_id` 기반 메시/AnimBP 로드(`DT_CharacterAsset`은 2026-11-10 삭제 — 필요하면 몬스터 전용 테이블을 새로 설계) (TODO)
- 렌더 설정(레이트레이싱 등) MMO 클라이언트 기준 재검토, 안드로이드 토큰 저장소 노출 확인 (TODO)
- 플레이어 ID 충돌: 플레이어 id = 세션 번호(접속마다 +1), 몬스터 id는 100001부터 → 재시작 없이 누적 접속 10만 회를 넘으면 겹침(`Listener.h`, `Room.h`). 오브젝트 id 발급 일원화 (TODO 2026-10-28 QA) (→ SV6)
- 유휴 상태에서도 100ms 틱이 평균 약 10ms(최대 20~30ms) 늦음: Windows 타이머 해상도 + 다음 틱을 실행 시각 기준으로 예약. `timeBeginPeriod(1)` 또는 예정 시각 기준 예약 검토 (TODO 2026-10-28 QA) (마일스톤 3 선택 "틱 타이머 정밀도" — 하지 않음)
- DB: 50자를 넘는 ID/비밀번호의 `MultiByteToWideChar` 버퍼 처리(종료 문자 보장 없음, `DatabaseWorker.cpp`), 평문 비밀번호 — 보안 단계(`is_dummy`는 A5.1) (TODO 2026-10-28 QA) (평문 비밀번호 → SV1)
- 서버 빌드 형 변환 경고 4건 재확인 (TODO 2026-10-28 QA)
- 클라이언트 송신 스레드 1ms 폴링(`NetworkWorker.cpp`의 `FPlatformProcess::Sleep(0.001f)`) (TODO 2026-10-28 QA)
- `ExportSkillTiming.bat` 확인: 에디터를 닫을 때 돌려 SkillTable 1001이 "변경 없음"인지(MC4.2a 때 같은 규칙으로 CSV를 직접 씀) (MC4.2a, `TESTING.md` 2026-11-08)
- A0.4 재확인: `dt` 클램프와 맵 밖 좌표(`GameMap` 셀 클램프)는 재현 수단이 없어 코드 리뷰만 — 하니스로 재확인 (A0.4, `TESTING.md` 2026-10-20)
- 이동 높이 z는 클라이언트 값을 그대로 저장: 3m 넘게 어긋난 z(예: 50m 위)를 보내면 받아들여지고 그 뒤 모든 이동이 지형 검사에서 거부됨(시작 폴리곤을 못 찾음) — 서버가 내비메시 높이로 맞추거나 높이 차이를 검증 (S1 한계, A5.1 메모와 같은 원인, 2026-11-18 L2e 오류 시험에서 재확인) (→ SV8)
- 200명 봇 램프 1회에서 예상 밖 접속 종료 1건(Debug 서버, 서버 경고·오류 0, 같은 조건으로 Debug 1회·Release 1회 더 돌려 재현 안 됨) — 다시 나오면 Debug 로그 레벨로 원인 확인 (2026-11-18 L2e)
- 파티 탈퇴 해산과 던전 로딩이 겹침(CL1 리뷰 S2, 낮음): 2인 파티에서 던전에 들어가는 중(이동·로딩)인 사람이 탈퇴하면 파티가 해산되고 남은 사람이 인스턴스에 자리가 없어 `ownerSessionId = 0`이 되어, 탈퇴자가 도착 뒤 던전에 남음(방 안에 있었다면 내보내짐). `WorldService.cpp` `RemoveFromParty`·`OnPlayerMoved` — 탈퇴자의 인스턴스 자리를 기억해 도착 때 내보내기
- 레벨 전환 직전 파티 초대 창(CL1 리뷰 C3, 가능성): `SC_ROOM_CHANGE` 뒤 `OpenLevel`까지 Tick 1~2번 사이에 `SC_PARTY_INVITE`가 오면 옛 레벨 위젯에 창이 켜졌다 사라져, 새 레벨에서는 초대가 있는데 창이 숨겨져 있음(P 키로는 보임) — 새 HUD를 만들 때 `HasInvite`면 창을 엶
- protobuf well-known types(`Timestamp`·`Any` 등 `import "google/protobuf/..."`)를 쓰게 되면 원본 `.proto`를 `Common/Protocol` 아래에 두고 `GanPackets.bat`에 `-I` 추가(CL1에서 `ProtobufCore/Include`의 원본 `.proto`를 지움 — 대응 헤더 `timestamp.pb.h` 등은 남김)
- 소비 아이템 사용이 Room 이동 중인지 보지 않음(A4.4 점검 A1, 2026-11-24 사용자 "백로그에 적기만"): `Room::PlayerUseItem`이 `itemOp.inFlight`만 보고 `roomMove.Active()`를 보지 않음 — 이동 표시 뒤 결정 전에 물약을 쓰면 이동이 `abortBusy`로 취소됨(데이터 손실 없음). 고칠 때는 `CheckItemRequest`처럼 이동 중 `BUSY` 한 줄 (`AUDIT_2026-11-24_DB_PATHS.md`)
- 소스 주석에 CC8 전 `Room::` 이름이 남음(2026-12-03 CC10 판독, D-333 — 문서는 고쳤고 주석은 백로그): `Room::OnItemOpDone` → `RoomItems`(`ServerData.h:45`, `DatabaseWorker.h:33·39`, `AuctionService.h:20·21·78`, `AuctionService.cpp:333`, `Inventory.h:18`, `Player.h:101`), `Room::NotifyClosedIfDone` → `RoomSaves`(`AuthLobby.h:34`), `Room::UpdateZones` → `RoomCombat`(`CombatProcessor.cpp:20`). 동작 변화 없음, 다음 서버 코드 항목 때 함께 재검토(2026-12-03)에서 더 찾음: `CombatProcessor.cpp:27`, `RoomCombat.h:26`, `Player.h:110·213`, `AuctionService.h:19·76`, `AuctionService.cpp:293`, `WorldService.h:21`(옛 `Room::UpdateProjectiles`·`StartItemOp`·`CastSkill`·`EjectPlayer`·`PlayerAuctionMy` 등). 클라이언트 `UI/InventoryWidget.h:67` 주석 "무기는 등에 멘 Idle"은 실제로 손에 든 Idle(`SetAlwaysDrawn(true)`).
- 서버 `DB_ItemOp`를 종류별 구조체(`std::variant`)로 — 지금은 16종류 필드를 한 구조체에 모아 잘못된 종류의 필드를 읽어도 컴파일러가 못 잡음(2026-12-10 SOLID 점검, D-340 — C4062 오류화로 `DatabaseWorker::RunItemOp`의 빠진 case는 막았으므로 미룸. 경매 `switch`는 아래 줄처럼 `default`가 있어 C4062가 못 잡음 — CC12 교차 검토 Codex, 2026-12-11)
- 클라이언트 창 배타 검사(상점·경매·거래가 함께 열리지 않게)가 `JMAuctionManager`·`JMShopManager`·`JMObjectManager`에 흩어짐, 인벤토리·HUD 위젯은 패킷을 매니저 없이 직접 보냄(2026-12-10 SOLID 점검, D-340 — 창이 늘어나면 `UJMUIManager`에 배타 그룹으로 모으기)
- 서버 Room 부품의 DB 의존(`GDbWorker` 직접 호출)을 좁은 인터페이스로 주입 — DB 없이 `ApplyItemOpResult`·저장 규칙을 단위 시험해야 할 때만(2026-12-10 SOLID 점검, D-340 — SV2 대상은 DB가 필요 없어 하지 않음)
- 경매 `AuctionService`의 `switch (op.kind)` 두 곳(요청 검사·`OnOpDone`)에 `default`가 있어, 새 경매 `ItemOpKind`를 넣고 분기를 빠뜨려도 컴파일이 통과하고 실행 중 `NOT_ALLOWED`로 거부됨 — 경매 종류만 case로 적고 나머지 종류를 명시해 `default`를 없앨지 판단(열거형 `switch`에 `default`를 두지 않는 규칙의 기존 위반, D-340 기준 백로그)(CC12 교차 검토 Codex, 2026-12-11)
- 원거리 몬스터 1006 돌(9006, 관통·`MaxTargets` 1)의 멈춤: 발사 타이머(1,800ms)보다 그 공격자의 `SC_DAMAGE`를 먼저 처리하면 `UJMFxManager::OnHit`이 멈출 액터가 없는 기록을 지우고, 뒤에 생긴 돌은 끝까지 날아감(가까운 거리 + 프레임 끊김일 때, CC12 전부터 같은 순서) — 사용자 PIE에서 가까운 거리로 재현되면 "발사 전에 다 맞음" 표시를 남겨 생성 즉시 멈추게 고침(CC12 교차 검토 Codex, 2026-12-11)
- 부활 뒤 한손검 위치가 본인·관찰자 화면에서 어긋남(2026-12-14 애니메이션·장비 점검 `Docs/QA/2026-12-14-animation-equipment/`): 한손검을 든 채 죽고 부활하면 본인 화면은 계속 오른손(`WeaponSocket_R`, 74초 뒤에도), 관찰자 화면은 등 — 재접속하면 등으로 돌아옴. 원인 후보는 사망 중 끝나는 무기 넣기 타이머(`BeginSheathe`가 사망 상태면 바로 반환)를 부활 때 다시 걸지 않음(`JMPlayer.cpp`·`JMCharacterBase.cpp`). 고칠 때는 공격 직후 사망·넣기 도중 사망·이미 등에 멘 채 사망을 나눠 두 창이 같은 자세가 되는지 확인(보스 전투 PIE 때 함께 확인)

### 끝난 항목이 남긴 것 (2026-12-01 CC5 — 옛 마일스톤 1·①~④ 구획의 "남긴 것"에서 아직 열린 것만 옮김, 원문은 git 이력)
- 맵·마을(L2d·L2e·L5): 정거장 승강장은 회색, 넓은 광장은 비어 보임, 모닥불 불꽃 이펙트 없음, 닫힌 문에 포털 이펙트 없음(F 안내 글자로만), 벽 가까운 나무 꼭대기가 마을 안에서 보일 수 있음. 정거장 포털 110은 승강장 위라 걷는 영역에서 1.35m 떨어짐(트리거 반경 안 — 쓰게 되면 위치 조정). 얇은 나무 줄기(반지름 14~25cm)는 서버 이동 검증이 막지 못함(정직한 클라이언트는 UE 충돌로 막힘)
- 포털(L5): 시전 중·재사용 대기 중 포털 거부는 응답·안내 없음, 사망 중 포털 거부는 원시 소켓 미확인
- 클라이언트 성능(L2f): 20명 화면은 PIE 기준 60fps 경계(패키지 빌드 측정은 백로그 MC5.1), 60·100명에서 급락(캐릭터당 스켈레탈 메시 컴포넌트 약 8개 — 메시 병합 D-091, GP1 사람형 도구와 관련), 봇이 움직일 때의 20명 화면 미측정. 팩 폴더 리디렉터 26개(`ParagonSample` 맵용 — 팩을 지울 때 정리)
- 몬스터(L3): 어그로 테이블 없음, AI 판단 주기 500ms 등 하드코딩 상수(추격 제한이 최대 약 2m 넘어감), 경로 실패 시 홈으로 옮기는 분기 미확인 — GP2 때 함께 검토
- 상점 NPC(L4): NPC 머리 위 이름표 없음(F 안내 글자로만), 품목 칸 마우스 설명 없음, 사망 중 상점 거부 원시 소켓 미확인, NPC 전용 액터 클래스 없음(`BP_Player`로 그림 — GP5 때 판단)
- 전투(CB1·CP1·FP1): Swing End 노티파이 위치는 판정 시점 + 0.2초 초안(옮기면 `ExportSkillTiming.bat` → 서버 재시작), `TestLevel`의 `ATestPlayer`와 몬스터에는 공격 중 이동 잠금 없음, 원격 플레이어 화면의 범위 표시 없음, 마우스 상하에 몸이 반응하는지 AnimBP 미확인, 피격 경직 중 공격 되돌림 단독 시험 없음, 이펙트 없는 장판의 임시 디버그 원은 거부 때 지워지지 않음. 3003 피격 이펙트가 "공격자의 마지막 스킬"로 골라짐(`SC_DAMAGE`에 스킬 id 없음), 서버 판정이 높이를 보지 않음, 드랍 낙하는 근처 시체·플레이어로 추정(패킷 표시 없음)
- 연결(A5.0): 송신 큐 상한은 패킷 수 기준(바이트 아님 — 최악 4,000 × 8KB), 유휴 검사 주기 5초는 코드 상수(`AuthLobby::IDLE_CHECK_INTERVAL_MS`), 끊기 직전 `SC_KICK`은 커널 송신 버퍼가 차 있으면 취소될 수 있음, 다른 PC 사이 실제 네트워크의 유휴 판정 미확인
- Room·채널(DG3a·DG3c-1): `PlayerEnterRoom`에서 `AddObject` 실패 시 명부·채널 인원이 남음(지금은 일어나지 않음), 채널 배정 실패 시 입장 요청이 Debug 로그로만 버려짐, 새 채널 생성 실패 경로 미실행, `Room::InitRoom`이 잡 큐 밖에서 Room 상태를 만지는 유일한 예외(CC8 확인: `WorldService`가 Room을 만든 직후 `RoomManager`·목록에 넣기 전에 서비스 잡에서 1회 부름 — 그 안의 첫 틱이 예약한 작업이 `InitRoom`이 끝나기 전에 실행될 수 있는지는 미확인), 인스턴스 생성(맵 로직 JSON 파싱 약 0.5ms)이 서비스 큐 안에서 돎, 던전 안 4인 파티·죽은 채 동반 입장 미확인
- 부하·봇(RC2·A5.1·A5.2·A5.4): 한 화면 약 150명에서 받는 쪽 한계(표시 정책), 한 Room 밀집 500명 틱 지연 p99 약 18ms(송신 무관, 미조사), DB 연결 8개 비교(5,000명 동시 접속 때만 의미), 봇 z는 캡슐 반높이 96 상수(서버 `DUMMY_STAND_UP_CM`·봇 `kStandUpCm` — 캡슐을 바꾸면 함께), 사냥 봇의 남의 드랍 줍기 `NOT_OWNER`가 줍기 요청의 약 40%, 거래 상대 취소 직후 제시·잠금 `NOT_ALLOWED`(경합), 활 봇도 190cm까지 다가가 쏨, 채팅은 방 전체 방송이라 받는 양이 N²

---

## 완료 이력
형식: `- [완료] ID 제목 (날짜, 근거 문서)`. 상세는 `TESTING.md`(T)·`DECISIONS.md`(D).

### 마일스톤 3
- [완료] CC13 AI 협업 기반 (2026-12-14~15, D-341, T·사용자 확인 — 2026-12-15 `/memory`로 `AGENTS.md` 로드 확인) — 공통 규칙 루트 `AGENTS.md`(모든 에이전트) + 루트 `CLAUDE.md`는 `@AGENTS.md`와 Claude 전용, 협업 계획 `Docs/AI_COLLABORATION_PLAN.md` 축소·운영 도입, 공유 자원 잠금(`Server/Tests/lock.sh`, `test-accounts`·`ue-editor`·`runner-ports`, 실행기 자동 잠금·남의 서버 끄지 않음), `codex-review` 스킬
- [완료] CC10 CLAUDE.md 줄이기 (2026-12-03, D-333, T·사용자 확인) — `Server/CLAUDE.md` 62.3 → 24.1KB·`UEClient/JM/CLAUDE.md` 32.7 → 16.8KB(규칙·함정·지도만), 상세는 새 `Docs/SERVER_INTERNALS.md`·`CLIENT_INTERNALS.md`와 설계 문서 구현 메모로. 재검토(지운 줄·코드 대조·작업 시나리오)와 이중검토로 낡은 문장·문서 사이 모순을 고치고 방을 떠나는 경로·부품 추가·키 배치·새 표 절차를 보강, 깨진 링크 0
- [완료] CC11 명명 규약 (2026-12-03, D-331·D-332, T·사용자 확인) — 규칙 문서 `Docs/CODING_STYLE.md`(서버·클라이언트·에셋·Python), 규칙에서 벗어난 이름 즉시 수정(DB·protobuf 대응은 예외 — `Db` 통일·public 내부 상태 private·UObject 아닌 클래스 `F`·bool `b`·`UJMDataManager`/`UJMNetworkManager`·Room 부품 `GetX()` 등), 쓰지 않는 코드 삭제, `JM` 접두는 역할 기준, 맵 접두 없음, BP 이름 유지. 커밋 4개(서버 2·클라이언트 2), 회귀 62/62·`shutdown` 4/4·200명 램프·2인 PIE 두 번
- [완료] CC3 정상 종료 (2026-12-03, D-330, T) — Ctrl+C·Ctrl+Break·콘솔 `quit` → 리슨 소켓 닫기 → 전원 사유 없는 `SC_KICK` → 기존 퇴장 저장 경로 대기(`ShutdownWaitSec` 30, 넘으면 ERROR) → 지표·Timer·DB·IOCP 정지·join → 코드 0, 런타임 `exit(-1)` 제거(감사 F6). 시험 실행기는 `quit`으로 끄고 회귀 묶음 `shutdown`(플레이 중·DB 작업 중·상한 초과 종료 뒤 DB 대조) 추가, 200명 접속 중 종료 124ms. Fable 리뷰 1회(4건 반영)
- [완료] CC8 Room 구성 분리 (2026-12-02~03, D-329, T) — Room 4,772 → 1,018줄: 부품 11개(전투·드랍·NPC·성장·저장·아이템·거래·상점·경매·퀘스트·Room 간 이동, 모두 Room 스레드), `PushJob(&RoomX::Fn)` 템플릿(별칭 `shared_ptr`), `ApplyItemOpResult` 496줄 → 공통부 + 부품별 `Apply*Result`. 커밋 C1~C3 + Fable 리뷰 2회(버그 0, 개선 반영 커밋 1). 회귀 62/62·200명 램프, 같은 PC 2,500명 A/B 틱 p99 3.0 → 3.0ms. `Player.h`의 Room 의존 끊기(`RoomTypes.h`)는 pch가 `Room.h`를 포함해 효과가 없어 생략. 지도는 `Server/CLAUDE.md` "Room 부품 지도"
- [완료] CC1 DB 연결 버그 (2026-12-02, T) — `DBConnection::Connect` 실패 감지(반환식이 항상 참이었음)·ODBC 진단 ERROR 로그, 연결 소멸자·풀 해제 순서 연결 → ENV·실패 시 정리, 잘못된 연결 문자열 3종으로 시작하면 원인을 남기고 멈춤 확인, 회귀 62/62·200명 램프
- [완료] CC7 로그·디버그 명령 (2026-12-02, D-328, T·Claude 플레이 확인 — 사용자가 Claude 확인으로 갈음) — `LogTemp` 158줄 → `JMLog.h` 카테고리 6개 + 에디터 `LogJMEditor`, 개발 명령 43개 `AJMPlayerController` → `UJMCheatManager`(출시 빌드 제외, Shipping 컴파일 확인), 2인 PIE로 마을 NPC 3곳·사냥·사망·부활·Room 이동·던전 입장/퇴장 확인 — 오류·버그 0
- [완료] CC9 `AJMMyPlayer` 분리 (2026-12-02, D-327, T·사용자 PIE) — `Player/Components/`에 이동 송신·시전·상호작용 부품 3개(액터 1,843 → 697줄), HUD 직접 호출 약 25곳 → `UJMObjectManager` 델리게이트 5개, 채팅 → `UJMUIManager::AddChatLine`, 매니저 8개 `Game/` → `Managers/`. 2인 PIE(이동·시전 롤백·NPC·포털·HUD·채팅·던전 전환) + 사용자 PIE 확인
- [완료] CC2 클라이언트 접속 (2026-12-01, D-326, T·사용자 PIE) — 백그라운드 접속(논블로킹 Connect·5초 타임아웃·취소), 주소는 `DefaultGame.ini` `ServerHost`·`ServerPort` + 명령줄 덮어쓰기, 로그인 화면 상태 3가지·연결 전 요청 막음, 자동 로그인은 연결된 순간. 서버 끔·응답 없는 주소·접속 중 PIE 종료·2인 PIE·강제 종료 뒤 재연결 확인
- [완료] CC5 문서 정리 (2026-12-01, D-318, T·사용자 확인) — 끝난 문서 3개(`HANDOFF_MODULAR_EQUIPMENT_VARCO`·`FX_REVIEW`·`PERF_BASELINE_2026-11-06`) 삭제 + 링크 수정(깨진 링크 0, `reader` 검사), ROADMAP 재작성(①~④ 구획을 완료 이력으로, 남긴 것은 백로그, "현재 위치" 다시 씀), 백로그 "빈 방이 삭제되지 않음" 닫음
- [완료] CC4 서버 저장소 구조 정리 — 현업 방식 (2026-11-30~12-01, D-319~D-325, T) — 역할별 폴더(`ServerCore`·`GameServer`·`Tools/`·`Data/`·`Database/`·`Tests/`·`Scripts/`), 봇 3종 → `DummyClient`(기본 창 없음·`--view`), exe 기준 경로·출력 `Binaries/`·`Saved/`, protobuf vcpkg 36.2(서버·UE 동시, Setup 스크립트), 생성 코드 두 곳, 측정 원자료 저장소 밖 zip(옛 스크립트는 이름·경로만 고침). 단계 CC4-0·CC4a~g마다 회귀 62·200명 램프, UE 빌드·2인 PIE, 새 clone Setup → 서버·UE 빌드 확인. CC6 흡수

### 마일스톤 2 — 수치
- [완료] ④ 중간 마무리 `main` 병합 + 태그 `ms2` (2026-11-30, D-143·D-314) — `Jeonghoon` fast-forward 병합, Fab 에셋은 그대로 공개(D-314)
- [완료] FP2 짧은 마감 PIE (2026-11-30, D-282·D-311, 사용자 확인) — A7.4 촬영에 합침: CL1 리뷰 수정분 C2 물약 칸 등록·사용(C6b)과 P2 원격 이동 보간(C8~C11)을 시연 영상으로 사용자가 확인
- [완료] P2 이동 패킷 묶기 (2026-11-24 구현, 2026-11-30 사용자 확인, D-306·D-307, T) — 틱마다 수신자별 이동 묶음 패킷, 같은 PC 2,500명 송신 메시지 −83%·서버 CPU 543 → 289%, 회귀 62/62, chaos·200명 램프, MC4.1b 비교 나빠짐 없음, 원격 이동 보간은 FP2 영상으로 확인
- [완료] A7.1 아키텍처 다이어그램 (2026-11-30, D-313, 사용자 승인) — SVG 2장 `Docs/architecture/`(① 시스템 구성 ② 서버 스레드·작업 흐름), README "구조"의 글자 흐름도를 교체. Fable reader 코드 대조 2회(1차: 경매 화살표 오류·빠진 경로 2·문구 5 수정, 2차: DataTable 범위 등 문구 정정 + 읽기 우선 재배치), README 폭·다크 모드·글꼴 없는 환경 렌더링 확인
- [완료] A7.3 루트 README (2026-11-30, D-312, 사용자 승인) — 최소안: 소개·시연 영상·핵심 수치·구조·폴더·AI 작업 방식·빌드·에셋 출처(커밋 8acaedb8) + 빌드 절에 `schema.sql` 한 줄·`BENCHMARK.md` §7 링크. 부하 시험·한계는 `BENCHMARK.md`로 갈음
- [완료] A7.4 시연 영상 (2026-11-24, D-311, 사용자 승인) — 1편 3분 16초, 한국어 자막. 시험 촬영(사용자 플레이·OBS)이 "길고 난잡"해 전부 재촬영: Claude가 PIE를 자동 조작(`world.py` `pie_play`·`hunt`·`approach`·`follow_cam`, 개발 콘솔 명령 `Interact`·`QuickSlotSet`·`QuickSlot`·`TradeOffer` 추가)하고 ffmpeg 화면 복제 캡처로 클립 15개 녹화(`Tools/Demo/rec.ps1`), 사용자가 Clipchamp로 컷 편집, Claude가 자막·카드(`Tools/Demo/make_cards.py`·`srt2ass.py`·`burn.ps1`) 입힘. 시연용 단축(영상 자막에 밝힘): 촬영 서버만 데이터 사본(`Tools/Demo/demo_data.py` — 1001·1004·1005 HP·공격력 낮춤), 퀘스트 15마리는 DB로 건너뜀, 던전 이동은 `[Debug] PortalNoRange`. 동접 장면: PC DummyClient 2,500 + 노트북 2,500 + PIE 1 = 약 4,950명, 녹화 중 틱 지연 p99 중앙값 23·41ms(에디터·봇·서버가 PC 하나 공유 — 합격 판정은 BENCHMARK 측정). 기록 `Server/PerfData/2026-11-24_A7.4_demo/`, 대본·자막·카드 `Docs/demo/`. YouTube 일부 공개 https://youtu.be/bJ_Oc8HYgQE (2026-11-24 사용자 업로드) — README 링크는 A7.3에서
- [완료] A7.2 벤치마크 보고서 (2026-11-24, D-310, 사용자 승인) — `Docs/BENCHMARK.md`(한국어, 10-31부터 개선 서사, 5,000명 서버 합격 + 조건) + 그래프 7개 `Docs/benchmark/`(`Tools/Benchmark/make_figures.py`), P2 뒤 핫존 50·100 재측정 8회 합격(`TESTING.md` 2026-11-24 A7.2), Fable 교차 검증 반영, 어긋난 문서 값 3곳 수정
- [완료] A4.4 DB 작업 구조 점검 (2026-11-24, D-309, 판독·사용자 확인) — 24경로: 21 지킴·2 예외(시작 때 동기)·1 어긋남(A1 → 백로그), 점검표 `AUDIT_2026-11-24_DB_PATHS.md`(A7.1·A7.2 근거)
- [완료] A5.4 단계 램프 1,000 → 2,500 → 5,000 (2026-11-24, D-302~D-308, T·사용자 승인) — a 이동 틱 지연 = 전원 계획 탓(측정은 고성능), b 안전 접속 속도 1,600명/초, c 노트북 봇 + 서버 PC 실행기로 2,500명까지 합격·5,000명 불합격(송신 약 100만 메시지/s에 Room 큐가 밀림), d P2 이동 묶음 뒤 5,000명 2회 합격(틱 지연 p99 938~1,115 → 6ms, 송신 약 18만/s, 핑 p99 PC 19~21ms·노트북 106~168ms) — 자료 `Server/PerfData/2026-11-24_A5.4a`~`A5.4d`, `Tools/BotPack/results/`
- [완료] A5.3 클라이언트 지표 (2026-11-24, D-301, T) — `loadtest.csv` 끝에 `connect_attempts`·`connect_ok`·`login_ok/fail/retry/give_up/timeout`(누적)·`login_p99_ms`·`bot_mem_mb` 열, 실행 끝에 `loadtest.summary.csv` 한 줄(RTT·로그인 p50/p95/p99/max, 평균 packets/s, 서버·봇 CPU 평균/최대·메모리 최대). 계정 봇 1,000명 혼합 1회(`Server/PerfData/2026-11-24_A5.3/`): 1000/1000, RTT p50/p95/p99 1.0/12.6/21.5ms, 요약 = 콘솔 `[summary]`, ERROR 0·broken 0
- [완료] A5.2 봇 행동 프로파일 (2026-11-24, D-296~D-300, T) — 봇 계정 `bot_0`~`bot_4999`(SQL, 일반 로그인), `[Debug] BotAccountPrefix` 분산 배치, 프로필 idle·move·chat·hunt·loot·trade·auction + `--mix`, 사냥 봇 스킬 시간·쿨타임·이동 잠금(속도 사유 이동 거부 2,744 → 0, 공격 성공률 20 → 94%), 로그인 재시도. 프로필별 200명 램프·계정 봇 1,000명 혼합(309/691)·chaos·강제 종료 3회 통과(실패·`logDrop`·ERROR 0, 거래·경매 골드·수량 보존)
- [완료] A5.1 더미 로그인 제한·분산 배치·봇 내비메시·외형 다양화 (2026-11-24, D-291~D-294, T) — 기본 설정에서 `is_dummy`·`dummy` 계정 로그인 거부, `AllowDummyLogin=true` + `DummyRoom=spread`로 봇 1,000명 램프 통과(300/700, 스폰 지점별 7~8명), 지형 사유 이동 거부 1056 → 5, 원격 봇 높이 = 바닥 + 캡슐 반높이 96, 시험 스크립트 42개에 `AllowDummyLogin=true`
- [완료] CL1 폴더·코드 정리 (2026-11-24, D-290, T) — DG3b·DG2·DG3c-1·DG3c-2·DG4 코드 리뷰(수정 S1 퀘스트 저장·C1 허공 횃불·C2 아이템 재사용 표시·C4 사망 기록), `ParagonSample` 맵·데이터·기본값 정리, `World/Dep`·`_Core/Materials·Environment` 삭제, `ProtobufCore/Include` 헤더 152개만(새 패킷 왕복 시험 통과), M3 폐기
- [완료] FP1 PIE 최종 확인 + 버그 수정 (2026-11-23~24, D-282~D-289, T) — 사용자 PIE(Test1·Test2 2창 + 봇 20명)로 `[확인 대기]` 전체 확인. 버그 수정: 멈춘 몬스터 떨림(D-283), 3003 판정·표시(D-284·D-288), 공격 후 마우스로 몸 회전(`BP_MyPlayer` 컨트롤러 회전), 1301 투구 90° 회전(yaw 0), 인벤토리 미리보기 자세(속도 0) — 추가 요청: 인벤토리 80칸 스크롤(D-285), 몬스터 HP바 조건 표시(D-286), 드랍 외형·낙하(D-287), 파티 안내 알림 줄(D-289). 회귀 62/62(Q1 `run_regress.sh` 54 + A4.3 raw 8)
- [완료] DG3b 분할·Room 이동 (2026-11-20 구현, D-223, FP1 사용자 PIE 2026-11-24) — 채널 정원 500 유지(D-289)
- [완료] DG2 파티 (2026-11-20 구현, D-224, FP1 사용자 PIE 2026-11-24) — 결과 안내 중 거절·시간 초과·해산은 사라지는 알림 줄로(D-289)
- [완료] DG3c-2 인스턴스 던전 클라이언트 (2026-11-21 구현, D-226, FP1 사용자 PIE 2026-11-24)
- [완료] DG4 던전 맵 제작 (2026-11-21 구현, D-227~D-231, FP1 사용자 PIE 2026-11-24)
- [완료] A6.3b 경매장 UI (2026-11-21 구현, D-234, FP1 사용자 PIE 2026-11-24)
- [완료] AU2b 경매장 재기획 클라이언트 (2026-11-23 구현, D-281, FP1 사용자 PIE 2026-11-24)
- [완료] IT0 장비 에셋 폴더 정리 + 카탈로그 (2026-11-21 구현, D-241, FP1 사용자 PIE 2026-11-24)
- [완료] WT1 양손검 (2026-11-22~23, D-240·D-273, FP1 사용자 PIE 2026-11-24)
- [완료] SK2 무기별 공격 3칸 (2026-11-23, D-278, FP1 사용자 PIE 2026-11-24 — 3003은 D-284·D-288로 보완)
- [완료] MC4.2 무기 타입별 레이어·몽타주(d-2 활·e 장갑·f 방패) (2026-11-08~10 구현, FP1 사용자 PIE 2026-11-24) — 활 시위 표현은 지금 방식(권장안 A)으로 확정, 화면 임시 표시 `[SkillAim]` 삭제(D-289)
- [완료] MC4.3 비전투 시 무기 등에 메기 (2026-11-22 구현, FP1 사용자 PIE 2026-11-24)
- [완료] MC4.5 이펙트 연결·PIE 확인 (2026-11-22 구현, FP1 사용자 PIE 2026-11-24)
- [완료] UI0~UI8 UI 다듬기 (2026-11-22~23 구현, D-270~D-277, FP1 사용자 PIE 2026-11-24)
- [완료] A2.3b 성장 + MP 서버·클라이언트 (2026-11-22 구현, D-253~D-260, FP1 사용자 PIE 2026-11-24)
- [완료] IT2 등급 외형 메시 (2026-11-22 구현, D-239·D-252·D-256·D-267, FP1 사용자 PIE 2026-11-24 — 1301 투구 회전 수정)
- [완료] IT3 아이템 데이터 (2026-11-22~23 구현, FP1 사용자 PIE 2026-11-24)
- [완료] Q1 퀘스트 (2026-11-22~23 구현, D-259·D-261~D-266, FP1 사용자 PIE 2026-11-24)
- [완료] AU2a 경매장 재기획 서버 (2026-11-23, D-281, T) — 이름 검색·열 정렬 3종 × 방향·50줄 커서·검색 5초/그 밖 1초·1개당 가격·부분 구매(수량 예약, `Auction_Sale`)·끝난 등록 사유, 마이그레이션 0010, `MaxStack` 100. 원시 소켓 경매 17/17·Q1 109/109·성장 48/48·200명 램프 2회 통과
- [완료] VF1 VARCO 플로우 분할·화풍 통일 (2026-11-23, D-279·D-280, T) — 화풍 자체 평가(배경 뺀 채도: 마을 0.38·던전 0.35·00 0.36·02 0.28·03 0.45, 01 가죽 0.53 불합격), 01은 `M_Equip_PBR` `Desat` 0.4로 아이콘 0.69 → 0.54(재생성 없음, 아이콘 33개 회귀), 플로우 9개(`JH_MMO_Style`·`Equip_00~03`·`Env_Village`·`Env_Dungeon`·`NPC`·`Archive`)에 기준 이미지·템플릿, 수치 검사 `lineup.py --stats`, 시험 컨셉 1장(50포인트 — 눈 55/60·수치 +0.11 불합격), NPC 규칙(NPC1로)
- [완료] IT1 기획 설계안 (2026-11-22, D-253, `Docs/DESIGN_BALANCE.md`) — 1차(목표 플레이 시간 역산)를 사용자 의견으로 2차(쉬운 숫자·전투 감각 검사)로 바꿈, 검사 질문 8개 중 HP 회복(5초마다 20%)·옛 판금(백업 후 이어받기)은 사용자 수정, 나머지 추천 승인. 그래프 페이지(claude.ai 아티팩트) 함께. 사용자 검사 통과
- [완료] IT2a 등급 전신 컨셉 (2026-11-21~22, D-239·D-251·D-252, T) — 6장 생성·자체 검수로 G03·G04·G05 재생성(누적 900포인트), 등급 4단계로 줄이며 G00·G02·G03v2·G05v2 채택. 사용자 승인
- [완료] CT0 콘텐츠 다듬기 계획 (2026-11-21, D-236~D-241) — 순서(외형 먼저)·3일 상한·두 줄 병렬·묶음별 항목과 완료 기준(IT0~IT3·WT1·MD1·A2.3b+MP·Q1). 사용자 승인
- [완료] PL1 사전 램프 (2026-11-21, D-242, T) — 더미 봇 250 → 500 → 750 → 1,000명, 사냥·분산 프로필 + 진단 4개(핑만·봇 스레드 8·서버 워커 12·이동 간격 1초), 14회 모두 실패·`logDrop`·오류 0. 사냥 1,000명 틱 지연 p99 8ms·서버 CPU 약 1코어·메모리 101MB → 구조 병목 없음. 분산은 250명부터 p99 26~54ms로 인원과 무관하게 초과 — Room당 이동 패킷 빈도에 묶이고 방 스레드는 한가함(원인 미조사, 서버 소켓 `TCP_NODELAY` 꺼짐 확인). Claude 테스트(`Server/PerfData/2026-11-21_PL1/results.md`)
- [완료] A4.3 Room 간 경매장 서버 (2026-11-21, D-159·D-234·D-235, T) — 전역 `AuctionService`(판매 중 목록·필터별 가격순 색인·처리 중 표시·만료 묶음), `Auction_Listing`·`Player_Mail`(마이그레이션 0008), 패킷 CS 1024~1029·SC 2024~2026, 경매 NPC(`NpcTable.Auction`, `Continent01` 교역소 앞 마커 401). 쓰는 곳: 검색·구매·내 목록 = 던전 밖 어디서나, 등록·취소·수령 = 경매 NPC 근처. 혼잡 기준 `AuctionDbMaxInFlight`(넘으면 `TRY_LATER`). Claude 테스트: 원시 소켓 14개 시나리오(다른 Room의 등록 → 구매 → 양쪽 수령, 동시 구매 한 명만 성공, 재시작 뒤 등록·수령함 유지와 밀린 만료 포함)·회귀 8개·250명 램프 통과(`Server/PerfData/2026-11-21_A4.3/`)
- [완료] DG3c-1 인스턴스 던전 서버 (2026-11-21, D-218·D-225) — Room 닫기(`Room::Close`·`JobQueue::CloseSendBatch`·예약 잡 약한 참조, 감사 F8), 임시 레벨 `Continent01_Dungeon`·내비메시·테이블 행, `WorldService` 인스턴스(빈 인스턴스는 바로 닫음), 레벨이 바뀌는 이동의 로딩 대기(`CS_ENTER_ROOM`), 던전 규칙(리스폰 없음·우두머리 클리어 `SC_DUNGEON_STATE`), 파티 연동(동반 입장·`IN_DUNGEON`·탈퇴 시 마을로), 봇 `--dungeon`. Claude 테스트: 원시 소켓 15개 시나리오 + DG3b·DG2 회귀 통과, 인스턴스 250개(봇 500)에서 던전 틱 지연 p99 2ms·CPU 24%, chaos 2,600개 생성 = 닫음·잔류 0 (T 2026-11-21 DG3c-1, `Server/PerfData/2026-11-20_DG3c/`)
- [완료] P1a 송신 지표 (2026-11-19, D-205) — `NetStats::SendCalls`·`SendBufs` → `[metrics]` `sendCalls/s`·`bufsPerSend`, `metrics.csv` 헤더 중복 수정 + `run_id`·p99 열, 측정 자료 보관 규칙(`TESTING.md` "부하 테스트 하니스"), P1b 전 기준선 매트릭스 16회(`Server/PerfData/2026-11-19_P1a_baseline/`): 핫존 100 워커 6 호출당 메시지 1.00(핑 p99 145~154ms) / 워커 1 11.5~16.0(17~25ms) (Claude 테스트)
- [완료] RC2 Room 수용 인원 재측정 (2026-11-19, D-209·D-210) — P1b 뒤 504m `Continent01` Room 하나·워커 6, 19회(`Server/PerfData/2026-11-19_RC2_room_capacity/`, `DESIGN_WORLD.md` §14-4): 분산 250명 통과(핑 p99 20~23ms·틱 지연 6~10ms, 전투 포함도 통과), 375명 틱 지연 근소 초과, 500명·마을 500명도 붕괴 없음 → `RoomCapacity` 250, 밀도 설계 기준 핫존 40~50명·그 밖 평균 20명 이하 (Claude 테스트 + 사용자 결정)
- [완료] DG1 파티·인스턴스 던전·Room 간 이동 상세 설계 (2026-11-19, D-215~D-219) — `DESIGN_PARTY_DUNGEON.md`(사용자 승인): 포털 기준 Room 분할(마을/사냥터/던전 인스턴스), 채널 자동 배정·채널 500명(Room별 정원 없음), Room 간 이동 절차(끝나지 않은 일 대기), 파티(같은 채널·드랍 공유), 던전 규칙, 구현 순서
- [완료] P1b 송신 묶기 (2026-11-19, D-206~D-208) — 잡 큐 작업 안의 `Session::Send`는 큐에만 넣고 세션별로 `SendFlushIntervalMs`(10ms)마다 `WSASend` 1회, 8개 넘는 세션은 16개씩 IOCP 워커에게, `TimerResolutionMs` 1. 핫존 100 핑 p99·틱 지연·호출당 메시지·분산 1,000·chaos 통과, 서버 CPU ≤ 25%는 기록용(D-208). Claude 테스트 + 사용자 PIE 확인(2026-11-19). 자료 `Server/PerfData/2026-11-19_P1b_*`, `TESTING.md`
- [완료] CP1 클라이언트 선반영 (2026-11-19, D-211~D-214) — 내 스킬·공격을 입력 즉시 시작(몽타주·무기 꺼내기·쿨타임 표시·이펙트·잠금)하고 거부면 되돌림. `CS_ATTACK`·`SC_ATTACK` 요청 순번, 거부 `SC_ATTACK_RESULT`(2032), 클라이언트 사전 검사 + 서버 허용 오차 `AttackEarlyToleranceMs` 100, 개발용 지연 `jm.NetLagMs`·`jm.NetLagJitterMs`·`AutoAttack`·`AttackStats`. 부하 회귀 없음(사냥 250명 핑 p99 13ms), 허용 오차 0의 최속 연타 거부 4%·23%·38%(지연 0 / 200 / 200±50ms) → 100ms에서 0. Claude 테스트 + 사용자 PIE 확인(2026-11-19). 자료 `Server/PerfData/2026-11-19_CP1_after/`
- [완료] A5.0 연결 정리 (2026-11-19, D-220·D-221, T) — `Session::Disconnect`가 `shutdown` + `CancelIoEx`로 소켓 정리(감사 F4: 수정 전 서버가 끊은 뒤에도 송신 큐 19,906·핸들이 60초 남음 → 5초 안에 정리), 유휴 타임아웃 `IdleTimeoutSec` 60초 + UE 하트비트(`CS_PING` 5초), 세션 송신 큐 상한 `SendQueueLimit` 4000, `_currPlayer`·`_ownerRoom` `atomic`(F3·F9) + 코드 리뷰, F7·F10 null 검사, 지표 `conn(sessionObjs/handles idleKick/sendqKick)`. 연속 로그인+입장 500회 × 2·오류 입력 400회·chaos 강제 종료 10회 뒤 잔류·크래시 0, 200명 램프 3종 통과, 하트비트는 PIE 2창으로 확인(Claude). 스크립트 `Server/PerfData/2026-11-19_A5.0/`
- [완료] DG3a 바탕 (2026-11-20, D-215·D-222, T) — Room 정체 `RoomInfo`·Room 안의 전역 `mapName` 의존 제거, 전역 서비스 `WorldService`(접속자 명부·채널 자동 배정 500명·Room 생성을 서비스 잡으로 — IOCP 스레드의 `_createMutex` 맵 로딩 제거), Room 정원 제거(`ChannelCapacity`). 600명 로그인 → 채널 2 생성(1,100명 → 채널 3), 로그인·입장 반복 1,400회 + chaos 강제 종료 10회 뒤 명부·채널 인원 0, 중복 접속 회귀 통과, Room 구성을 맞춘 A/B 부하 매트릭스(10개 시나리오 × 2회 + 추가 4쌍)가 수정 전과 같음. 겉 동작 변화 없음(PIE 2창 로그인·입장 확인). 측정 `Server/PerfData/2026-11-19_DG3a/`
### 마일스톤 1 — 한 바퀴
- [완료] MS1 마감 (2026-11-19) — 사전 점검(원시 소켓 흐름 25·거래 중 사망 취소 23·봇 혼합 90초, `TESTING.md` MS1 (1/2)) + 2인 PIE 시연 통과(사용자, 장착·상점은 이전 확인으로 생략, MS1 (2/2)) → `main` 병합 + 태그 `ms1`
- [완료] L4 상점 NPC — 마을 NPC(`Npc` 마커 + `NpcTable.csv`, 서버 `TownNpc`·거리 시야), 상점 구매·판매(`ShopTable.csv`·`ItemTable.SellPrice`·`EconomyTable.ShopRangeCm`, `CS_SHOP_OPEN`/`BUY`/`SELL`·`SC_SHOP_OPEN`, `itemOp` 경로, 거래 중 전체 거부), 클라이언트 `UJMShopManager`·`WBP_Shop`·F 키, 상점·거래 창이 닫힐 때 함께 연 인벤토리도 닫음 (2026-11-19, D-201·D-202, Claude 테스트 + 사용자 PIE 확인 — `TESTING.md` 2026-11-19)
- [완료] L5 마을 시야 차단·포털 출입 — F 키 요청형 포털(`CS_PORTAL` 1034 → `Room::PlayerUsePortal` → `SC_TELEPORT` 2030, 목록 `SC_PORTAL_LIST` 2031, 도착지는 `ResolvePortalTarget` 한 곳, `WorldTable.PortalCooldownMs`), 마을 방벽 `SM_Rampart`(약 9m, 한 바퀴)·닫힌 문 `SM_ClosedGate`(VARCO 600포인트), `NavGenerator` 기준점 영역 유지, 봇 `--portal-interval`. 원시 소켓 14항목·닫힌 문 통과 불가·200명 램프 통과(2026-11-19, D-203·D-204, `TESTING.md`). 사용자 "우선 해결로"(2026-11-19)
- [완료] CB1 공격 중 이동 잠금·범위 표시 — 시전부터 휘두르기 끝(`UAnimNotify_SwingEnd` → `SkillTable.MoveLockMs`)까지 이동·몸 방향 잠금(서버 `Player::BeginMoveLock`, 여유 `ServerMoveLockSlackCm` 120cm), 판정 시점까지 판정 범위 임시 표시 (2026-11-18, D-199, T + 사용자 PIE "우선 확인")
- [완료] MN1 몬스터 스킨·크기·보스 — 하급 `Rampage` 0.7배·중급 `Rampage_Elemental` 1.1배·보스 `Rampage_Redneck` 1.4배, `MonsterTable` `Scale`·`BodyRadiusCm`·`Mesh`, 서버 판정에 몸 반경, 보스 스폰 `forest_boss` 1곳(합계 201마리), 클라이언트 `DT_MonsterTable` (2026-11-18, D-198, T + 사용자 PIE "우선 확인")
- [완료] L3 몬스터 스폰 배치 — 몬스터 행동 열(`AggroRangeCm`·`LeashRangeCm`·`ReturnMode`, 상태 `RETURN`, `SC_CHANGE_HP`), 스폰 테이블 `SpawnTable.csv`(마커는 위치 + `zoneName`), 안전 구역 `SafeZone` 마커(양방향 차단, 마을 반경 72m). 초원 하급 1001 × 5·숲 중급 1002 × 3 = 200마리. 사용자 PIE: 몬스터 수·선공 체감은 "우선 이대로", 하급은 HP 회복 없음·중급은 홈 복귀 시 HP 회복, 몬스터가 마을에 들어오지 않음 (2026-11-18, D-193~D-197, T + 사용자 PIE)
- [완료] L2d 마을 — 직접 들어가는 건물 없이 VARCO 소품 9종(목책·문틀·가판대·깃발·모닥불·상자통·차양·수레·천막)을 104개 배치(목책 58·문 4·깃발 12·가판대 8·차양 2·천막 3·수레 4·상자통 12·모닥불 1, 정거장 문·깃발 포함), VARCO 2,950포인트(D-183·D-184). 보이는 메시는 프로필 `NoCollision`, 충돌은 숨긴 도형 116개. 재검증(같은 날 저녁): `check_dress` 위반 0, 뜬 소품·겹침 점검, 서버 없는 PIE 걷기 19건(문 4곳 통과, 목책·가판대·좌판·천막·수레·모닥불 막힘), 서버 내비메시 360° 질의(문 3곳만 열림) — 윗면 41cm인 상자 더미를 밟고 지나가는 것을 찾아 소품 충돌 윗면을 1m 이상으로(D-189, 17개) 고치고 다시 내보냄(내비메시 정점 7,553, 걷는 넓이 204,304㎡, 섬 92개 끔). 캡처 `Saved/World/continent01_l2d_v2_*.png`, 사용자 지시로 검증·수정 뒤 완료 처리 (2026-11-18, T)
- [완료] L2e 서버 연결 — 504m `Continent01` 다시 내보내기 → 내비메시(정점 7,539 / 65,534, 걷는 넓이 204,312㎡, 섬 91개 끔), `ServerConfig.ini` `MapName=Continent01`, 클라이언트는 서버가 로그인 응답 `map_name`으로 알려 준 레벨을 엶(D-185), 레벨 GameMode를 `BP_GameMode`로. 이동 검증 보완 `NavmeshManager::CanMove`(장애물에 붙어 돌 때 보정 3~7회 → 0회, D-186), 바위 충돌 기둥 높이 수정(걸어 넘던 18개 → 0, D-187), 검증 도구 `NavGenerator --query`, 개발용 자동 로그인 `Saved/TestLogin.txt`(D-188). 확인: 마커 57개 중 56개 걷는 영역 위, 경로 185건(130m 쌍 130건·대각선 500m 포함) 도달, 원시 소켓으로 문·둔덕·능선·목책·바위·나무 경계가 UE와 일치(정직한 궤적 보정 0, 통과 시도 거부), 4명 사냥·사망·부활·줍기, 오류 입력, 200명 봇 램프(핑 p99 14ms), PIE에서 새 맵 진입·몬스터 높이(내비메시 +15cm 치우침은 화면에 안 보임) (2026-11-18, D-185~D-188, T)
- [완료] L2f 마감 — 조명(정의 `lighting` → `world_step lighting`, 해·스카이라이트·안개·후처리 노출 고정), 클라이언트 성능 측정(PIE, 마을 20명 58.4~64.2fps·초원·숲 66~73fps, 60명 35fps·100명 25fps 참고, 병목은 게임 스레드), 팩 텍스처 98장 원본 2K 축소(2,575MB → 570MB) 뒤 168개를 `Content/World/Dep/<팩>/`으로 Move(602MB, `ParagonSample` 맵은 다시 저장하지 않고 리디렉터 유지), 옛 팩 경로 참조 0·LogLinker 오류 0·`check_dress` 위반 0. 도구 `tex_reduce`·`refs_move fixup`·`refs_resave`·`pie_exec`·`pie_view`. 성능은 합격선 경계라 PIE 한계로 통과 처리 (2026-11-18, D-190·D-191·D-192, T + 사용자 PIE)
- [완료] L2c 지면 재질·자연물 — 지면 = 맵 단위 레이어 7개(가중치는 정의 `ground`에서 계산, C++ `CreateLandscapeLayered`) + 지형 재질 `M_Ground_Continent01` + Landscape Grass Type 8종(꽃·덤불·고사리는 무리 지어 남), 길은 재질만. 자연물 = 나무 218·사냥터 바위 35·던전 입구 바위 고리 16 + 절벽·서쪽 잔돌 87(정의 `dress`) — 보이는 메시는 충돌 없음, 충돌은 숨긴 도형 `NA_*_Col`(나무 = 줄기 원기둥, 바위 = 메시에 맞춘 타원 기둥). `check_dress` 위반 0, 서버 없는 PIE 걷기(길 148m 직진, 나무·바위 막힘, 던전 입구 통로) 통과, 다시 불러와 유지 확인. 캡처 `Saved/World/continent01_l2c_b_*.png`. 완료 처리 근거: 사용자가 지면 방향을 "권장대로"로 확정했고 "자체 확인 뒤 최선이면 다음 작업 진행"을 지시 — 캡처를 직접 보고 승인한 것은 아님(바꿀 곳이 있으면 정의 수치로 고침) (2026-11-18, D-181·D-182, T)
- [완료] L2b 블록아웃 — `Continent01`을 한 변 504m(505 × 505 정점, 간격 100cm)로 다시 만듦: 아래 가운데 큰 마을(벽 반경 72m, 문 셋) + 맵 넷(서쪽·동쪽·북쪽 초원, 북쪽 숲) + 좌상단 던전 입구 + 우상단 정거장, `BO_*` 액터 620개, `ALevelMarker` 57개(PlayerStart 1, MonsterSpawn 48 × 반경 12m·최대 5 — 스폰 원이 맵 경계를 넘지 않음, PortalTrigger 8). 걷는 구역 최대 경사 11.5°. 구도 사용자 승인. 걷기 자동 확인은 300m 때 같은 도구로 통과했고(마을 → 북쪽 120m) 504m에서는 생략(사용자 결정 — 경사 통계와 사용자 PIE로 갈음). 300m 블록아웃(2026-11-17)과 Room 수용 인원 측정은 D-176·D-177 (2026-11-18, D-178~D-180)
- [완료] L2a 지형 도구·새 레벨 — C++ `ULandscapeBuildLibrary`(`ALandscapeProxy::Import`로 높이 배열 → Landscape, `JMEditorTools`에 `Landscape` 모듈), `jm_kit.world`(지형 정의 `world_field01.json` → `.r16`, 경사 통계), `jm_mcp` `WorldTools`, 새 레벨 `/Game/Maps/Field01`(이후 `Continent01`으로 이름 변경, D-175)에 505 × 505 정점·간격 60cm(한 변 302.4m)·컴포넌트 64개 지형 + 기본 조명. 걷는 구역 최대 경사 11.1°, 30°~60° 구간 3.13%(능선 이음부). 저장 후 다시 열어 같은 경계 확인 (2026-11-17, T)
- [완료] L1 맵 조사·제작 계획 — 에셋 조사(던전 = `Monolith/Ruins`, 필드 = `KiteDemo` 자연물 + `RockNordic`), 설계 [DESIGN_WORLD.md](DESIGN_WORLD.md)(필드 300m Landscape: 마을 + 사냥터 2곳 + 던전 입구, 파티별 인스턴스 던전), 파티·인스턴스 던전은 경매장과 함께 2-0b, 사용자 승인(D-167~D-172) (2026-11-17, D)
- [완료] P0 유령 플레이어 수정 — 수신 묶음 처리 중 끊기면 남은 패킷 버림, 입장 잡에서 세션 연결 확인, 중복 `SC_ADD_OBJECT` 제거 (2026-11-16, T)
- [완료] A2.3a HUD 정리 — 이름·레벨(`ObjectInfo.name`·`level`), 빈 EXP 바, 액티브 칸 5개(빈 칸/스킬/아이템 구조, 숫자키 1~5) (2026-11-16, D·T)
- [완료] A2.4 플레이어 사망·부활 — 요청형 부활(`CS_REVIVE`/`SC_REVIVE`, `WorldTable` `ReviveDelaySec`·`ReviveHpPercent`), 사망 중 이동·공격 차단, 부활 창 `WBP_Revive`(MCP로 제작) (2026-11-16, D-149·T)
- [완료] A3.1 아이템·거래 설계 문서 `DESIGN_ITEMS_TRADE.md` — 아이템 인스턴스(`Player_Item`)·인벤토리·드랍·소비 아이템·중복 접속·1:1 거래·경매(수령함)·패킷 번호, 사용자 승인 (2026-11-16, D-152~D-159)
- [완료] A3.2 데이터 테이블 — `DropTable.csv`(12행)·`EconomyTable.csv` + 로더(`GetDrops`·`RollDrops`·`GetEconomy`), `ItemTable` 열 5개와 HP 물약 8001(임시 아이콘), 시험용 `--roll-drops <kills>`, UE `FItemTableRow`·`EItemUseEffect`·`DT_ItemTable` 재임포트, `item_table.export`가 `Slot` `None` 행 건너뜀 (2026-11-16, T)
- [완료] A6.1 인벤토리 UI + MC4.4 장착·해제 + 인벤토리 칸 위치 — 한 창 `WBP_Inventory`(I 키, 장착 7칸 + 칸 격자 + 골드, 우클릭 장착·해제, 끌어다 놓기), `UItemSlotWidget`·`UInventoryWidget`, 칸 위치는 서버 저장(`Player_Item.BagSlot` 마이그레이션 0005, `CS_MOVE_ITEM`, 장착 교체는 옛 장비가 새 장비의 칸으로), 봇 `--slot-interval`. `WBP_Equipment`는 만들지 않음. 사용자 PIE 확인 완료 (2026-11-16, D-166·T)
- [완료] A3.3 인벤토리 — `Player_Item`(마이그레이션 0004, `Player_Equipped` 이전·삭제), 서버 `Inventory`·아이템 작업 공통 경로(`itemOp`: Room 검증 → DB 한 트랜잭션 → 성공 뒤 반영), 장착을 `item_db_id` 기준 + 보유·`RequiredLevel`·빈 칸 검사로 전환(장비 스냅숏 저장 폐지), 골드 증감 방식, 개발 지급 `CS_DEV_GIVE`(`[Debug] DevCommands`)·콘솔 `Give`, `SC_INVENTORY`·`SC_INVENTORY_UPDATE`·`SC_ITEM_RESULT`, 클라 `UJMInventoryManager`(빌드만, 화면 확인은 A6.1 때). 장착 지연 p99는 200명 램프에서 기준 50ms 초과(원인 = Room 잡 대기, 기록만 — 백로그) (2026-11-16, D-160~D-165·T)
- [완료] A6.3a 거래 UI — `UJMTradeManager`(거래 상태 사본·요청·안내), `UTradeWidget`/`WBP_Trade`(요청 화면 + 거래 화면), T 키 `IA_Trade` → `AJMMyPlayer::OnTradeInput`, 올리기 = 거래 중 인벤토리 우클릭·끌어다 놓기, 수량·골드 입력, `BP_GameMode.TradeWidgetClass`, 창 위젯 표시 `SelfHitTestInvisible`(`UJMUIManager`) (2026-11-17, 사용자 PIE 확인)
- [완료] A3.6 소비 아이템 사용 + 액티브 칸 — `CS_USE_ITEM`(1015)·`CS_SET_QUICKSLOT`(1016)·`SC_USE_ITEM`(2019), `SC_INVENTORY_UPDATE.quick_slots`, `Player_QuickSlot`(마이그레이션 0006), 서버 `Room::PlayerUseItem`/`PlayerSetQuickSlot`, 클라 액티브 칸 아이템 표시·수량·재사용, 숫자키 사용, 끌어다 놓아 올리기·우클릭 비우기, 인벤토리 우클릭 사용 (2026-11-17, D-154·T, 사용자 PIE 확인)
- [완료] A2.5 DB 저장 연결 — 스키마 버전 관리(`Schema_Version`·`migrate.ps1`·서버 시작 검사), SQL 한 파일(`DbQueries.h`), 로그인 때 DB 레벨·HP 반영, 진행 상황 저장(값이 달라졌을 때만, 주기 60초 + 퇴장) (2026-11-16 구현, 2026-11-17 사용자 PIE 확인, D-150·D-151·T)
- [완료] A4.1·A4.2 1:1 거래(서버) — 패킷 CS 1018~1023·SC 2020~2023, `TradeResult`·`TradePhase`, Room의 `TradeSession`(요청 → 수락 → 제시·잠금 → 양쪽 확정 → 한 트랜잭션 교환), 자동 취소(퇴장·거리·시간 초과·사망), 올린 행의 장착·버리기·사용 거부(`IN_TRADE`), `ItemOpKind::Trade`(`DbQueries::BuildItemTrade`), `Trade_Log`(마이그레이션 0007, `DB_SCHEMA_VERSION` 7), 지표 `trades`. 100회 반복에서 합계 보존·로그 행 수 일치. 사망 시 취소는 원시 소켓으로 확인하지 못함(MS1 시연 때 확인). 클라이언트 UI는 A6.3a (2026-11-17, T)
- [완료] A6.2 드랍 표시·줍기 입력·버리기 버튼 — `ADropItemActor`/`BP_DropItem`(임시 모양: 아이템 = 파란 상자, 골드 = 금색 원판), `UJMObjectManager::Drops`, F 키 `IA_Interact` → `CS_PICKUP_ITEM`, HUD 안내 `TxtInteract`, `WBP_Inventory` `BtnDrop` → `CS_DROP_ITEM` (2026-11-17, 사용자 PIE — "일단은 되는 것 같다")
- [완료] A3.5 줍기·버리기 — `CS_PICKUP_ITEM`(1013)·`CS_DROP_ITEM`(1014), 서버 `Room::PlayerPickupItem`/`PlayerDropItem`, `ItemOpKind::Pickup`·`Discard`(고정 쿼리 `ItemPickup`·`ItemDiscard`), 줍는 중 표시(`DropItem::picking`)로 경쟁 시 한 명만 획득, 버리면 발밑 80cm 안에 소유권 없는 드랍, 지표 `pickup(picked/discarded)`. 클라이언트 입력·표시는 A6.2 (2026-11-17, T)
- [완료] A3.4 사망 시 드랍 롤 — `ObjectInfo.item_count`(12), 서버 `DropItem`(`OBJECT_TYPE_ITEM`, `Room::_drops`·id 1,000,000,000~), `Monster::OnDead` → `Room::SpawnMonsterDrops`(막타 소유권 기록, 더미 봇·공격자 없음은 소유권 없음), 드랍 전용 AOI(`GameMap::_dropAoi` + `Player::dropView`, `UpdateDropView`), 소멸(`ExpireDrop`)·방당 상한, 지표 `drops(...)`, 클라는 ITEM 스폰 무시(표시는 A6.2). 소유권 거부·개방은 A3.5에서 확인 (2026-11-16, T)
- [완료] A2.7 중복 접속 차단 — `AuthLobby` 접속 목록(기존 접속 `SC_KICK` + 소켓 닫기 → 새 로그인은 이전 접속의 마지막 저장이 끝날 때까지 대기, `LOGIN_RESULT_BUSY`), `Room::NotifyClosedIfDone`, `[Network] LoginWaitTimeoutSec`·`LoginCloseForceSec`, 시험용 `[Debug] DbSaveDelayMs`, 클라이언트 `SC_KICK`·게임 중 끊김 → 로그인 화면(빌드만, PIE 확인은 A2.5 확인 때 함께) (2026-11-16, D-158·T)

### Phase W
작업 환경 개선(Claude Code), D-144·D-145·D-146.
- [완료] W0 개선 계획을 ROADMAP·DECISIONS에 등록 (2026-11-12)
- [완료] W1 프로토콜 재생성 방어 — `GanPackets.bat` 수정 + git pre-commit 훅 + Claude Stop 훅 (2026-11-12, 사용법은 `Common/Protocol/CLAUDE.md`)
- [완료] W2 판독 전용 `reader` 에이전트(`.claude/agents/reader.md`) (2026-11-12)
- [완료] W3 메모리 → 프로젝트 스킬 6개 이관, 함정 기록은 `UEClient/JM/CLAUDE.md`로 (2026-11-12 — 에디터를 닫는 `ue-build` 등 부수 효과가 있는 스킬은 첫 실제 사용 때 확인)
- [완료] W4 ROADMAP 정리(64KB → 35KB, 한글 상태 표기, 완료 이력 분리, `TODO.md` 통합) + 완료 기준 33개·문구 변경 검토 반영, 검증 게이트 문구 복원 (2026-11-12 정리, 2026-11-15 사용자 승인, D-146)
- [완료] W5 결정 로그 현행 요약 `DECISIONS_CURRENT.md` 신설 (2026-11-12, D-144)
- [완료] W6 "채택하지 않은 안" 12줄 + 요약에 빠졌던 D-074·D-089 추가 (2026-11-15, D-145)

### 트랙 A — A0. 서버 치명 오류 수정 + 최소 검증 하니스
- [완료] A0.1 `Session::Disconnect` null 체크 (2026-10-20, T)
- [완료] A0.2 `header.size` 상·하한 검증, 핸들러 배열 경계(서버·UE) (2026-10-20, T — UE는 컴파일만)
- [완료] A0.3 `JobQueue` 깨우기 누락·송신 큐 잔류·Timer busy-spin 수정 (2026-10-20, T)
- [완료] A0.4 `dt` 클램프·`StatComponent` null 안전·`GameMap` 경계·가입 PlayerType 검증 (2026-10-20, T — 재확인은 백로그)
- [완료] A0.5 Room 입장 경쟁 조건 + 맵 리소스 로딩 공유 (2026-10-20, T)
- [완료] A0.6 최소 검증 하니스 `Server/LoadTest`·`Metrics`·`CS_PING`/`SC_PONG`·악성 패킷 스크립트 (2026-10-20, T)
- [완료] A0.7 QA 버그 수정 C1·C2·H1·H2 + 가입 시 영웅 선택 (2026-10-28, T)

### 트랙 A — A2′. 몬스터·전투
- [완료] A2.1 몬스터 사망 제거 + 리스폰, 클라 `SC_DEAD`/`SC_REMOVE_OBJECT` 반영 (2026-10-20, T)
- [완료] A2.2 전투 입력·스킬 a~g (2026-10-28, D·T, `DESIGN_COMBAT_SKILL.md`)
  - [완료] A2.2a 프로토콜 + 서버(`CS_ATTACK` 확장·SkillTable 확장·지면 장판·LoadTest hunt) (2026-10-20, T)
  - [완료] A2.2b 클라 카메라/입력(3인칭 마우스 회전, `Left Alt` 자유 커서, `DT_MovementTable`) (2026-10-21, D — 쿼터뷰 고정안 폐기)
  - [완료] A2.2c 클라 조준(크로스헤어 기준, 조준 모드·인디케이터) (2026-10-21, T)
  - [완료] A2.2d 전투 연출(상체 레이어 블렌드·방향 고정·장판 표시) (2026-10-21, D — 이동 속도 Blend Weight는 하지 않기로)
  - [완료] A2.2e 전사 스킬 모션·이펙트(`Montage`·`Fx` 열, `Skill Hit` 노티파이 → `ExportSkillTiming.bat`) (2026-10-28, T)
  - [완료] A2.2f 전투 HUD(HP 바, 스킬 슬롯 쿨타임, `SC_ATTACK.cooldown_ms`) (2026-10-28, T)
  - [완료] A2.2g 행동 잠금·공격 속도 구조(`AnimMs`, 서버 공용 행동 잠금) (2026-10-28, D·T)
- [완료] A2.6 미사용 패킷 정리(C-1에서 삭제, 채팅은 C-4에서 구현) (2026-10-30)

### 트랙 A — R. 저장소 정리
- [완료] C-1 안 쓰는 코드·패킷 삭제 (2026-10-28, T)
- [완료] C-2 DB 정리(미사용 테이블·열 삭제, 백업 `GameServer_2026-10-28_preC2.bak`) (2026-10-29, T)
- [완료] C-3 미사용 에셋 삭제 + PIE 회귀 (2026-10-30, T)
- [완료] U1 시스템 메시지 창 `WBP_SystemMessage` + 방 입장 대기·에셋 미리 로드 (2026-10-30, D)
- [완료] C-4 채팅 복구 (2026-10-30, D·T)
- [완료] C-5 소스 폴더 구조화 + ServerCore 정적 라이브러리 분리 (2026-10-30, D)
- [완료] C-6 BotEngine 분리 + DummyClient 재작성(LoadTest 시각화) (2026-10-30, D·T)
- [완료] C-7 에디터 MCP 도구 결정 — Epic 공식 MCP, uemcp 폐기(U5·U6) (2026-11-05, D)
  - 참고(2026-11-03 조사, 채택 안 함): 대안 ChiR24/Unreal_mcp(EngineWire) ★1,003·기여자 27·v0.6.0·MIT — 에디터 안 C++ 실행·0.x 호환 깨짐이 위험. chongdashu 등 나머지는 관리 중단·클라우드·1인 개발

### 트랙 A — S. 서버 권위 이동
- [완료] S1 서버 권위 이동(S1a 서버 검증·보정, S1b 클라 보정 적용·외삽 상한, 내비메시 재생성) (2026-10-31, D·T, `DESIGN_CONTROL_CAMERA.md` — 한계: 봇 길 찾기 없음, z는 클라 값)

### 트랙 A — A1. 관측성·설정
- [완료] A1.1 설정 파일 외부화 `Server/Server/ServerConfig.ini` 계층형 설정 (2026-10-31, D·T)
- [완료] A1.2 비동기 로거 ServerCore `Utils/Logger`, 소스 UTF-8 통일 (2026-10-31, D·T)
- [완료] A1.3 AOI 재설계와 병목 탐색 (2026-10-31, D·T)
  - [완료] A1.3a 측정 도구 + 현재 격자 기준선 (2026-10-31, T)
  - [완료] A1.3b 시야 반경 R 50m·H 5m 결정 + 시야 감사 (2026-10-31, T)
  - [완료] A1.3c 큰 셀 + 쿼드트리 AOI(`AoiIndex`) (2026-10-31, T)
  - [완료] A1.3d 분석·보고 → P1~P4 (2026-10-31, T)
- [완료] A1.4 서버 CSV 로더로 `ServerData.h` 하드코딩 대체(= M2 서버 CSV 로더) (2026-10-20, T)

### 트랙 B — Phase M0~M4 (기존 Test 병합)
- [완료] M0 서버 자리(Seam) → 서버 권위 방침 기록(`DESIGN_COMBAT_SKILL.md`)
- [완료] M0 Test의 작업 절차·문서 구조·데이터 규약 이식
- [완료] M0 원본 에셋 팩 재다운로드(사용자, `ExternalAssets.md`)
- [완료] M0 `MovementTable` UE DataTable 구조 설계 (A2.2b에서)
- [완료] M0.5-0 `.gitignore`에 `Content/Paragon*/`·`StarterContent/`, 추적 중이던 437개 인덱스에서 제거 (2026-10-21)
- [완료] M0.5-1 클라 네트워크 안정화 (2026-10-27 — 끊김 화면 처리는 백로그)
- [완료] M0.5-2 `JMPlayer.cpp` 몽타주 로드 버그·조기 return 수정 (2026-10-21)
- [완료] M0.5-3 명명/배치 정리, CP949 주석 UTF-8 변환, `[CoreRedirects]` (2026-10-21)
- [완료] M0.5-4 Content 정리(깨진 참조·잔재 에셋·레거시 입력) (2026-10-21)
- [완료] M0.5-5 레이어 분리(송신 파사드·핸들러 보일러플레이트·UIManager 일원화) (2026-10-27)
- [완료] M1-1 기본 무기 본 스케일 0 숨김 검증 (현재는 사용 안 함)
- [폐기] M1-2 무기 분리 (활·방패 분리가 막힘)
- [폐기] M1-3 교차 리타게팅 (같은 이유)
- [완료] M1 캐릭터 베이스 결정: Paragon 영웅 + 고유 무기 (2026-10-17, D — 이후 MC로 대체)
- [완료] M2 Row 구조체 + `UDataManager`, `MovementTable` 임포트 (A2.2b에서)
- [완료] M2 서버 CSV 로더 → A1.4와 같음
- [폐기] M2 `UJMAssetDataManager` Mock DB 교체 여부 (클래스가 이미 삭제됨, 2026-10-30)
- [폐기] M3 HeroTable (모듈러 전환으로 대체 — Phase MC, 2026-11-04)
- [완료] M3 영웅별 AnimBP 연결 (A2.2d·A2.2e에서)
- [폐기] M3 WeaponItemTable + 무기 머티리얼 교체 + 장착 패킷 (모듈러 전환으로 대체 — MC3.1·MC3.2, 2026-11-04)
- [완료] M3 모듈러 코드/에셋 삭제 (남은 일은 M0.5-4·C-1에서)
- [완료] M4 SkillTable + 스킬 시전 패킷 (A2.2a~g에서)
- [완료] M4 AnimNotify는 연출 타이밍만, 판정은 서버 (A2.2e에서)
- [완료] M3 Paragon 에셋 최종 Move 2단계: Greystone·Sparrow FX 의존 243개 + Rampage FX 의존 272개를 `Content/FX/Dep/<팩>/`로 Move, `ParagonGreystone`·`ParagonSparrow`·옛 `Character/Greystone`·`Character/Sparrow` 삭제 (2026-11-12, D — 화살은 `/Game/Equipment/Common/SM_Arrow`로 복제)
- [폐기] M3 Paragon 에셋 최종 Move 1단계(Rampage·`Characters/Global`) (2026-11-24, D-290 — Fab 에셋을 새로 커밋하지 않는 D-227과 부딪침, 몬스터 외형은 NPC1에서 바뀔 수 있음. Rampage는 `ParagonRampage` 팩 경로(git 제외) 참조 유지, 설치는 `ExternalAssets.md`)

### 트랙 B — Phase MC
- [완료] MC0.1 결정 기록 + 프로토타입 인수인계서 (2026-11-04, D)
- [완료] MC0.2 `DESIGN_ART_CONCEPT.md` (2026-11-04)
- [완료] MC0.3 설계 문서 4개 개정 (2026-11-04)
- [완료] MC1.1 매니퀸 60개를 `Content/Character/Mannequin/`으로 이식 (2026-11-04, `ExternalAssets.md`)
- [완료] MC1.2 기준 캐릭터 = 키트 조립 그대로(`jm_kit.preview` + `kit_profiles.json`) (2026-11-04, D·T)
- [완료] MC1.3 뼈대 검사 도구 `jm_kit.skeleton_check` (2026-11-04, T)
- [완료] MC2.1 의상 맞춤 도구 재작성 `jm_kit.garment` (2026-11-04, T)
- [완료] MC2.2 천 세트 7개(VARCO 2,300포인트) (2026-11-05, D·T)
- [완료] MC2.3 판금 세트 7개(투구 = 눈높이 이미지 → 3만 폴리 → UE 축소 LOD, VARCO 누적 3,250포인트) (2026-11-06, T)
- [완료] MC2.4 아이콘 14개 `T_Icon_<Item>`(`jm_kit.icon`) (2026-11-07, T)
- [완료] U1~U4 UE 5.8 엔진 전환·회귀 (2026-11-05, T)
- [완료] U5 Epic 공식 MCP 전환·시험(= C-7), `jm_mcp` 툴셋 (2026-11-05, T)
- [완료] U6 uemcp 삭제 (2026-11-05)
- [완료] U7 브랜치 병합·새 출발(`a4a748a`), 워크트리 제거 (2026-11-05)
- [완료] MC3.1 `ItemTable` + SkillTable 무기 ID 재번호 + StatTable MALE/FEMALE + `MonsterTable.SkillId` (2026-11-07, D·T)
- [완료] MC3.1b `PlayerStatTable`·몬스터 ID 1001·피해 공식 (2026-11-07, D·T)
- [완료] MC3.2 `CS_/SC_CHANGE_EQUIP` + 서버 검증·스왑 잠금 + 콘솔 `Equip` (2026-11-07, D·T)
- [완료] MC3.3 `Player_Equipped` 저장·기본 장비·마이그레이션 (2026-11-07, D·T)
- [완료] MC4.1 `UEquipmentComponent`·`ULeaderPoseAppearance`·`BodyTable`·`ABP_PlayerBase` (2026-11-07, D·T)
- [완료] MC4.1b 원격 이동 방향 전환 튐(`MoveSendTurnDeg` 30 + `RemoteCatchUpSpeedMul` 1.3) (2026-11-07, D·T — 남은 다듬기는 P2·P3)
- [완료] MC4.2a 구조 + 맨손 + 사망(`ALI_Weapon`·`WeaponTypeTable`) (2026-11-08, D·T — `ExportSkillTiming` 확인은 백로그)
- [완료] MC4.2b Mixamo 시범 리타깃 + 일괄 리타깃 도구 (2026-11-09, D·T, `ExternalAssets.md`)
- [완료] MC4.2c 한손검(`OneHandSword`) + 공용 피격, 스킬 2002 도약 내려찍기 (2026-11-09, D·T, `ExternalAssets.md`)
- [완료] MC4.2d-1 스킬 조준 동기화(`CS_/SC_SKILL_AIM`) (2026-11-09, T)
- [완료] MC4.5 FX 라이브러리 1~5단계: Paragon 파티클 193개 → 채택 51개 손질(`UFxEditLibrary`·`jm_kit.fx_fix`) (2026-11-12, `FX_CATALOG.md`)

### 수동 작업 기록 (에디터, 요약)
절차는 대화창으로 안내하고 여기에는 결과만 남깁니다.
- [완료] Greystone·Sparrow 몽타주 Duplicate·AnimBP Rename (2026-10-19) — 옛 폴더는 2026-11-12 삭제
- [완료] Rampage: `BP_Npc` → `Character/Rampage/` 몽타주·`ABP_Rampage`, SkillTable 301 `Montage` = `AM_Rampage_Attack` (2026-10-30 확인)
- [완료] 장판 이펙트 `P_Sparrow_RainofArrows`·A2.2e-1a·A2.2e-1b·전사 판정 조정(2026-10-27~28), A2.2f·A2.2g·A0.7 위젯·DT 작업(2026-10-28), M0.5-4 Content 정리(2026-10-21), U1 `WBP_SystemMessage`(2026-10-30)
- [완료] MC1.1 매니퀸 Move (2026-11-04), MC2.1b Fab 키트 `Content/CoreC`(git 제외) 설치 — 몸 부위·`MI_Skin_*`은 삭제 (2026-11-04)
- [폐기] MC1.3 `jm_modular.body_parts` 몸 부위 12개·`L_BodyTest` (2026-11-04 결과물 삭제)
- [폐기] MC2.1 프로토타입 FBX 5개 임포트·`Dev/MC/ProtoFit`·`Dev/MC/Fit` (2026-11-04 결과물 삭제)
- [완료] MC4.1 `ABP_PlayerBase` 상태·전이 5개는 사용자가 직접 연결 — 공식 MCP가 중첩 그래프에 노드를 못 만듦 (2026-11-07)
- [완료] MC4.2a·MC4.2b·MC4.2c·MC4.2d-2·MC4.2e 에셋 생성·리타깃·DT 재임포트 (2026-11-08~10, 도구로 처리 — `AnimBuilderTools`·`RetargetTools`)

### VARCO 흐름 노드 (JH_MMO 플로)
투구 정면 컨셉 `531e1ef7…`, 3/4 시점 편집 `c1511cae…`, 3차 3D `8456f6d4…`(실패), 초록 배경 `aa21a66f…`, 4차 3D `4e325e94…`(실패), 사슬 뺀 눈높이 `a0bb8331…`, **5차 3D `ad0e9513…`(채택, 출력 0)**. 판금 상의 컨셉 `cb90b725…`가 세트 스타일 참고.
