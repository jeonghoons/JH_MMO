# CLAUDE.md

공통 규칙은 아래에서 불러오는 [AGENTS.md](AGENTS.md)에 있고, 여기에는 Claude 전용만 둡니다.

@AGENTS.md

## Claude 전용 규칙

1. `Content/` 애셋 작업은 Claude가 에디터 MCP로 직접 처리하는 것이 기본입니다(방법은 [UEClient/JM/CLAUDE.md](UEClient/JM/CLAUDE.md) "에디터 MCP").
   - 직접 처리할 수 없는 것만 사용자에게 맡기고, 에디터에서 그대로 따라 할 수 있게 모든 단계를 대화창으로 안내합니다.
   - 에셋을 고치거나 PIE를 띄우는 동안은 `ue-editor` 잠금을 잡습니다.
2. PIE 확인 전에 서버가 필요한지 먼저 판단합니다. 애니메이션·외형·이펙트는 서버 없이 TestLevel + `BP_TestPlayer`로 확인합니다. Test 계정으로 서버 PIE를 하면 `test-accounts` 잠금을 잡습니다.
3. 빌드·서버 실행·패킷 생성·내비메시·맵 제작·부하 시험·Codex 호출은 프로젝트 스킬(`.claude/skills/`)을 따릅니다. 서브에이전트를 만들 때는 `model`을 직접 지정합니다.
4. 시험 계정을 쓰는 스크립트를 돌릴 때는 `JH_LOCK_OWNER="Claude <작업 이름>"`을 붙입니다.
