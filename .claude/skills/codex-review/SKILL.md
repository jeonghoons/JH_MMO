---
name: codex-review
description: 외부 에이전트(Codex CLI)에게 교차 검토·설계 검토·조사·범위가 뚜렷한 구현을 맡길 때 사용. 사용량 읽기, 읽기 전용 호출, resume로 이어 묻기(반박·재판정), worktree 쓰기 위임, 끝난 뒤 확인과 TESTING 기록까지.
---

# Codex 호출 (D-341)

맡길지 말지, 어떤 모델로 할지는 [AGENTS.md](../../../AGENTS.md) "협업 방식"(모델 배정·위험 단계)으로 정합니다. 이 스킬은 **정한 뒤의 절차**입니다. 공통 규칙은 Codex가 루트 `AGENTS.md`를 스스로 읽으므로 요청문에 다시 적지 않습니다.

## 0. 사용량 확인

```bash
f=$(ls -t ~/.codex/sessions/*/*/*/rollout-*.jsonl | head -1)
grep -o '"rate_limits":{[^}]*}[^}]*}' "$f" | tail -1
```

- `primary.used_percent`는 사용률, `window_minutes`는 기간(10080 = 주간), `resets_at`은 유닉스 초입니다.
- 마지막 호출 시점의 값이라, 사용자가 앱에서 따로 쓴 양은 빠져 있습니다.
- 사용률이 기간 중 이미 지난 비율보다 높으면, 꼭 필요한 검토에만 씁니다.

## 1. 요청문 (표준 입력)

작업 폴더 `Server/Saved/Collab/<작업 이름>/`(git 밖, 없으면 만듦)에 `r1-request.md`로 저장한 뒤 넘깁니다. 넣을 것은 다음과 같습니다.
- **대상 판**
  - 커밋됐으면 기준·변경 SHA(`git diff A..B`)
  - 커밋 전이면 기준 SHA + `git diff`(+ `--cached`)와 새 파일 경로
  - 판 이름(`<작업>-r1`)을 붙이고, 시험 결과에도 같은 이름을 씁니다.
- **볼 범위**
  - 검토할 파일·경로와 위험 지점. 예: "돌진 중 대상 사망", "패킷 필드 호환"
  - 먼저 읽을 하위 문서. 예: `Server/CLAUDE.md`, 설계 문서의 해당 절
  - **바뀐 경로가 속한 폴더의 지침 파일은 반드시 이름으로 적습니다**(`Server/` → `Server/CLAUDE.md`, `UEClient/JM/` → `UEClient/JM/CLAUDE.md`, `Common/Protocol/` → `Common/Protocol/CLAUDE.md`). Codex가 스스로 읽는 것은 루트 `AGENTS.md`뿐이라, 적지 않으면 읽는다는 보장이 없습니다(2026-12-16 확인 — 지난 서버 검토는 스스로 읽었지만 요청문에는 없었음).
  - 답변 첫머리에 **실제로 읽은 지침·설계 문서 목록**을 쓰게 합니다.
- **이미 한 검증**: 빌드·시험 결과와 결과 폴더. Codex가 다시 돌리지 않게 합니다.
- **금지·답변 요구**
  - 한 줄이면 됩니다: "파일 수정·서버 실행·DB 접근 금지, `AGENTS.md`의 검토 답변 형식으로."
  - 쓰기 위임이면 고칠 파일 목록으로 바꿉니다(§4).

## 2. 읽기 전용 호출

```bash
D=Server/Saved/Collab/<작업>
snap() { git status --porcelain; { git diff; git diff --cached; git ls-files -o --exclude-standard -z | xargs -0 -r sha1sum; } | sha1sum; }
snap > $D/r1-status-before.txt
codex exec --sandbox read-only -c 'approval_policy="never"' -m gpt-6.2-astra -c 'model_reasoning_effort="high"' \
  -o $D/r1-result.md - < $D/r1-request.md > $D/r1-log.txt 2>&1
snap | diff $D/r1-status-before.txt - && echo "작업 트리 변경 없음"   # 이미 바뀐 파일·스테이징·미추적 파일 내용까지 해시로 비교
# 지침을 실제로 읽었는지 세션 기록으로 확인(답변의 "읽은 목록"만 믿지 않음) — 0이면 같은 세션에 읽고 재판정하라고 이어 묻기(§3)
sid=$(grep -m1 -o 'session id: [0-9a-f-]*' $D/r1-log.txt | cut -d' ' -f3)
grep -E '"type":"(function_call|local_shell_call|custom_tool_call)"' ~/.codex/sessions/*/*/*/rollout-*$sid.jsonl | grep -cE 'Server[/\\]+CLAUDE\.md'   # 폴더에 맞게 바꿈
```

- 일반 작업은 `-m gpt-6.2-sol -c 'model_reasoning_effort="medium"'`으로 부릅니다. 모델을 빼면 Sol(추론 none)으로 돕니다.
- 이미지는 `-i <파일>`로 붙입니다.
- 결과 파일은 UTF-8로 읽습니다. 몇 분 걸리므로 `run_in_background`로 띄웁니다.
- 세션 id는 `r1-log.txt`의 `session id:` 줄에 있습니다. 없으면 방금 만든 `~/.codex/sessions/.../rollout-*.jsonl` 이름 끝에 있습니다.
- 읽기 전용 샌드박스에서 일부 명령이 `CreateProcessWithLogonW failed: 5`로 실패할 수 있습니다. 결과에 "실행하지 못한 확인"이 있으면 Claude가 보완합니다.

## 3. 지적 처리 — 이어 묻기

1. 지적마다 **수용 / 반박 / 보류**와 근거를 정합니다. 직접 코드·시험으로 확인한 뒤에 정합니다.
2. 반박·보류가 있거나 고친 뒤 재확인이 필요하면, **같은 세션에 이어서** 보냅니다. 맥락을 다시 주지 않아도 됩니다.
   ```bash
   codex exec resume <세션 id> -m gpt-6.2-astra -c 'model_reasoning_effort="high"' -o $D/r2-result.md - < $D/r2-request.md
   ```
   - **`resume`에도 `-m`과 추론 설정을 꼭 넘깁니다.** 빼면 세션 모델이 아니라 설정 기본 모델로 이어 갑니다(2026-12-14 `gpt-6.3-astra`로 넘어가 "ChatGPT 계정에서 지원하지 않음" 오류로 rc=1, 결과 파일 없음). 결과 파일이 비었으면 로그의 `ERROR:` 줄부터 봅니다.
   - `r2-request.md`에는 "지적 N 반박: 근거 …", "지적 M 수정함: diff …" → "재판정해 달라"를 적습니다.
   - 고친 변경분은 새 판(`r2`)으로 구분합니다.
3. 그래도 의견이 갈리면 쟁점을 확인할 작은 시험을 정합니다. 남은 위험의 수용은 사용자에게 묻습니다.
4. 사용자 보고에는 반박·보류한 지적의 요지와 Claude의 근거를 함께 적습니다.

## 4. 쓰기 위임 (구현·작성)

같은 파일을 두 담당이 동시에 고치지 않도록, **별도 worktree**에서 쓰게 합니다.

```bash
git worktree add ../JH_MMO-codex-<작업> HEAD
codex exec -C ../JH_MMO-codex-<작업> --sandbox workspace-write -c 'approval_policy="never"' -m gpt-6.2-sol \
  -o $D/w1-result.md - < $D/w1-request.md
W=../JH_MMO-codex-<작업>
git -C $W status --porcelain                      # 목록 밖 변경이 있으면 반영하지 않고 Codex에게 되묻기
git -C $W add -- <고칠 파일 목록> && git -C $W diff --cached --stat   # 승인한 경로만(새 파일 포함)
```

- 요청문에 고칠 파일 목록을 적고, 목록 밖 수정·커밋·빌드·서버 실행을 금지합니다.
- Claude가 diff를 검토하고, 메인 트리에 패치로 적용합니다: `git -C $W diff --cached --binary > $D/w1.patch && git apply $D/w1.patch`(새 파일 포함). 그다음 빌드·시험을 실행합니다. 실행 담당은 Claude입니다.
- 끝나면 `git worktree remove --force $W`로 지웁니다(변경이 남아 있어 `--force`가 필요 — 패치를 적용한 뒤에만).
- 쓰기 모드를 처음 쓸 때는 작은 파일 하나로 동작을 먼저 확인합니다(2026-12-14 기준 미확인).

## 4b. 에디터 MCP로 PIE 맡기기 (D-356)

```bash
codex exec --sandbox read-only -c 'approval_policy="never"' -m gpt-6.2-astra -c 'model_reasoning_effort="high"' \
  -c 'mcp_servers.unreal.url="http://127.0.0.1:8000/mcp"' -c 'mcp_servers.unreal.default_tools_approval_mode="approve"' \
  -o $D/<장면>-result.md - < $D/<장면>-request.md > $D/<장면>-log.txt 2>&1
```

- 승인 모드를 빼면 MCP 호출이 모두 `MCP tool call requires approval, but approval policy is never`로 막힙니다(2026-12-16 연결 시험).
- Codex 설정 파일은 고치지 않고, 호출할 때 `-c`로만 붙입니다.
- 승인을 자동으로 하므로 에셋 수정도 기술적으로는 가능합니다. 요청문에 금지를 적고, 호출 앞뒤로 `snap`(§2)을 비교합니다.
- 준비는 Claude가 합니다: 잠금, 계정 조회, 서버 실행, `TestLogin.txt`, PIE 창 수. 끝나면 Claude가 정리합니다.
- Codex가 돌리는 동안 Claude는 unreal MCP를 부르지 않습니다.
- 캡처는 에디터가 `Saved/Screenshots/`에 쓰므로, 읽기 전용 샌드박스에서도 Codex가 읽을 수 있습니다.
- 장면 하나 = 세션 하나입니다. 한 장면에 MCP 호출이 수천 번 나오고 1~2시간 걸리므로(2026-12-16 장면 D 6,854회) `timeout`을 넉넉히 줍니다(5400초).
- 요청문에 앞 장면의 도구 함정을 적어 넘깁니다. 2026-12-16에 나온 함정은 네 가지입니다.
  - `Shot showui`는 첫 창만 찍습니다.
  - `ApproachMonster` 뒤에는 `pp_aim`으로 조준을 맞춥니다. 카메라가 대상을 향하지 않으면 정지·사거리 안에서도 `target=0`이 나옵니다.
  - `pp_rec`은 두 창이 녹화기 하나를 함께 씁니다.
  - 같은 던전에 다시 들어간 뒤에는 `pp_rec`의 내 HP 글자가 멈춥니다.
- PIE 창 하나만 끊는 시험(접속 해제 등)은 Codex가 할 수 없습니다. Claude가 원시 소켓으로 돌리고, Codex에게는 기록 판정만 맡깁니다.

## 5. 기록

그 작업의 `Docs/TESTING.md` 행에 한 줄을 넣습니다(AGENTS.md "협업 방식" 검증).
- 실제 모델·추론 설정, 소요(외부 실행 / Claude 확인)
- 지적·채택: 수용·반박·보류·오탐
- 검증 근거, 재작업·사용자 중계

남길 내용만 문서로 옮기고, `Server/Saved/Collab/` 파일은 지워도 됩니다.
