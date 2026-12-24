# Launches the built executable and checks that every way of closing it ends
# with exit code 0, including with a command line too long for one QR code.
param([Parameter(Mandatory = $true)][string]$Exe)

$ErrorActionPreference = 'Stop'

Add-Type -Namespace Smoke -Name Native -MemberDefinition @'
[DllImport("user32.dll", CharSet = CharSet.Unicode)]
public static extern IntPtr FindWindowW(string className, string windowName);
[DllImport("user32.dll")]
public static extern uint GetWindowThreadProcessId(IntPtr hwnd, out uint processId);
[DllImport("user32.dll")]
public static extern bool PostMessageW(IntPtr hwnd, uint message, IntPtr wparam, IntPtr lparam);
'@

$WM_CLOSE = 0x0010
$WM_CHAR = 0x0102
$exePath = (Resolve-Path $Exe).Path
$longArg = 'a' * 5000

$cases = @(
    @{ Name = 'short args, WM_CLOSE'; Args = '--mode=fast "two words"'; Close = $true },
    @{ Name = 'short args, Escape'; Args = '--mode=fast'; Keys = "$([char]27)" },
    @{ Name = 'short args, exit command'; Args = '--mode=fast'; Keys = "exit`r" },
    @{ Name = 'long args, WM_CLOSE'; Args = $longArg; Close = $true }
)

$failed = 0
foreach ($case in $cases) {
    $process = Start-Process -FilePath $exePath -ArgumentList $case.Args -PassThru
    $null = $process.Handle # keeps ExitCode readable after the process ends
    $problem = $null
    try {
        # Let it get through initialization and draw a number of frames.
        Start-Sleep -Seconds 4
        # A plain $null would be passed as an empty window title.
        $hwnd = [Smoke.Native]::FindWindowW('CloudStreamingArgsDebuggerClass', [NullString]::Value)
        [uint32]$owner = 0
        if ($hwnd -ne [IntPtr]::Zero) {
            $null = [Smoke.Native]::GetWindowThreadProcessId($hwnd, [ref]$owner)
        }

        if ($process.HasExited) {
            $problem = "exited early with code $($process.ExitCode)"
        }
        elseif ($owner -ne $process.Id) {
            $problem = 'window not found'
        }
        else {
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
    $log = Join-Path $env:APPDATA 'CloudStreamingArgsDebugger\debug.log'
    if (Test-Path $log) { Write-Host '--- debug.log (tail)'; Get-Content $log -Encoding Unicode -Tail 60 }
    exit 1
}
