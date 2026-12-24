---
name: nav-export
description: UE 맵 지오메트리를 다시 내보내고 내비메시(.nav)를 만들 때, 또는 --query로 위치·경로를 점검할 때 사용. MapExport.bat, NavGenerator 실행법과 출력, 질의 모드.
---

# 맵 지오메트리 내보내기와 서버 내비메시 생성

내비메시에서 지킬 규칙은 [Server/AGENTS.md](../../../Server/AGENTS.md)의 "내비메시"에 있습니다. 마커를 만들고 고치는 법은 `world-build` 스킬에 있습니다.

## 내보내기

1. 에디터에서 마커를 고쳤으면 내보내기 전에 `world_export_markers`로 정의 파일에 되받고 레벨을 저장합니다(마커 원본은 레벨).
2. 맵 지오메트리와 내비메시는 `Server/Scripts/MapExport.bat <맵>` 한 번으로 만듭니다(UE 커맨드렛 `MapExport` → NavGenerator). 이 환경에서는 bat을 전체 경로로 실행하고, 줄이 깨져 실행되지 않으면 아래 "함정"의 두 단계로 대신합니다. 맵마다 따로 실행합니다(출력 폴더가 맵 이름으로 나뉨: `Continent01`, `Continent01_Dungeon`).

   ```
   <저장소 전체 경로>\Server\Scripts\MapExport.bat <맵> [Debug|Release]
   ```

   두 번째 인자는 실행할 NavGenerator의 구성이고, 빼면 `Debug`입니다.
3. 출력을 확인합니다. 폴리곤 메시 정점이 단일 타일 상한(65,534)을 넘으면 NavGenerator가 `rcBuildPolyMesh 실패`를 찍고 `.nav`를 쓰지 않습니다. 종료 코드는 0이라 `MapExport.bat`이 성공처럼 끝납니다.
4. 맵을 다시 내보낼 때마다 `NavGenerator --query`로 마커가 걷는 영역 위인지, 먼 경로가 서버 상한(노드 2,048·폴리곤 256) 안에서 닿는지 점검합니다(아래 "질의 모드").
5. 서버를 다시 시작합니다. 내비메시와 `_Logic.json`은 서버를 다시 시작해야 반영됩니다. 내비메시는 서버가 경로마다 한 번만 읽어 모든 Room이 함께 쓰므로 실행 중에는 새 파일을 읽지 않고, 마커(`_Logic.json`)는 새로 만드는 던전·채널이 새 파일을 읽어 이미 떠 있는 Room과 섞입니다. 봇도 같은 `.nav`를 읽으므로 봇 시험 전에 다시 띄웁니다.
6. 커밋 대상은 `Server/Data/Map/<맵>/`의 `_Geo.nav`·`_Logic.json`(git 추적)이고, `_Geo.bin`은 추적하지 않습니다.

## NavGenerator

NavGenerator만 빌드할 때는 vcxproj를 직접 빌드합니다. `MSBuild.exe` 경로를 찾는 법과 `-p:`로 쓰는 이유는 `run-server` 스킬의 "빌드"에 있습니다.

```bash
"$MSB" Server/Tools/NavGenerator/NavGenerator.vcxproj -p:Configuration=Debug -p:Platform=x64 -m -v:m
```

- `NavGenerator.exe <GeoBinPath> <NavOutputPath>`로 실행합니다. 인자가 없으면 `Continent01`, 맵 이름 하나면 그 맵의 `Server/Data/Map/<맵>/<맵>_Geo.bin`을 읽어 같은 폴더에 `_Geo.nav`를 냅니다. 기준점은 `_Geo.bin`과 같은 폴더의 `_Logic.json`에서 읽습니다.
- 어느 영역을 남기고 어느 섬을 빼는지는 [Docs/Server/World.md](../../../Docs/Server/World.md#내비메시)에 있습니다. 마커(기준점)는 걷는 영역 위에 두고, 결과는 출력의 `[Prune]` 줄로 확인합니다.
- 검증용으로 `NavMesh_Output.obj`와 무작위 표본 `NavMesh_Samples.csv`(UE 좌표)를 작업 폴더에 씁니다.

## 질의 모드

검증용 질의 모드 `NavGenerator.exe --query <nav> <질의 파일>`은 서버 `NavmeshManager`와 같은 질의(노드 2,048개·경로 폴리곤 256개)를 `.nav`에 대고 실행해 CSV로 냅니다. 질의 종류는 `near`·`path`·`route`·`move`(`CanMove`와 같은 판정)입니다. `path`·`route`의 `ok`는 목표에 닿았는지이고, 서버 `FindPath`는 닿지 못해도 도중까지의 경로를 돌려줍니다. 질의 파일의 줄 형식은 `Server/Tools/NavGenerator/NavQuery.cpp` 머리 주석에 있습니다.

```bash
Server/Binaries/Debug/NavGenerator.exe --query Server/Data/Map/<맵>/<맵>_Geo.nav <질의 파일>
```

## 함정

- `MapExport.bat`이 줄이 깨져 실행되지 않으면(작업 사본의 줄바꿈이 CRLF가 아닐 때 생김, ROADMAP 백로그의 "`MapExport.bat` 줄바꿈") 두 단계를 직접 실행합니다. 작업 폴더에 `NavMesh_Output.obj`·`NavMesh_Samples.csv`가 생기므로 `Server/Saved/` 아래 빈 폴더에서 실행하고 끝나면 지웁니다. 커맨드렛은 40초, NavGenerator는 20초쯤 걸립니다.

  ```
  "C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" <JM.uproject 전체 경로> -run=MapExport -Map=<맵> -unattended -nopause
  "<저장소 전체 경로>\Server\Binaries\Debug\NavGenerator.exe" <맵>
  ```

- 내보내기 코드를 고칠 때는 지오메트리를 Detour 좌표(UE `(x, y, z)` → `(y, z, -x)`)와 뒤집은 정점 순서로 저장하는 것을 유지합니다. `NavGenerator`는 좌표를 변환하지 않으므로 빠지면 걷는 면이 뒤집힙니다.
