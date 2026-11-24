param([ValidateSet('offscreen', 'window', 'diagnostic')][string]$Mode = 'offscreen')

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
    foreach ($damage in 'none', 'small', 'fragmented', 'full') {
        $output = Invoke-Benchmark @('--mode=window', '--scene=text', "--damage=$damage", '--warmup=2', '--frames=5') $true
        Assert-Timing $output @('update', 'ui_server', 'present', 'total')
        if ($output -match '(?m)^diagnostic ') { throw 'Use -Mode diagnostic for a diagnostic build' }
        if ($output -notmatch 'samples=5 widgets=(\d+)\b' -or
            (($damage -eq 'none') -ne ([long]$Matches[1] -eq 0))) { throw $output }
    }
    $output = Invoke-Benchmark @('--mode=window', '--scene=spinner', '--warmup=2', '--frames=5') $true
    Assert-Timing $output @('advance', 'update', 'ui_server', 'present', 'total')
    if ($output -notmatch 'samples=5 widgets=[1-9]\d*\b') { throw $output }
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
        if ($results[$damage][3] -ne 5 -or $results[$damage][4] -le 0 -or
            $results[$damage][4] -ne $results['none'][4] -or
            $output -notmatch '(?m)^diagnostic_mean_ms dirty=[\d.]+ paint=[\d.]+ upload=[\d.]+ blit=[\d.]+\s*$') { throw $output }
    }
    if ($results['none'][0] -ne 0 -or $results['none'][1] -ne 0 -or
        $results['small'][0] -ne 5 -or $results['small'][1] -lt 5 -or
        $results['fragmented'][0] -ne 20 -or $results['fragmented'][1] -le $results['small'][1] -or
        [Math]::Abs($results['fragmented'][2] - $results['small'][2]) -gt $results['small'][2] / 5 -or
        $results['full'][2] -le $results['small'][2]) { throw 'Unexpected dirty-region workload' }
    Write-Output 'render-bench diagnostic smoke passed'
}
