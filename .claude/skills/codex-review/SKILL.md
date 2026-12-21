---
name: codex-review
description: 외부 에이전트(Codex CLI)에게 교차 검토·조사·범위가 뚜렷한 구현을 맡길 때 사용. 사용량 읽기, 읽기 전용 호출, resume로 이어 묻기, worktree 쓰기 위임, 에디터 MCP 연결.
---

# Codex 호출

Codex는 루트 `AGENTS.md`만 스스로 읽습니다. 바뀐 경로가 속한 폴더의 `AGENTS.md`(`Server/`·`UEClient/JM/`·`Common/Protocol/`)는 요청문에 이름으로 적습니다.

## 사용량

```bash
f=$(ls -t ~/.codex/sessions/*/*/*/rollout-*.jsonl | head -1)
grep -o '"rate_limits":{[^}]*}[^}]*}' "$f" | tail -1   # primary.used_percent, window_minutes, resets_at(유닉스 초)
```

## 읽기 전용 호출

요청문은 git 밖 `Server/Saved/Collab/<작업>/r1-request.md`에 씁니다. 넣을 것: 대상 diff(기준·변경 SHA), 볼 파일과 위험 지점, 이미 한 빌드·시험 결과, "파일 수정·서버 실행·DB 접근 금지".

```bash
D=Server/Saved/Collab/<작업>
snap() { git status --porcelain; { git diff; git diff --cached; git ls-files -o --exclude-standard -z | xargs -0 -r sha1sum; } | sha1sum; }
snap > $D/before.txt
codex exec --sandbox read-only -c 'approval_policy="never"' -m gpt-6.2-astra -c 'model_reasoning_effort="high"' \
  -o $D/r1-result.md - < $D/r1-request.md > $D/r1-log.txt 2>&1
snap | diff $D/before.txt - && echo "작업 트리 변경 없음"
```

- 몇 분 걸리므로 `run_in_background`로 띄웁니다. 이미지는 `-i <파일>`. 결과는 UTF-8로 읽습니다.
- 세션 id는 `r1-log.txt`의 `session id:` 줄에 있습니다.
- 샌드박스에서 일부 명령이 `CreateProcessWithLogonW failed: 5`로 실패할 수 있습니다. 못 한 확인은 Claude가 보완합니다.

## 이어 묻기 (반박·재판정)

```bash
codex exec resume <세션 id> -m gpt-6.2-astra -c 'model_reasoning_effort="high"' -o $D/r2-result.md - < $D/r2-request.md
```

- `resume`에도 `-m`과 추론 설정을 꼭 넘깁니다. 빼면 설정 기본 모델로 넘어가 실패할 수 있습니다. 결과 파일이 비었으면 로그의 `ERROR:` 줄부터 봅니다.

## 쓰기 위임

```bash
git worktree add ../JH_MMO-codex-<작업> HEAD
W=../JH_MMO-codex-<작업>
codex exec -C $W --sandbox workspace-write -c 'approval_policy="never"' -m gpt-6.2-sol -o $D/w1-result.md - < $D/w1-request.md
git -C $W status --porcelain            # 목록 밖 변경이 있으면 반영하지 않음
git -C $W add -- <파일 목록> && git -C $W diff --cached --binary > $D/w1.patch && git apply $D/w1.patch
git worktree remove --force $W
```

요청문에 고칠 파일 목록을 적고, 목록 밖 수정·커밋·빌드·서버 실행을 금지합니다. 빌드·시험은 Claude가 합니다.

## 에디터 MCP로 에셋 작업·PIE 맡기기

`Content/` 에셋 작업은 이 방법으로 `-m gpt-6.3-astra -c 'model_reasoning_effort="high"'`에게 맡깁니다. `-c 'mcp_servers.unreal.url="http://127.0.0.1:8000/mcp"' -c 'mcp_servers.unreal.default_tools_approval_mode="approve"'`를 붙입니다(승인 모드를 빼면 MCP 호출이 모두 막힘). `ue-editor` 잠금·서버·`TestLogin.txt` 준비와 정리는 Claude가 하고, Codex가 도는 동안 Claude는 unreal MCP를 부르지 않습니다. 오래 걸리므로 `timeout`을 넉넉히 줍니다.
