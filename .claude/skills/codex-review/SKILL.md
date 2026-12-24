---
name: codex-review
description: Codex CLI에게 교차 검토·조사·범위가 뚜렷한 구현을 맡길 때 사용. 사용량 읽기, 읽기 전용 호출, resume, worktree 쓰기 위임, 에디터 MCP 연결과 Content 에셋 작업.
---

# Codex 호출

외부 에이전트가 지킬 규칙은 [AGENTS.md](../../../AGENTS.md)의 "git"과 "공유 실행 자원"에 있습니다.

- Codex는 루트 `AGENTS.md`만 스스로 읽으므로, 바뀐 경로가 속한 폴더의 `AGENTS.md`(`Server/`·`UEClient/JM/`·`Common/Protocol/`)는 요청문에 이름으로 적습니다.

## 사용량

Codex 사용량은 최신 rollout jsonl에서 `rate_limits`(`primary.used_percent`, `window_minutes`, `resets_at`)를 grep으로 읽습니다.

```bash
f=$(ls -t ~/.codex/sessions/*/*/*/rollout-*.jsonl | head -1)
grep -o '"rate_limits":{[^}]*}[^}]*}' "$f" | tail -1   # resets_at은 유닉스 초
```

## 읽기 전용 호출

1. 요청문은 git 밖 `Server/Saved/Collab/<작업>/r1-request.md`에 씁니다. 읽기 전용 요청문에는 대상 diff(기준·변경 SHA), 볼 파일과 위험 지점, 이미 한 빌드·시험 결과, '파일 수정·서버 실행·DB 접근 금지'를 넣습니다.
2. 호출 전후 작업 트리 스냅숏(`snap`)을 비교하고, `codex exec --sandbox read-only -c 'approval_policy="never"' -m gpt-6.3-astra -c 'model_reasoning_effort="high"' -o <결과 파일>`에 요청문을 넣습니다. 호출은 몇 분 걸리므로 `run_in_background`로 띄웁니다.

   ```bash
   D=Server/Saved/Collab/<작업>
   snap() { git status --porcelain; { git diff; git diff --cached; git ls-files -o --exclude-standard -z | xargs -0 -r sha1sum; } | sha1sum; }
   snap > $D/before.txt
   codex exec --sandbox read-only -c 'approval_policy="never"' -m gpt-6.3-astra -c 'model_reasoning_effort="high"' \
     -o $D/r1-result.md - < $D/r1-request.md > $D/r1-log.txt 2>&1
   snap | diff $D/before.txt - && echo "작업 트리 변경 없음"
   ```

3. 결과는 UTF-8로 읽습니다. 세션 id는 `r1-log.txt`의 `session id:` 줄에 있습니다.

- 이미지는 `-i <파일>`로 붙입니다.

## 이어 묻기(반박·재판정)

반박·재판정은 `codex exec resume <세션 id>`에 `-m`과 추론 설정을 넘겨 요청문을 이어 보냅니다.

```bash
codex exec resume <세션 id> -m gpt-6.3-astra -c 'model_reasoning_effort="high"' -o $D/r2-result.md - < $D/r2-request.md
```

## 쓰기 위임

구현·수정은 `gpt-6.3-astra`에만 맡깁니다. Claude 쪽 구현은 Opus 5.6 이상이 합니다.

1. 쓰기 위임 요청문에는 고칠 파일 목록을 적고 목록 밖 수정·커밋·빌드·서버 실행을 금지하며, 빌드·시험은 Claude가 합니다.
2. `git worktree`를 만들어 `codex exec -C <worktree> --sandbox workspace-write`로 돌리고, `status`로 목록 밖 변경이 없는지 본 뒤 목록 파일만 add해 patch로 만들어 `git apply`하고, 끝나면 worktree를 지웁니다.

   ```bash
   git worktree add ../JH_MMO-codex-<작업> HEAD
   W=../JH_MMO-codex-<작업>
   codex exec -C $W --sandbox workspace-write -c 'approval_policy="never"' -m gpt-6.3-astra -c 'model_reasoning_effort="high"' -o $D/w1-result.md - < $D/w1-request.md
   git -C $W status --porcelain            # 목록 밖 변경이 있으면 반영하지 않음
   git -C $W add -- <파일 목록> && git -C $W diff --cached --binary > $D/w1.patch && git apply $D/w1.patch
   git worktree remove --force $W
   ```

## 에디터 MCP 작업 맡기기

에디터 MCP로 하는 `Content/` 에셋 작업([CLAUDE.md](../../../CLAUDE.md)의 "에디터 작업")은 `-m gpt-6.3-astra -c 'model_reasoning_effort="high"'`에 맡깁니다. 완료를 판정하는 PIE 확인은 `pie-check` 스킬대로 Claude가 합니다.

1. `ue-editor` 잠금·서버·`TestLogin.txt` 준비와 정리는 Claude가 합니다. 요청문에는 대상 `JM.uproject`의 전체 경로와 고쳐도 되는 에셋을 적고, 열린 에디터가 그 프로젝트인지 먼저 확인하게 합니다. 다르면 아무것도 쓰지 않고 멈춥니다.
2. 에디터 MCP 작업을 Codex에 맡길 때는 `codex exec`에 아래 옵션을 붙입니다. 승인 모드를 빼면 MCP 호출이 모두 막힙니다.

   ```bash
   -m gpt-6.3-astra -c 'model_reasoning_effort="high"' \
   -c 'mcp_servers.unreal.url="http://127.0.0.1:8000/mcp"' -c 'mcp_servers.unreal.default_tools_approval_mode="approve"'
   ```

3. Codex가 도는 동안 Claude는 unreal MCP를 부르지 않습니다. 오래 걸리므로 `timeout`을 넉넉히 줍니다.

## 함정

- 샌드박스에서 일부 명령이 `CreateProcessWithLogonW failed: 5`로 실패할 수 있으므로, Codex가 못 한 확인은 Claude가 보완합니다.
- `resume`에도 `-m`과 추론 설정을 꼭 넘깁니다. 빼면 설정 기본 모델로 넘어가 실패할 수 있고, 결과 파일이 비었으면 로그의 `ERROR:` 줄부터 봅니다.
- codex-cli 0.175.0의 `--help`는 `-c`를 폐기 예정으로 표시하지만 그대로 동작합니다. 승인 정책·추론 강도·MCP 설정을 줄 전용 옵션이 아직 없어 `-c`를 씁니다. CLI를 올린 뒤에는 `codex exec --help`로 전용 옵션이 생겼는지 봅니다.
