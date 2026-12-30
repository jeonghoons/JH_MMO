# Tools

에디터와 서버 밖에서 돌리는 개발 보조 스크립트입니다. 새 스크립트는 역할이 맞는 폴더에 두고, 폴더를 새로 만들면 이 표에 한 줄을 더합니다. 인자는 각 파일의 머리 주석에 있습니다.

| 폴더 | 용도 |
|---|---|
| `Setup/` | 새로 받은 저장소의 외부 라이브러리 설치와 git 훅 켜기 |
| `Docs/` | 끊긴 문서 링크, 스킬 짝, `AGENTS.md` 크기 검사(pre-commit 훅이 실행) |
| `Balance/` | 전투·성장·경제 수치 계산과 검사, 데이터 표(CSV) 쓰기 |
| `World/` | 맵 지오메트리·내비메시 내보내기, 던전 구도 생성 |
| `Editor/` | 켜져 있는 에디터에 MCP로 연결해 도구 호출, 화면 저장, PIE 성능 측정 |
| `Account/` | 계정 정지·해제와 서버의 추방 기록 조회 |
| `BotPack/` | 다른 PC에서 부하 봇을 돌리는 패키지 만들기와 실행 |
| `Demo/` | 시연 영상 녹화, 창 배치, 자막 입히기 |
| `Varco/` | VARCO로 만든 3D 모델(GLB)과 텍스처 가공 |
| `Gear/` | 장비 맞춤 입력 만들기와 검사, 장비 카탈로그 |
| `Art/` | 몬스터·NPC·지면 텍스처 보정 |

`Editor/`의 스크립트는 같은 폴더의 `mcp_client.py`를 함께 쓰므로 `python -I`로 실행하지 않습니다. `-I`를 붙이면 그 모듈을 찾지 못합니다.

원본이나 시험 옆에 있어야 하는 스크립트는 여기 두지 않습니다: `Common/Protocol/GanPackets.bat`, `Common/DataTable/ExportSkillTiming.bat`, `Server/Tests/`, `Server/Database/migrate.ps1`.
