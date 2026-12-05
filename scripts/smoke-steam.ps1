[CmdletBinding()]
param(
    [Parameter(Mandatory)]
    [string]$SteamGameDir,

    [string]$ClientDll = "$PSScriptRoot\..\build\Release\client.dll",

    [ValidateRange(1024, 65535)]
    [int]$ServerPort = 27055,

    [ValidateRange(30, 3600)]
    [int]$TimeoutSeconds = 240,

    [ValidateRange(60, 1200)]
    [int]$StageFrames = 360
)

$ErrorActionPreference = 'Stop'
$source = (Resolve-Path -LiteralPath $SteamGameDir).Path
$dll = (Resolve-Path -LiteralPath $ClientDll).Path
foreach ($file in 'hl.exe', 'hlds.exe', 'hw.dll', 'swds.dll', 'cstrike\dlls\mp.dll',
    'cstrike\maps\de_dust2.bsp', 'cstrike\maps\de_inferno.bsp') {
    if (-not (Test-Path -LiteralPath (Join-Path $source $file) -PathType Leaf)) {
        throw "Steam game directory is missing $file"
    }
}
if (Get-Process hl -ErrorAction SilentlyContinue) {
    throw 'Close Counter-Strike or Half-Life before running the Steam smoke test.'
}
if (Get-NetUDPEndpoint -LocalPort $ServerPort -ErrorAction SilentlyContinue) {
    throw "UDP port $ServerPort is already in use. Select another with -ServerPort."
}

# Keep the copied engine's working directories short for older GoldSrc builds.
$runDir = (New-Item -ItemType Directory -Path (Join-Path ([IO.Path]::GetTempPath()) (
    'cs16s-' + [Guid]::NewGuid().ToString('N').Substring(0, 8)))).FullName
$clientDir = Join-Path $runDir 'client'
$serverDir = Join-Path $runDir 'server'
$clientLog = Join-Path $clientDir 'qconsole.log'
$serverLog = Join-Path $serverDir 'qconsole.log'
$client = $server = $null
$password = [Guid]::NewGuid().ToString('N')

function Copy-SmokeGame([string]$Destination) {
    $copyLog = Join-Path $runDir ('copy-' + (Split-Path $Destination -Leaf) + '.log')
    & robocopy $source $Destination /E /XJ /R:1 /W:1 /NP "/LOG:$copyLog" `
        /XD addons cstrike_downloads downloads htmlcache logs `
        /XF *.log *.dmp config.cfg autoexec.cfg userconfig.cfg server.cfg listenserver.cfg
    if ($LASTEXITCODE -ge 8) {
        throw "Copying the Steam game failed. See $copyLog"
    }
}

function Wait-SmokeLog([string]$Path, [string]$Pattern, [Diagnostics.Process]$Process, [int]$Seconds) {
    $timer = [Diagnostics.Stopwatch]::StartNew()
    while ($timer.Elapsed.TotalSeconds -lt $Seconds) {
        if ((Test-Path -LiteralPath $Path) -and (Get-Content -LiteralPath $Path -Raw) -match $Pattern) {
            return
        }
        if ($Process.HasExited) {
            throw "Process exited before '$Pattern' appeared in $Path (exit $($Process.ExitCode))."
        }
        Start-Sleep -Milliseconds 500
    }
    throw "Timed out waiting for '$Pattern' in $Path"
}

function Assert-SmokeLog([string]$Log, [string]$Pattern, [string]$Stage) {
    if ($Log -notmatch $Pattern) {
        throw "Smoke test failed at $Stage. See the logs in $runDir"
    }
}

Write-Host "Smoke test logs: $runDir"
try {
    Copy-SmokeGame $clientDir
    Copy-SmokeGame $serverDir
    Copy-Item -LiteralPath $dll -Destination (Join-Path $clientDir 'cstrike\cl_dlls\client.dll')
    $hash = (Get-FileHash -LiteralPath $dll -Algorithm SHA256).Hash
    Set-Content -LiteralPath (Join-Path $runDir 'client-sha256.txt') -Value $hash -Encoding ASCII
    foreach ($gameDir in $clientDir, $serverDir) {
        Set-Content -LiteralPath (Join-Path $gameDir 'steam_appid.txt') -Value '10' -Encoding ASCII
    }

    @('hostname "CS16 Smoke Dedicated"', 'sv_lan 1', "rcon_password $password", 'log on') |
        Set-Content -LiteralPath (Join-Path $serverDir 'cstrike\server.cfg') -Encoding ASCII

    $address = "127.0.0.1:$ServerPort"
    $wait = @('wait') * $StageFrames
    $roundTrip = @('wait') * 30
    $status = @('status') + $roundTrip
    $cfg = @('echo CS16_SMOKE_START', 'version', 'fps_max 60', 'sv_lan 1',
        'echo CS16_SMOKE_LOCAL', 'map de_dust2') + $wait + @('jointeam 1') +
        $roundTrip + @('joinclass 1') + $roundTrip + $status +
        @('echo CS16_SMOKE_CONNECT', "connect $address") + $wait + $status +
        @('echo CS16_SMOKE_MAP_CHANGE', "rcon_password $password", 'rcon changelevel de_inferno') +
        $wait + $status + @('echo CS16_SMOKE_RECONNECT', 'disconnect') + $roundTrip + @("connect $address") +
        $wait + $status + @('echo CS16_SMOKE_DISCONNECT', 'disconnect') +
        $roundTrip + @('echo CS16_SMOKE_QUIT', 'quit')
    $cfg | Set-Content -LiteralPath (Join-Path $clientDir 'cstrike\smoke_client.cfg') -Encoding ASCII

    $serverArgs = "-console -game cstrike -insecure -nomaster -port $ServerPort -condebug +ip 127.0.0.1 +maxplayers 4 +map de_dust2"
    $server = Start-Process -FilePath (Join-Path $serverDir 'hlds.exe') -WorkingDirectory $serverDir `
        -ArgumentList $serverArgs -WindowStyle Hidden -PassThru
    Wait-SmokeLog $serverLog 'VAC secure mode disabled' $server 30
    $bindings = @(Get-NetUDPEndpoint -OwningProcess $server.Id -LocalPort $ServerPort -ErrorAction SilentlyContinue)
    if ($bindings.Count -ne 1 -or $bindings[0].LocalAddress -ne '127.0.0.1') {
        throw "The dedicated server did not bind to $address"
    }

    $clientArgs = '-steam -game cstrike -insecure -dev -console -condebug -gl -windowed -w 800 -h 600 ' +
        '-nosound -wavonly -simsound -nocdaudio -nojoy +exec smoke_client.cfg'
    $audioDriver = $env:SDL_AUDIODRIVER
    try {
        $env:SDL_AUDIODRIVER = 'dummy'
        $client = Start-Process -FilePath (Join-Path $clientDir 'hl.exe') -WorkingDirectory $clientDir `
            -ArgumentList $clientArgs -PassThru
    } finally {
        $env:SDL_AUDIODRIVER = $audioDriver
    }
    Write-Host "Steam GoldSrc client PID $($client.Id), dedicated server $address"
    if (-not $client.WaitForExit($TimeoutSeconds * 1000)) {
        throw "The client did not exit within $TimeoutSeconds seconds. See the logs in $runDir"
    }
    if ($client.ExitCode -ne 0) {
        throw "The client exited with code $($client.ExitCode). See the logs in $runDir"
    }

    $clientText = Get-Content -LiteralPath $clientLog -Raw
    $serverText = Get-Content -LiteralPath $serverLog -Raw
    $sections = [regex]::Split($clientText, '(?m)^CS16_SMOKE_([A-Z_]+)[ \t]*\r?$')
    $stages = @{}
    for ($i = 1; $i -lt $sections.Count; $i += 2) {
        $stages[$sections[$i]] = $sections[$i + 1]
    }
    Assert-SmokeLog $stages.START '(?m)^Exe build:.*\(\d+\)' 'Steam startup'
    Assert-SmokeLog $stages.LOCAL 'Local connection\.' 'local listen server'
    Assert-SmokeLog $stages.LOCAL '(?m)^map\s*:\s*de_dust2\b' 'local map'
    Assert-SmokeLog $stages.LOCAL '(?m)^players\s*:\s*1 active\b' 'local player connected'
    Assert-SmokeLog $stages.CONNECT ([regex]::Escape($address)) 'dedicated address'
    Assert-SmokeLog $stages.CONNECT '(?m)^map\s*:\s*de_dust2\b' 'dedicated connection'
    Assert-SmokeLog $serverText 'Rcon: [^\r\n]*changelevel de_inferno' 'server map change'
    Assert-SmokeLog $stages.MAP_CHANGE '(?m)^map\s*:\s*de_inferno\b' 'client map change'
    Assert-SmokeLog $stages.RECONNECT ([regex]::Escape($address)) 'reconnect address'
    Assert-SmokeLog $stages.RECONNECT '(?m)^map\s*:\s*de_inferno\b' 'reconnect map'
    foreach ($stage in 'LOCAL', 'CONNECT', 'MAP_CHANGE', 'RECONNECT') {
        Assert-SmokeLog $stages[$stage] 'CL_SignonReply:\s*2\b' "$stage sign-on"
    }
    if ([regex]::Matches($serverText, '" disconnected').Count -lt 2) {
        throw "Expected two dedicated server disconnects. See the logs in $runDir"
    }
    if (-not $stages.ContainsKey('DISCONNECT')) {
        throw "The explicit disconnect stage did not run. See the logs in $runDir"
    }
    Assert-SmokeLog $stages.QUIT 'World module shutdown\.' 'normal shutdown'
    Write-Host 'PASS: startup, local play, dedicated connect, map change, reconnect, disconnect and quit.'
} finally {
    foreach ($process in $client, $server) {
        if ($process -and -not $process.HasExited) {
            Stop-Process -InputObject $process
            $process.WaitForExit()
        }
    }
    foreach ($side in 'client', 'server') {
        $copy = Join-Path $runDir $side
        if (-not (Test-Path -LiteralPath $copy)) { continue }
        $resolved = Get-Item -LiteralPath $copy
        if ($resolved.Parent.FullName -ne $runDir -or $resolved.Attributes -band [IO.FileAttributes]::ReparsePoint) {
            continue
        }
        $log = Join-Path $resolved.FullName 'qconsole.log'
        if (Test-Path -LiteralPath $log) {
            ([string](Get-Content -LiteralPath $log -Raw)).Replace($password, '[test password]') |
                Set-Content -LiteralPath (Join-Path $runDir "$side.log") -Encoding UTF8
        }
        Remove-Item -LiteralPath $resolved.FullName -Recurse -Force
    }
}
