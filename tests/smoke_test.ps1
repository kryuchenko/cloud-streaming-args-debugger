# Launches the built executable and checks that every way of closing it ends
# with exit code 0, including with a command line too long for one QR code.
param([Parameter(Mandatory = $true)][string]$Exe)

$ErrorActionPreference = 'Stop'

Add-Type -Namespace Smoke -Name Native -MemberDefinition @'
[DllImport("user32.dll", CharSet = CharSet.Unicode)]
public static extern IntPtr FindWindowExW(IntPtr parent, IntPtr after, string className, string windowName);
[DllImport("user32.dll")]
public static extern uint GetWindowThreadProcessId(IntPtr hwnd, out uint processId);
[DllImport("user32.dll")]
public static extern bool PostMessageW(IntPtr hwnd, uint message, IntPtr wparam, IntPtr lparam);
'@

$WM_CLOSE = 0x0010
$WM_CHAR = 0x0102
$exePath = (Resolve-Path $Exe).Path
$longArg = 'a' * 5000
$logPath = Join-Path $env:APPDATA 'CloudStreamingArgsDebugger\debug.log'

# Main window of the given process, or zero if it does not exist yet.
function Find-AppWindow([int]$ProcessId) {
    $hwnd = [IntPtr]::Zero
    do {
        # A plain $null would be passed as an empty window title.
        $hwnd = [Smoke.Native]::FindWindowExW([IntPtr]::Zero, $hwnd, 'CloudStreamingArgsDebuggerClass', [NullString]::Value)
        [uint32]$owner = 0
        if ($hwnd -ne [IntPtr]::Zero) { $null = [Smoke.Native]::GetWindowThreadProcessId($hwnd, [ref]$owner) }
    } while ($hwnd -ne [IntPtr]::Zero -and $owner -ne $ProcessId)
    return $hwnd
}

function Get-LogSize {
    if (Test-Path $logPath) { return (Get-Item $logPath).Length }
    return 0
}

# Text appended to the log after $Offset; the application keeps the file open.
function Read-Log([long]$Offset) {
    if (-not (Test-Path $logPath)) { return '' }
    $stream = [IO.File]::Open($logPath, 'Open', 'Read', 'ReadWrite')
    try {
        $null = $stream.Seek($Offset, 'Begin')
        return [IO.StreamReader]::new($stream, [Text.Encoding]::Unicode).ReadToEnd()
    }
    finally { $stream.Dispose() }
}

# Waits until the process has drawn a frame. The log line is written after the
# QR code has been generated, so a close request sent later cannot skip it.
# Returns a description of the problem, or nothing on success.
function Wait-FirstFrame($Process, [long]$LogOffset, [int]$TimeoutSeconds) {
    $timer = [Diagnostics.Stopwatch]::StartNew()
    while ($timer.Elapsed.TotalSeconds -lt $TimeoutSeconds) {
        $log = Read-Log $LogOffset
        if ($log -match '(Render error|FATAL): .*') { return $Matches[0].Trim() }
        if ($Process.HasExited) { return "exited early with code $($Process.ExitCode)" }
        if ($log.Contains('RenderFrame: Present') -and (Find-AppWindow $Process.Id) -ne [IntPtr]::Zero) { return }
        Start-Sleep -Milliseconds 200
    }
    return "no frame drawn within $TimeoutSeconds s"
}

$cases = @(
    @{ Name = 'short args, WM_CLOSE'; Args = '--mode=fast "two words"'; Close = $true },
    @{ Name = 'short args, Escape'; Args = '--mode=fast'; Keys = "$([char]27)" },
    @{ Name = 'short args, exit command'; Args = '--mode=fast'; Keys = "exit`r" },
    @{ Name = 'long args, WM_CLOSE'; Args = $longArg; Close = $true }
)

$failed = 0
foreach ($case in $cases) {
    $logOffset = Get-LogSize
    $process = Start-Process -FilePath $exePath -ArgumentList $case.Args -PassThru
    $null = $process.Handle # keeps ExitCode readable after the process ends
    $problem = $null
    try {
        $problem = Wait-FirstFrame $process $logOffset 30
        if (-not $problem) {
            $hwnd = Find-AppWindow $process.Id
            if ($case.Close) {
                $null = [Smoke.Native]::PostMessageW($hwnd, $WM_CLOSE, [IntPtr]::Zero, [IntPtr]::Zero)
            }
            else {
                foreach ($ch in $case.Keys.ToCharArray()) {
                    $null = [Smoke.Native]::PostMessageW($hwnd, $WM_CHAR, [IntPtr][int]$ch, [IntPtr]::Zero)
                }
            }
            if (-not $process.WaitForExit(10000)) {
                $problem = 'still running 10 s after the close request'
            }
            elseif ($process.ExitCode -ne 0) {
                $problem = 'exit code 0x{0:X8}' -f $process.ExitCode
            }
        }
    }
    finally {
        if (-not $process.HasExited) { $process.Kill(); $process.WaitForExit() }
    }

    if ($problem) { $failed++; Write-Host "FAIL  $($case.Name): $problem" }
    else { Write-Host "ok    $($case.Name)" }
}

if ($failed) {
    if (Test-Path $logPath) { Write-Host '--- debug.log (tail)'; Get-Content $logPath -Encoding Unicode -Tail 60 }
    exit 1
}
