# 외부 라이브러리 설치(CC4f, D-321) — 새로 받은 저장소에서 처음 한 번, 그리고 Server/vcpkg.json의 버전을 바꾼 뒤 한 번 실행한다.
#   1) vcpkg로 Server/vcpkg.json의 protobuf(+ Abseil·utf8_range)를 받는다 → Server/vcpkg_installed/ (서버 빌드도 같은 것을 쓴다)
#   2) UE 모듈 UEClient/JM/Source/ProtobufCore/ 에 헤더(Include/)와 release lib(Lib/ + libs.txt)를 복사한다 — 서버와 항상 같은 버전
#   3) git 훅 폴더를 켠다(core.hooksPath = .githooks — 커밋 전 프로토콜 검사)
# 사용: powershell -NoProfile -ExecutionPolicy Bypass -File Server\Scripts\Setup\setup_deps.ps1
# UE로는 protobuf와 그 의존만 넘긴다 — 서버 단위 시험용 GoogleTest(gtest·gmock, SV10)는 같은 vcpkg.json으로 받지만 UE 모듈에는 넣지 않는다.
# vcpkg 프로그램은 환경변수 VCPKG_ROOT, 없으면 Visual Studio에 들어 있는 것(VC\vcpkg)을 쓴다. UE는 항상 release CRT(/MD)라 release lib만 복사한다.
$ErrorActionPreference = 'Stop'

$ServerRoot = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$RepoRoot = (Resolve-Path (Join-Path $ServerRoot '..')).Path
$Triplet = 'x64-windows-static-md'

if ($env:VCPKG_ROOT) {
    $Vcpkg = Join-Path $env:VCPKG_ROOT 'vcpkg.exe'
} else {
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    if (-not (Test-Path $vswhere)) { throw "vswhere.exe가 없습니다 — Visual Studio 2022를 설치하거나 VCPKG_ROOT를 지정하세요" }
    # vcpkg 구성 요소가 있는 설치만(같은 셸을 쓰는 SQL Server Management Studio 등은 제외)
    $vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.Vcpkg -property installationPath
    $Vcpkg = Join-Path $vs 'VC\vcpkg\vcpkg.exe'
}
if (-not (Test-Path $Vcpkg)) { throw "vcpkg.exe가 없습니다: $Vcpkg (Visual Studio의 'C++용 vcpkg 패키지 관리자' 구성 요소 또는 VCPKG_ROOT)" }

Write-Host "[setup] vcpkg: $Vcpkg"
Write-Host "[setup] 1/3 vcpkg install ($Triplet, Server/vcpkg.json)"
& $Vcpkg install --triplet $Triplet "--x-manifest-root=$ServerRoot" "--x-install-root=$ServerRoot\vcpkg_installed"
if ($LASTEXITCODE -ne 0) { throw "vcpkg install 실패 ($LASTEXITCODE)" }

$Installed = Join-Path $ServerRoot "vcpkg_installed\$Triplet"
$Dst = Join-Path $RepoRoot 'UEClient\JM\Source\ProtobufCore'
Write-Host "[setup] 2/3 UE ProtobufCore에 복사: $Dst"
foreach ($d in 'Include', 'Lib') {
    $p = Join-Path $Dst $d
    if (Test-Path $p) { Remove-Item $p -Recurse -Force }
}
# 서버 전용 GoogleTest 헤더(gtest·gmock 폴더)는 빼고 복사한다
New-Item (Join-Path $Dst 'Include') -ItemType Directory | Out-Null
Get-ChildItem (Join-Path $Installed 'include') | Where-Object { $_.Name -notin 'gtest', 'gmock' } | Copy-Item -Destination (Join-Path $Dst 'Include') -Recurse
New-Item (Join-Path $Dst 'Lib') -ItemType Directory | Out-Null
# protobuf-lite·libprotoc(코드 생성기)는 게임에 필요 없어 뺀다. gtest·gmock은 서버 단위 시험 전용이라 뺀다
$libs = Get-ChildItem (Join-Path $Installed 'lib\*.lib') | Where-Object { $_.Name -notmatch '^(libprotobuf-lite|libprotoc|gtest|gmock)' } | Sort-Object Name
Copy-Item $libs.FullName (Join-Path $Dst 'Lib')
$libs.Name | Set-Content (Join-Path $Dst 'Lib\libs.txt') -Encoding ascii
# 라이선스 원문(protobuf BSD-3, Abseil Apache-2.0, utf8_range MIT) — vcpkg가 share/<포트>/copyright로 설치한 것을 함께 둔다
New-Item (Join-Path $Dst 'Lib\licenses') -ItemType Directory | Out-Null
foreach ($port in 'protobuf', 'abseil', 'utf8-range') {
    $c = Join-Path $Installed "share\$port\copyright"
    if (Test-Path $c) { Copy-Item $c (Join-Path $Dst "Lib\licenses\$port.txt") }
}
$version = (& (Join-Path $ServerRoot 'vcpkg_installed\x64-windows\tools\protobuf\protoc.exe') --version)
"$version (Server/vcpkg.json, $Triplet release)" | Set-Content (Join-Path $Dst 'Lib\VERSION.txt') -Encoding utf8
Write-Host "[setup]     헤더 + lib $($libs.Count)개, $version"

Write-Host "[setup] 3/3 git core.hooksPath = .githooks"
git -C $RepoRoot config core.hooksPath .githooks

Write-Host "[setup] 끝 — 이제 서버(Server/Server.sln)와 UE(JM.uproject)를 빌드할 수 있습니다"
