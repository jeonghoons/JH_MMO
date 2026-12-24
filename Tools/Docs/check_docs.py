"""문서의 끊긴 링크, 스킬 짝, AGENTS.md 크기를 검사합니다.

- 링크: 추적 중인 .md의 상대 링크가 실제 파일·폴더·제목을 가리키는지 봅니다. GitHub처럼 대소문자를 구분합니다.
  외부 주소와 코드 블록·인라인 코드 안의 예시는 보지 않습니다.
- 스킬 짝: .agents/skills의 원본마다 .claude/skills에 name·description이 같은 안내 파일이 있는지 봅니다.
  .claude/skills에만 있는 스킬(codex-review)은 Claude 전용이라 통과합니다.
- 지침 크기: 루트와 하위 폴더 AGENTS.md의 합이 .codex/config.toml의 project_doc_max_bytes를 넘는지 봅니다.
  넘으면 Codex가 뒷부분을 알림 없이 잘라 읽습니다.

사용법:
  python -I Tools/Docs/check_docs.py            작업 폴더 기준 검사(수동 확인)
  python -I Tools/Docs/check_docs.py --staged   커밋에 담길 내용 기준 검사(git pre-commit 훅)
"""

import posixpath
import re
import subprocess
import sys
import tomllib
from pathlib import Path
from urllib.parse import unquote

ROOT = Path(__file__).resolve().parents[2]
SHARED_SKILLS = ".agents/skills"
CLAUDE_SKILLS = ".claude/skills"
CODEX_CONFIG = ".codex/config.toml"
CODEX_DEFAULT_MAX_BYTES = 32768

LINK = re.compile(r"\]\((?:<([^>]+)>|([^)\s]+))(?:\s+[\"'][^)]*)?\)")
INLINE_CODE = re.compile(r"(?<!`)(`+)(?!`).*?(?<!`)\1(?!`)")
FENCE = re.compile(r"\s*(`{3,}|~{3,})(.*)")
HEADING = re.compile(r" {0,3}#{1,6}\s+(.*?)(?:\s+#+)?\s*$")
EXTERNAL = re.compile(r"[a-zA-Z][a-zA-Z0-9+.-]*:|//")


def _git(*args: str, stdin: bytes | None = None) -> bytes:
    return subprocess.run(["git", *args], cwd=ROOT, input=stdin, capture_output=True, check=True).stdout


def _list_files(staged: bool) -> list[str]:
    if staged:
        out = _git("ls-files", "-z")
    else:
        out = _git("ls-files", "-z", "--cached", "--others", "--exclude-standard")
    paths = sorted({p for p in out.decode("utf-8").split("\0") if p})
    return paths if staged else [p for p in paths if (ROOT / p).exists()]


def _read_files(paths: list[str], staged: bool) -> dict[str, str]:
    """줄바꿈을 LF로 맞춘 본문을 돌려줍니다. 스테이징된 내용은 git을 한 번만 불러 모두 읽습니다."""
    if not staged:
        return {p: (ROOT / p).read_bytes().decode("utf-8", "replace").replace("\r\n", "\n") for p in paths}
    raw = _git("cat-file", "--batch", stdin="".join(f":{p}\n" for p in paths).encode("utf-8"))
    texts = {}
    pos = 0
    for path in paths:
        header_end = raw.index(b"\n", pos)
        size = int(raw[pos:header_end].split()[-1])
        body = raw[header_end + 1 : header_end + 1 + size]
        texts[path] = body.decode("utf-8", "replace").replace("\r\n", "\n")
        pos = header_end + 1 + size + 1
    return texts


def _lines_outside_fences(text: str) -> list[str]:
    """코드 블록 안의 줄을 빈 줄로 바꿉니다. 줄 번호는 그대로입니다."""
    lines = []
    fence = ""
    for line in text.split("\n"):
        match = FENCE.match(line)
        if fence:
            if match and match[1].startswith(fence) and not match[2].strip():
                fence = ""
            lines.append("")
        elif match:
            fence = match[1]
            lines.append("")
        else:
            lines.append(line)
    return lines


def _heading_anchors(text: str) -> set[str]:
    """GitHub가 제목마다 붙이는 앵커입니다. 같은 제목이 또 나오면 뒤에 -1, -2가 붙습니다."""
    anchors = set()
    counts: dict[str, int] = {}
    for line in _lines_outside_fences(text):
        match = HEADING.match(line)
        if not match:
            continue
        title = re.sub(r"!?\[([^\]]*)\]\([^)]*\)", r"\1", match[1]).strip().lower()
        slug = re.sub(r"[^\w\- ]", "", title).replace(" ", "-")
        count = counts.get(slug, 0)
        counts[slug] = count + 1
        anchors.add(f"{slug}-{count}" if count else slug)
    return anchors


def _parent_folders(paths: list[str]) -> set[str]:
    folders = {"."}
    for path in paths:
        folder = posixpath.dirname(path)
        while folder and folder not in folders:
            folders.add(folder)
            folder = posixpath.dirname(folder)
    return folders


def _find_link_problems(paths: list[str], texts: dict[str, str]) -> list[str]:
    targets = set(paths) | _parent_folders(paths)
    by_lower = {t.lower(): t for t in targets}
    anchors = {path: _heading_anchors(text) for path, text in texts.items()}
    problems = []
    for path, text in texts.items():
        for number, line in enumerate(_lines_outside_fences(text), 1):
            for match in LINK.finditer(INLINE_CODE.sub("", line)):
                url = match[1] or match[2]
                if EXTERNAL.match(url):
                    continue
                file_part, _, anchor = unquote(url).partition("#")
                target = posixpath.normpath(posixpath.join(posixpath.dirname(path), file_part)) if file_part else path
                where = f"{path}:{number}  {url}"
                if target not in targets:
                    actual = by_lower.get(target.lower())
                    reason = f"대소문자가 다름, 실제 이름은 {actual}" if actual else "git에 있는 파일·폴더가 아님"
                    problems.append(f"{where}  ({reason})")
                elif anchor and target in anchors and anchor not in anchors[target]:
                    problems.append(f"{where}  ({target}에 그런 제목이 없음)")
    return problems


def _skill_names(paths: list[str], folder: str) -> set[str]:
    pattern = re.compile(re.escape(folder) + r"/([^/]+)/SKILL\.md")
    return {match[1] for path in paths if (match := pattern.fullmatch(path))}


def _front_matter(text: str) -> dict[str, str]:
    match = re.match(r"---\n(.*?)\n---(?:\n|$)", text, re.S)
    pairs = (line.partition(":") for line in match[1].split("\n")) if match else ()
    return {key.strip(): value.strip() for key, _, value in pairs}


def _find_skill_problems(paths: list[str], texts: dict[str, str]) -> list[str]:
    shared = _skill_names(paths, SHARED_SKILLS)
    problems = []
    for name in sorted(shared):
        source = f"{SHARED_SKILLS}/{name}/SKILL.md"
        guide = f"{CLAUDE_SKILLS}/{name}/SKILL.md"
        source_head = _front_matter(texts[source])
        if source_head.get("name") != name:
            problems.append(f"{source}  (name이 폴더 이름 {name}과 다름)")
        if guide not in texts:
            problems.append(f"{guide}  (안내 파일이 없음)")
            continue
        guide_head = _front_matter(texts[guide])
        for key in ("name", "description"):
            if source_head.get(key) != guide_head.get(key):
                problems.append(f"{guide}  ({key}이 {source}와 다름)")
        if source not in texts[guide]:
            problems.append(f"{guide}  (본문에 원본 경로 {source}가 없음)")
    for name in sorted(_skill_names(paths, CLAUDE_SKILLS) - shared):
        guide = f"{CLAUDE_SKILLS}/{name}/SKILL.md"
        source = f"{SHARED_SKILLS}/{name}/SKILL.md"
        if source in texts[guide]:
            problems.append(f"{guide}  (가리키는 원본 {source}가 없음)")
    return problems


def _find_size_problems(paths: list[str], texts: dict[str, str], staged: bool) -> list[str]:
    limit = CODEX_DEFAULT_MAX_BYTES
    if CODEX_CONFIG in paths:
        config = tomllib.loads(_read_files([CODEX_CONFIG], staged)[CODEX_CONFIG])
        limit = config.get("project_doc_max_bytes", limit)

    def size_on_disk(path: str) -> int:
        # 받은 폴더에서는 줄마다 CR이 붙을 수 있으므로(core.autocrlf) CRLF일 때의 크기로 셉니다.
        return len(texts[path].encode("utf-8")) + texts[path].count("\n")

    guides = [p for p in paths if posixpath.basename(p) == "AGENTS.md"]
    problems = []
    for guide in guides:
        folder = posixpath.dirname(guide)
        # Codex는 루트에서 시작 폴더까지 내려오며 만나는 AGENTS.md를 모두 합쳐 읽습니다.
        chain = [g for g in guides if not posixpath.dirname(g) or f"{folder}/".startswith(posixpath.dirname(g) + "/")]
        total = sum(size_on_disk(g) for g in chain)
        if total > limit:
            problems.append(f"{guide}  (상위 폴더 것까지 합쳐 {total:,}바이트, 한도 {limit:,}바이트)")
    return problems


def main() -> int:
    sys.stdout.reconfigure(encoding="utf-8")
    sys.stderr.reconfigure(encoding="utf-8")
    staged = sys.argv[1:] == ["--staged"]
    if sys.argv[1:] and not staged:
        print(__doc__, file=sys.stderr)
        return 2

    paths = _list_files(staged)
    texts = _read_files([p for p in paths if p.endswith(".md")], staged)
    sections = [
        ("끊긴 링크", _find_link_problems(paths, texts)),
        ("스킬 짝이 맞지 않음", _find_skill_problems(paths, texts)),
        ("AGENTS.md가 Codex 한도를 넘음", _find_size_problems(paths, texts, staged)),
    ]
    where = "커밋에 담길 내용" if staged else "작업 폴더"
    if not any(problems for _, problems in sections):
        if not staged:
            print(f"[문서 검사] {where}의 문서 {len(texts)}개에 문제가 없습니다.")
        return 0

    print(f"[문서 검사] {where}에 고칠 곳이 있습니다.", file=sys.stderr)
    for title, problems in sections:
        if problems:
            print(f"{title}:", file=sys.stderr)
            for problem in problems:
                print(f"  - {problem}", file=sys.stderr)
    if staged:
        print("고친 파일을 git add 한 뒤 다시 커밋하세요.", file=sys.stderr)
    return 1


if __name__ == "__main__":
    sys.exit(main())
