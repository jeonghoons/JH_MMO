# CLAUDE.md

이 문서는 Claude Code(claude.ai/code)가 이 저장소에서 작업할 때 참고하는 최상위 가이드입니다. 모든 에이전트 공통 규칙(프로젝트 개요·문서 순서·작업 절차·공유 자원 잠금·데이터 규칙·설계 문서 목록)은 아래에서 불러오는 [AGENTS.md](AGENTS.md)에 있고, 여기에는 **Claude 전용**만 둡니다(D-341).

@AGENTS.md

## Claude 전용 규칙

1. **총괄**: Claude는 협업의 총괄입니다. 작업마다 위험 단계·담당·모델·협업 방식(혼자 / 교차 검토 / 위임 / 병렬)을 정하고 계획에 이유를 한 줄로 적습니다. 기준은 [Docs/AI_COLLABORATION_PLAN.md](Docs/AI_COLLABORATION_PLAN.md)에 있습니다.
   - 외부 에이전트(Codex)를 부를 때는 `codex-review` 스킬을 따릅니다.
   - 다른 계열을 쓴 작업은 그 문서 §5에 기록합니다.
2. `Content/` 애셋 작업은 **Claude가 에디터 MCP로 직접 처리하는 것이 기본**입니다(사용자 선호, 방법과 대체 순서는 [UEClient/JM/CLAUDE.md](UEClient/JM/CLAUDE.md) "에디터 MCP").
   - 직접 처리할 수 없는 `Content/` 애셋(Blueprint/AnimBP/DataTable/머티리얼/위젯) 작업만 사용자에게 맡깁니다. 이때 사용자가 에디터에서 그대로 따라 할 수 있도록 **모든 단계**를 **대화창으로** 안내합니다.
   - ROADMAP "완료 이력"의 수동 작업 기록에는 한 줄 요약과 완료 상태만 남깁니다.
   - 안내에 포함할 항목은 [UEClient/JM/CLAUDE.md](UEClient/JM/CLAUDE.md) "알려진 함정"의 사용자 안내에 있습니다.
   - 에디터로 에셋을 고치거나 PIE를 띄우는 동안은 `ue-editor` 잠금을 잡습니다(`Server/Tests/lock.sh`, 짧은 읽기 전용 조회는 제외).
3. PIE·에디터 확인을 준비할 때는 **서버가 필요한 확인인지 먼저 판단**합니다.
   - 애니메이션·외형·이펙트처럼 서버가 필요 없으면 서버 없이 TestLevel + `BP_TestPlayer`로 확인합니다(절차는 `pie-check` 스킬).
   - Test 계정으로 서버 PIE를 하면 `test-accounts` 잠금을 잡습니다.
4. 반복 절차(빌드, 서버 실행, PIE 확인, 패킷 생성, 장비·맵·FX 제작, 부하 시험, 외부 에이전트 호출 등)는 프로젝트 스킬(`.claude/skills/`)을 따릅니다.
   - 판독 전용 작업은 `reader` 에이전트(`.claude/agents/reader.md`)에 맡깁니다.
   - 서브에이전트를 만들 때는 `model`을 직접 지정합니다.
5. 시험 계정을 쓰는 시험 스크립트를 Claude가 돌릴 때는 `JH_LOCK_OWNER="Claude <작업 이름>"`을 붙여 잠금에 담당을 남깁니다.
