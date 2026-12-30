# 계정 정지·해제와 추방 기록 조회. 서버는 추방만 자동으로 하고, 정지는 사람이 기록을 보고 이 스크립트로 한다(Docs/Server/Login.md).
#   정지는 DB(User_Account.BannedUntil)에 표시만 한다. 다음 로그인부터 막히고, 이미 접속 중인 사람은 끊지 않는다.
# DB 연결 문자열은 서버와 같은 환경변수 JH_DB_CONNECTION으로만 받는다(ODBC 형식). 예:
#   $env:JH_DB_CONNECTION = 'Driver={ODBC Driver 17 for SQL Server};Server=.\SQLEXPRESS;Database=GameServer;Trusted_Connection=Yes;'
# 사용 (Tools\Account 에서):
#   .\ban_account.ps1 kicks                                      계정별 추방 횟수(최근 추방 순서)
#   .\ban_account.ps1 show  -LoginId <아이디>                    정지 상태와 그 계정의 추방 기록
#   .\ban_account.ps1 ban   -LoginId <아이디> -Days 7 -Reason "사유"     오늘부터 7일
#   .\ban_account.ps1 ban   -LoginId <아이디> -Until "2027-01-31 12:00" -Reason "사유"
#   .\ban_account.ps1 ban   -LoginId <아이디> -Forever -Reason "사유"
#   .\ban_account.ps1 unban -LoginId <아이디>
param(
    [Parameter(Mandatory = $true, Position = 0)][ValidateSet('kicks', 'show', 'ban', 'unban')][string]$Command,
    [string]$LoginId,
    [ValidateRange(0, 3650)][int]$Days = 0,
    [Nullable[datetime]]$Until = $null,
    [switch]$Forever,
    [ValidateLength(0, 200)][string]$Reason = '',
    [ValidateRange(1, 1000)][int]$Top = 50
)

$ErrorActionPreference = 'Stop'

function Stop-WithMessage([string]$message) {
    Write-Host "[ban] $message"
    exit 1
}

if (-not $env:JH_DB_CONNECTION) { Stop-WithMessage '환경변수 JH_DB_CONNECTION이 없습니다. 이 파일 머리 주석의 예를 보세요.' }
if ($Command -ne 'kicks' -and -not $LoginId) { Stop-WithMessage '-LoginId가 필요합니다.' }

$connection = New-Object System.Data.Odbc.OdbcConnection $env:JH_DB_CONNECTION
$connection.Open()

# 값은 모두 ? 파라미터로 넘긴다(SQL 문장에 이어 붙이지 않음).
function New-Command([string]$sql, [object[]]$values) {
    $query = $connection.CreateCommand()
    $query.CommandText = $sql
    foreach ($value in $values) { [void]$query.Parameters.AddWithValue('?', $value) }
    return $query
}

function Read-Rows([string]$sql, [object[]]$values) {
    $table = New-Object System.Data.DataTable
    [void](New-Object System.Data.Odbc.OdbcDataAdapter (New-Command $sql $values)).Fill($table)
    return , $table
}

# Reason 값 = 서버의 KickLogReason(ServerData.h)
$reasonText = "CASE K.Reason WHEN 1 THEN N'비정상 이동' WHEN 2 THEN N'대량 전송' ELSE CAST(K.Reason AS nvarchar(20)) END"

try {
    Write-Host "[ban] DB: $($connection.Database)"
    if ($Command -eq 'kicks') {
        $rows = Read-Rows "SELECT TOP ($Top) A.LoginId, COUNT(*) AS Kicks, MAX(K.CreatedAt) AS LastKick, A.BannedUntil FROM Player_Kick_Log K JOIN User_Account A ON A.AccountId = K.AccountId GROUP BY A.LoginId, A.BannedUntil ORDER BY MAX(K.CreatedAt) DESC" @()
        if ($rows.Rows.Count -eq 0) { Write-Host '[ban] 추방 기록이 없습니다.' } else { $rows | Format-Table -AutoSize }
        exit 0
    }

    $account = Read-Rows 'SELECT AccountId, LoginId, BannedUntil, BanReason, CASE WHEN BannedUntil > sysdatetime() THEN 1 ELSE 0 END AS IsBanned FROM User_Account WHERE LoginId = ?' @($LoginId)
    if ($account.Rows.Count -eq 0) { Stop-WithMessage "없는 아이디입니다: $LoginId" }
    $row = $account.Rows[0]

    if ($Command -eq 'show') {
        if ($row.IsBanned -eq 1) { Write-Host "[ban] $($row.LoginId): 정지 중, $($row.BannedUntil)까지, 사유: $($row.BanReason)" }
        else { Write-Host "[ban] $($row.LoginId): 정지 아님" }
        $rows = Read-Rows "SELECT TOP ($Top) K.CreatedAt, $reasonText AS Reason, K.PlayerId, K.Detail FROM Player_Kick_Log K WHERE K.AccountId = ? ORDER BY K.KickId DESC" @($row.AccountId)
        if ($rows.Rows.Count -eq 0) { Write-Host '[ban] 추방 기록이 없습니다.' } else { $rows | Format-Table -AutoSize -Wrap }
        exit 0
    }

    if ($Command -eq 'unban') {
        $changed = (New-Command 'UPDATE User_Account SET BannedUntil = NULL, BanReason = NULL WHERE AccountId = ?' @($row.AccountId)).ExecuteNonQuery()
        if ($changed -ne 1) { Stop-WithMessage '바꾸지 못했습니다.' }
        Write-Host "[ban] 정지를 풀었습니다: $($row.LoginId)"
        exit 0
    }

    # ban
    if (@(($Days -gt 0), ($null -ne $Until), $Forever.IsPresent | Where-Object { $_ }).Count -ne 1) { Stop-WithMessage '-Days, -Until, -Forever 가운데 하나만 주세요.' }
    if (-not $Reason.Trim()) { Stop-WithMessage '-Reason이 필요합니다.' }
    # 기간은 DB 서버의 시계로 정한다(서버의 로그인 검사도 DB 시계를 쓴다).
    if ($Days -gt 0) { $sql = 'UPDATE User_Account SET BannedUntil = DATEADD(day, ?, sysdatetime()), BanReason = ? WHERE AccountId = ?'; $first = $Days }
    else {
        $sql = 'UPDATE User_Account SET BannedUntil = CONVERT(datetime2(0), ?, 120), BanReason = ? WHERE AccountId = ?'
        $first = if ($Forever) { '9999-12-31 00:00:00' } else { $Until.ToString('yyyy-MM-dd HH:mm:ss') }
    }
    $changed = (New-Command $sql @($first, $Reason, $row.AccountId)).ExecuteNonQuery()
    if ($changed -ne 1) { Stop-WithMessage '바꾸지 못했습니다.' }
    $after = Read-Rows 'SELECT BannedUntil FROM User_Account WHERE AccountId = ?' @($row.AccountId)
    Write-Host "[ban] 정지했습니다: $($row.LoginId), $($after.Rows[0].BannedUntil)까지. 이미 접속 중이면 끊기지 않고 다음 로그인부터 막힙니다."
}
finally { $connection.Dispose() }
