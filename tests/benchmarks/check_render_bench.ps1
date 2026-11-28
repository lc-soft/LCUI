param(
    [ValidateSet('offscreen', 'window', 'diagnostic', 'geometry')][string]$Mode = 'offscreen',
    [string]$Executable = 'build/windows/x64/release/render-bench.exe'
)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false

function Invoke-Benchmark([string[]]$Arguments, [bool]$Valid) {
    $output = (& xmake run render-bench @Arguments 2>&1 | Out-String)
    $status = $LASTEXITCODE
    if ($Valid -and ($status -ne 0 -or $output -notmatch 'samples=')) {
        throw "Benchmark failed: $Arguments`n$output"
    }
    if (!$Valid -and ($status -eq 0 -or $output -match 'samples=' -or $output -notmatch 'render-bench:')) {
        throw "Invalid arguments did not produce the expected error: $Arguments`n$output"
    }
    return $output
}

function Assert-Timing([string]$Output, [string[]]$Stages) {
    foreach ($stage in $Stages) {
        if ($Output -notmatch "(?m)^$stage p50_ms=([\d.]+) p95_ms=([\d.]+)\s*$" -or
            [double]$Matches[1] -gt [double]$Matches[2]) {
            throw "Missing or invalid timing for $stage`n$Output"
        }
    }
}

if ($Mode -eq 'offscreen') {
    foreach ($scene in 'solid', 'text', 'rounded', 'opacity') {
        $output = Invoke-Benchmark @('--mode=offscreen', "--scene=$scene", '--warmup=2', '--frames=5') $true
        if ($output -notmatch 'samples=5\b') { throw $output }
        Assert-Timing $output @('update', 'clear', 'raster', 'total')
    }
    $output = Invoke-Benchmark @('--warmup=0', '--frames=1') $true
    if ($output -notmatch 'samples=1\b') { throw $output }
    foreach ($argument in '--frames=0', '--frames=-1', '--frames=9999999999999999999', '--frames=5ms', '--scene=unknown', '--scene=spinner') {
        $null = Invoke-Benchmark @($argument) $false
    }
    Write-Output 'render-bench offscreen smoke passed'
}

if ($Mode -eq 'window') {
    $output = Invoke-Benchmark @('--mode=window', '--size=1920x1080', '--scene=text', '--damage=small', '--warmup=2', '--frames=5') $true
    if ($output -notmatch 'pixels=1920x1080\b') { throw $output }
    if ($output -notmatch '(?m)^layout quadrant_tiles=36,36,36,36\b') { throw $output }
    $output = Invoke-Benchmark @('--mode=window', '--size=1920x1080', '--scene=spinner', '--warmup=0', '--frames=2') $true
    if ($output -notmatch '(?m)^layout quadrant_tiles=50,50,50,50 large=1,0,0,1\b') { throw $output }
    foreach ($size in '0x1080', '1920', '1920x1080px', '99999999999x1080') {
        $null = Invoke-Benchmark @('--mode=window', "--size=$size") $false
    }
    $null = Invoke-Benchmark @('--mode=offscreen', '--size=1920x1080') $false
    foreach ($damage in 'none', 'small', 'fragmented', 'full') {
        $output = Invoke-Benchmark @('--mode=window', '--scene=text', "--damage=$damage", '--warmup=2', '--frames=5') $true
        Assert-Timing $output @('update', 'ui_server', 'present', 'total')
        if ($output -match '(?m)^diagnostic ') { throw 'Use -Mode diagnostic for a diagnostic build' }
        if ($output -notmatch 'samples=5 widgets=(\d+)\b' -or
            (($damage -eq 'none') -ne ([long]$Matches[1] -eq 0))) { throw $output }
        if ($output -match '(?m)^layout ') { throw 'Default layout changed' }
    }
    $output = Invoke-Benchmark @('--mode=window', '--scene=spinner', '--warmup=2', '--frames=5') $true
    Assert-Timing $output @('advance', 'update', 'ui_server', 'present', 'total')
    if ($output -notmatch 'samples=5 widgets=[1-9]\d*\b') { throw $output }
    if ($output -notmatch '(?m)^indicator fps=([\d.]+) updates=[1-9]\d*\s*$' -or [double]$Matches[1] -le 0) { throw $output }
    $null = Invoke-Benchmark @('--mode=window', '--scene=spinner', '--damage=small') $false
    $null = Invoke-Benchmark @('--mode=offscreen', '--damage=full') $false
    Write-Output 'render-bench window smoke passed'
}

if ($Mode -eq 'diagnostic') {
    $results = @{}
    foreach ($damage in 'none', 'small', 'fragmented', 'full') {
        $output = Invoke-Benchmark @('--mode=window', '--scene=text', "--damage=$damage", '--warmup=2', '--frames=5') $true
        if ($output -notmatch '(?m)^diagnostic input_rects=(\d+) paint_rects=(\d+) paint_pixels=(\d+) uploads=(\d+) upload_bytes=(\d+)\b') {
            throw "Missing diagnostic counters`n$output"
        }
        $results[$damage] = @(1..5 | ForEach-Object { [long]$Matches[$_] })
        if ($output -notmatch '(?m)^diagnostic_mean_ms dirty=[\d.]+ paint=[\d.]+ upload=[\d.]+ blit=[\d.]+\s*$') { throw $output }
    }
    # Present must transfer only what was painted: an idle window uploads
    # nothing, and a partial repaint uploads far less than a full one.
    if ($results['none'][3] -ne 0 -or $results['none'][4] -ne 0) { throw 'Idle frames should not upload pixels' }
    if ($results['small'][3] -le 0 -or $results['small'][4] -le 0) { throw 'Small damage should upload pixels' }
    if ($results['full'][4] -le $results['small'][4]) { throw 'Full damage should upload more than small damage' }
    if ($results['none'][0] -ne 0 -or $results['none'][1] -ne 0 -or
        $results['small'][0] -ne 5 -or $results['small'][1] -lt 5 -or
        $results['fragmented'][0] -ne 20 -or $results['fragmented'][1] -le $results['small'][1] -or
        [Math]::Abs($results['fragmented'][2] - $results['small'][2]) -gt $results['small'][2] / 5 -or
        $results['full'][2] -le $results['small'][2]) { throw 'Unexpected dirty-region workload' }
    $output = Invoke-Benchmark @('--mode=window', '--scene=spinner', '--warmup=0', '--frames=5') $true
    if ($output -notmatch '(?m)^indicator fps=[\d.]+ updates=[1-9]\d*\s*$' -or
        $output -notmatch '(?m)^diagnostic .* uploads=[1-9]\d*\b') { throw $output }
    $output = Invoke-Benchmark @('--mode=window', '--size=1920x1080', '--scene=text', '--damage=fragmented', '--warmup=2', '--frames=5') $true
    if ($output -notmatch '(?m)^layout quadrant_tiles=36,36,36,36 damage_quadrants=1,1,1,1\b' -or
        $output -notmatch '(?m)^diagnostic input_rects=20 paint_rects=20 paint_pixels=(\d+) uploads=20\b') { throw $output }
    $fragmentedPixels = [long]$Matches[1]
    $output = Invoke-Benchmark @('--mode=window', '--size=1920x1080', '--scene=text', '--damage=small', '--warmup=2', '--frames=5') $true
    if ($output -notmatch "(?m)^diagnostic input_rects=5 paint_rects=5 paint_pixels=$fragmentedPixels uploads=5\b") { throw $output }
    Write-Output 'render-bench diagnostic smoke passed'
}

if ($Mode -eq 'geometry') {
    Add-Type @'
using System;
using System.Runtime.InteropServices;
public static class RenderBenchWindow {
    [DllImport("user32.dll", EntryPoint = "GetWindowLongW")]
    public static extern int GetWindowLong(IntPtr hwnd, int index);
    [DllImport("user32.dll")]
    public static extern bool PostMessage(IntPtr hwnd, uint message, IntPtr wparam, IntPtr lparam);
    [DllImport("user32.dll")]
    public static extern bool IsZoomed(IntPtr hwnd);
}
'@
    $bench = Start-Process -FilePath (Resolve-Path $Executable) -ArgumentList '--mode=window','--scene=spinner','--warmup=2','--frames=1000' -PassThru
    $hwnd = [IntPtr]::Zero
    try {
        $deadline = [DateTime]::UtcNow.AddSeconds(5)
        do {
            $bench.Refresh()
            $hwnd = $bench.MainWindowHandle
            if ($hwnd -ne [IntPtr]::Zero) { break }
            Start-Sleep -Milliseconds 50
        } until ($bench.HasExited -or [DateTime]::UtcNow -gt $deadline)
        if ($hwnd -eq [IntPtr]::Zero) { throw 'Did not find the benchmark window' }
        if ([RenderBenchWindow]::GetWindowLong($hwnd, -16) -band 0x50000) {
            throw 'The benchmark window permits resizing or maximizing'
        }
        if (![RenderBenchWindow]::PostMessage($hwnd, 0x112, 0xF030, 0)) { throw 'Could not send SC_MAXIMIZE' }
        Start-Sleep -Milliseconds 750
        if ($bench.HasExited -or [RenderBenchWindow]::IsZoomed($hwnd)) {
            throw 'The maximize command interrupted sampling'
        }
        Write-Output 'render-bench window geometry smoke passed'
    } finally {
        if ($hwnd -ne [IntPtr]::Zero -and !$bench.HasExited) {
            $null = [RenderBenchWindow]::PostMessage($hwnd, 0x10, 0, 0)
            $null = $bench.WaitForExit(6000)
        }
    }
}
