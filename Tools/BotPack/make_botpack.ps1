# 다른 PC(노트북)용 봇 패키지 zip 만들기(CC4g, D-319) — 저장소에는 실행 스크립트만 두고, 실행 파일·데이터 사본은 필요할 때 이 zip을 만들어 다른 PC로 직접 옮긴다(공개 게시 안 함, D-325).
# 사용(서버 PC, 저장소 최상위): 먼저 Server/Tools/DummyClient/DummyClient.vcxproj를 Release로 빌드한 뒤
#   powershell -NoProfile -ExecutionPolicy Bypass -File Tools\BotPack\make_botpack.ps1
# 결과: Tools/BotPack/dist/JH_MMO_BotPack.zip (git 제외). 노트북은 이 zip을 Tools/BotPack/에 풀고 run_bots.ps1을 실행한다(LAPTOP_TASK.md).
$ErrorActionPreference = 'Stop'

$Here = Split-Path -Parent $MyInvocation.MyCommand.Path
$Repo = (Resolve-Path (Join-Path $Here '..\..')).Path
$Stage = Join-Path $Here 'dist\JH_MMO_BotPack'
$Zip = Join-Path $Here 'dist\JH_MMO_BotPack.zip'

$Exe = Join-Path $Repo 'Server\Binaries\Release\DummyClient.exe'
if (-not (Test-Path $Exe)) { throw "DummyClient.exe(Release)가 없습니다: $Exe — 먼저 빌드하세요" }

# VC++ 런타임(DummyClient는 /MD라 런타임이 없는 PC를 위해 함께 넣는다)
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
$Crt = Get-ChildItem (Join-Path $vs 'VC\Redist\MSVC\*\x64\Microsoft.VC143.CRT') -Directory | Sort-Object FullName | Select-Object -Last 1
if (-not $Crt) { throw "VC 런타임 폴더를 찾지 못했습니다(VC\Redist\MSVC\*\x64\Microsoft.VC143.CRT)" }

if (Test-Path $Stage) { Remove-Item $Stage -Recurse -Force }
New-Item $Stage, "$Stage\data", "$Stage\map", "$Stage\nav" -ItemType Directory -Force | Out-Null
Copy-Item $Exe $Stage
foreach ($d in 'msvcp140.dll', 'vcruntime140.dll', 'vcruntime140_1.dll') { Copy-Item (Join-Path $Crt.FullName $d) $Stage }
# 봇이 읽는 데이터: SkillTable·NpcTable·EconomyTable(--data-dir), 맵 로직(--map), 내비메시(--nav-dir)
foreach ($t in 'SkillTable.csv', 'NpcTable.csv', 'EconomyTable.csv') { Copy-Item (Join-Path $Repo "Common\DataTable\$t") "$Stage\data" }
Copy-Item (Join-Path $Repo 'Server\Data\Map\Continent01\Continent01_Logic.json') "$Stage\map"
Copy-Item (Join-Path $Repo 'Server\Data\Map\Continent01\Continent01_Geo.nav') "$Stage\nav"
foreach ($f in 'run_bots.ps1', 'RunBots.bat', 'LAPTOP_TASK.md') { Copy-Item (Join-Path $Here $f) $Stage }
$commit = (git -C $Repo rev-parse --short HEAD)
"JH_MMO BotPack — 커밋 $commit, $(Get-Date -Format 'yyyy-MM-dd'), DummyClient.exe(기본 = 창 없는 부하 모드), VC 런타임 $($Crt.Parent.Parent.Name)" | Set-Content "$Stage\VERSION.txt" -Encoding utf8

if (Test-Path $Zip) { Remove-Item $Zip -Force }
Compress-Archive -Path "$Stage\*" -DestinationPath $Zip
Write-Host "[botpack] $Zip ($([math]::Round((Get-Item $Zip).Length / 1MB, 1)) MB, 커밋 $commit)"
