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
    [int]$StageFrames = 360,

    [ValidatePattern('^[1-9][0-9]{2,3}x[1-9][0-9]{2,3}$')]
    [string]$Resolution = '800x600',

    [switch]$Fullscreen
)

$ErrorActionPreference = 'Stop'
$width, $height = $Resolution -split 'x' | ForEach-Object { [int]$_ }
$displayMode = if ($Fullscreen) { '-full' } else { '-windowed' }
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
$captureNames = @('connected', 'scoreboard', 'scoreboard-closed')
$client = $server = $null
$display = $null
$password = [Guid]::NewGuid().ToString('N')
$videoSettingsPath = 'HKCU:\Software\Valve\Half-Life\Settings'
$videoSettings = Get-ItemProperty -LiteralPath $videoSettingsPath -ErrorAction SilentlyContinue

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

function Get-SmokeCaptures {
    $captureDir = Join-Path $clientDir 'cstrike'
    if (-not (Test-Path -LiteralPath $captureDir)) { return }
    Get-ChildItem -LiteralPath $captureDir -File -Filter 'de_dust2*.bmp' |
        Where-Object Name -match '^de_dust2[0-9]{4}\.bmp$' | Sort-Object Name
}

function Save-SmokeCaptures {
    $files = @(Get-SmokeCaptures)
    for ($i = 0; $i -lt [Math]::Min($files.Count, $captureNames.Count); $i++) {
        Copy-Item -LiteralPath $files[$i].FullName -Destination (Join-Path $runDir "$($captureNames[$i]).bmp")
    }
}

function Assert-SmokeCapture([string]$Name) {
    $path = Join-Path $runDir "$Name.bmp"
    if (-not (Test-Path -LiteralPath $path -PathType Leaf)) {
        throw "Expected display capture was not saved at $path"
    }
    $data = [IO.File]::ReadAllBytes($path)
    if ($data.Length -lt 54 -or $data[0] -ne 0x42 -or $data[1] -ne 0x4D -or
        [BitConverter]::ToUInt32($data, 2) -gt $data.Length) {
        throw "Invalid BMP capture at $path"
    }
    $actualWidth = [BitConverter]::ToInt32($data, 18)
    $actualHeight = [Math]::Abs([BitConverter]::ToInt32($data, 22))
    if ($actualWidth -ne $width -or $actualHeight -ne $height) {
        throw "Expected ${width}x${height}, got ${actualWidth}x${actualHeight} in $path"
    }

    # GoldSrc writes uncompressed 24-bit BMP screenshots with DWORD-aligned rows.
    $pixels = [BitConverter]::ToUInt32($data, 10)
    $rowBytes = [int]([Math]::Ceiling($actualWidth * 3 / 4) * 4)
    if ([BitConverter]::ToUInt16($data, 28) -ne 24 -or [BitConverter]::ToUInt32($data, 30) -ne 0 -or
        $pixels -lt 54 -or $pixels + $rowBytes * $actualHeight -gt $data.Length) {
        throw "Invalid pixel data in $path"
    }
    $xStep = [Math]::Max(1, [int]($actualWidth / 16))
    $yStep = [Math]::Max(1, [int]($actualHeight / 16))
    for ($y = 0; $y -lt $actualHeight; $y += $yStep) {
        for ($x = 0; $x -lt $actualWidth; $x += $xStep) {
            $i = $pixels + $y * $rowBytes + $x * 3
            if ($data[$i] -gt 12 -or $data[$i + 1] -gt 12 -or $data[$i + 2] -gt 12) { return }
        }
    }
    throw "The display capture is blank or nearly black at $path"
}

function Use-SmokeFullscreenMode {
    # GoldSrc's FBO fullscreen presents to the current desktop mode.
    if (-not ('GoldSrcSmokeDisplay' -as [type])) {
        Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;

public sealed class GoldSrcSmokeDisplay : IDisposable
{
    private const int CurrentSettings = -1;
    private const int TestMode = 2;
    private const int TemporaryMode = 4;
    private const int WidthAndHeight = 0x00180000;
    private const int DepthAndFrequency = 0x00440000;

    // The DEVMODEW layout from wingdi.h. Only fields used by this test are named.
    [StructLayout(LayoutKind.Explicit, Size = 220)]
    private struct DisplayMode
    {
        [FieldOffset(68)] public ushort Size;
        [FieldOffset(72)] public int Fields;
        [FieldOffset(168)] public int BitsPerPixel;
        [FieldOffset(172)] public int Width;
        [FieldOffset(176)] public int Height;
        [FieldOffset(184)] public int Frequency;
    }

    [DllImport("user32.dll", EntryPoint = "EnumDisplaySettingsW")]
    private static extern bool EnumDisplaySettings(IntPtr device, int mode, ref DisplayMode current);

    [DllImport("user32.dll", EntryPoint = "ChangeDisplaySettingsW")]
    private static extern int ChangeDisplaySettings(ref DisplayMode mode, int flags);

    private DisplayMode original;

    public static GoldSrcSmokeDisplay Use(int width, int height)
    {
        var display = new GoldSrcSmokeDisplay();
        display.original.Size = (ushort)Marshal.SizeOf(typeof(DisplayMode));
        if (!EnumDisplaySettings(IntPtr.Zero, CurrentSettings, ref display.original))
            throw new InvalidOperationException("Could not read the current Windows display mode.");

        if (display.original.Width == width && display.original.Height == height)
            return null;

        var requested = display.original;
        requested.Width = width;
        requested.Height = height;
        requested.Fields = WidthAndHeight;
        SetMode(ref requested, TestMode, "test");
        SetMode(ref requested, TemporaryMode, "set");
        return display;
    }

    public void Dispose()
    {
        original.Fields = WidthAndHeight | DepthAndFrequency;
        SetMode(ref original, 0, "restore");
    }

    private static void SetMode(ref DisplayMode mode, int flags, string operation)
    {
        int result = ChangeDisplaySettings(ref mode, flags);
        if (result != 0)
            throw new InvalidOperationException(String.Format(
                "Could not {0} Windows display mode {1}x{2} (Win32 display result {3}).",
                operation, mode.Width, mode.Height, result));
    }
}
'@
    }
    [GoldSrcSmokeDisplay]::Use($width, $height)
}

Write-Host "Smoke test logs: $runDir"
$capturesSaved = $false
try {
    Copy-SmokeGame $clientDir
    Copy-SmokeGame $serverDir
    foreach ($capture in Get-SmokeCaptures) {
        Remove-Item -LiteralPath $capture.FullName
    }
    Copy-Item -LiteralPath $dll -Destination (Join-Path $clientDir 'cstrike\cl_dlls\client.dll')
    $resourceSource = Join-Path (Split-Path -Parent $dll) 'resource'
    if (Test-Path -LiteralPath $resourceSource -PathType Container) {
        $resourceDestination = Join-Path $clientDir 'cstrike\resource'
        $null = New-Item -ItemType Directory -Path $resourceDestination -Force
        Get-ChildItem -LiteralPath $resourceSource -File -Filter 'cs16_client_*.res' | ForEach-Object {
            Copy-Item -LiteralPath $_.FullName -Destination $resourceDestination -Force
        }
    }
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
        @('echo CS16_SMOKE_CONNECT', "connect $address") + $wait + @('jointeam 1') +
        $roundTrip + @('joinclass 1') + $roundTrip + @('cs_vgui_hide', 'hud_modern') + $status +
        @('echo CS16_SMOKE_CAPTURE', 'snapshot') + $roundTrip + @('+showscores') + $roundTrip +
        @('snapshot') + $roundTrip + @('-showscores') + $roundTrip + @('snapshot') + $roundTrip +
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

    if ($Fullscreen) { $display = Use-SmokeFullscreenMode }
    $clientArgs = "-steam -game cstrike -insecure -dev -console -condebug -gl $displayMode -w $width -h $height " +
        '-nosound -wavonly -simsound -nocdaudio -nojoy +exec smoke_client.cfg'
    $audioDriver = $env:SDL_AUDIODRIVER
    try {
        $env:SDL_AUDIODRIVER = 'dummy'
        $client = Start-Process -FilePath (Join-Path $clientDir 'hl.exe') -WorkingDirectory $clientDir `
            -ArgumentList $clientArgs -PassThru
    } finally {
        $env:SDL_AUDIODRIVER = $audioDriver
    }
    Write-Host "Steam GoldSrc client PID $($client.Id), OpenGL $Resolution $displayMode, dedicated server $address"
    if (-not $client.WaitForExit($TimeoutSeconds * 1000)) {
        throw "The client did not exit within $TimeoutSeconds seconds. See the logs in $runDir"
    }
    if ($client.ExitCode -ne 0) {
        throw "The client exited with code $($client.ExitCode). See the logs in $runDir"
    }

    Save-SmokeCaptures
    $capturesSaved = $true
    foreach ($capture in $captureNames) { Assert-SmokeCapture $capture }

    $clientText = Get-Content -LiteralPath $clientLog -Raw
    $serverText = Get-Content -LiteralPath $serverLog -Raw
    $sections = [regex]::Split($clientText, '(?m)^CS16_SMOKE_([A-Z_]+)[ \t]*\r?$')
    $stages = @{}
    for ($i = 1; $i -lt $sections.Count; $i += 2) {
        $stages[$sections[$i]] = $sections[$i + 1]
    }
    Assert-SmokeLog $stages.START '(?m)^Exe build:.*\(\d+\)' 'Steam startup'
    Assert-SmokeLog $clientText '(?m)^GL_RENDERER:\s*\S' 'OpenGL initialization'
    Assert-SmokeLog $stages.LOCAL 'Local connection\.' 'local listen server'
    Assert-SmokeLog $stages.LOCAL '(?m)^map\s*:\s*de_dust2\b' 'local map'
    Assert-SmokeLog $stages.LOCAL '(?m)^players\s*:\s*1 active\b' 'local player connected'
    Assert-SmokeLog $stages.CONNECT ([regex]::Escape($address)) 'dedicated address'
    Assert-SmokeLog $stages.CONNECT '(?m)^map\s*:\s*de_dust2\b' 'dedicated connection'
    if (-not $stages.ContainsKey('CAPTURE')) {
        throw "The scoreboard capture stage did not run. See the logs in $runDir"
    }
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
    Write-Host "PASS: $Resolution OpenGL, startup, local play, dedicated connect, scoreboard captures, map change, reconnect and quit."
} finally {
    foreach ($process in $client, $server) {
        if ($process -and -not $process.HasExited) {
            Stop-Process -InputObject $process
            $process.WaitForExit()
        }
    }
    if ($display) { $display.Dispose() }
    if ($client -and (Test-Path -LiteralPath $videoSettingsPath)) {
        # GoldSrc persists these launch options even when it runs from a copy.
        foreach ($name in 'ScreenWidth', 'ScreenHeight', 'ScreenWindowed', 'EngineDLL') {
            $saved = if ($videoSettings) { $videoSettings.PSObject.Properties[$name] }
            if ($saved) {
                Set-ItemProperty -LiteralPath $videoSettingsPath -Name $name -Value $saved.Value
            } else {
                Remove-ItemProperty -LiteralPath $videoSettingsPath -Name $name -ErrorAction SilentlyContinue
            }
        }
    }
    if (-not $capturesSaved) { Save-SmokeCaptures }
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
