param(
    [string]$Root = (Get-Location).Path,
    [double]$Seconds = 5
)

$ErrorActionPreference = 'Stop'
$exe = Join-Path $Root 'menufn\aurora.exe'
if (!(Test-Path $exe)) {
    throw "Aurora exe not found: $exe"
}
$outDir = Join-Path $Root 'perf'
New-Item -ItemType Directory -Force -Path $outDir | Out-Null

$states = @(
    'idle_hidden',
    'idle_menu_open',
    'armed_drag_edit',
    'armed_rapid_edit',
    'armed_rapid_reset',
    'armed_pickup',
    'armed_auto_build',
    'armed_wall_retake',
    'armed_prefire',
    'armed_crosshair'
)

foreach ($state in $states) {
    $file = Join-Path $outDir "$state.txt"
    $stdout = Join-Path $outDir "$state.stdout.txt"
    Remove-Item $file, $stdout -ErrorAction SilentlyContinue
    $argsList = @('--perf-probe', $state, [string]$Seconds, "`"$file`"")
    $proc = Start-Process -FilePath $exe -ArgumentList $argsList `
        -WorkingDirectory (Join-Path $Root 'menufn') -PassThru -NoNewWindow `
        -RedirectStandardOutput $stdout
    # Warmup is 2 s, so a 3 s sleep samples GPU during the measured window.
    Start-Sleep -Milliseconds 3000
    $gpu = 'unavailable'
    try {
        $samples = (Get-Counter '\GPU Engine(*)\Utilization Percentage' -ErrorAction Stop).CounterSamples
        $mine = $samples | Where-Object { $_.InstanceName -like "*pid_$($proc.Id)_*" }
        if ($mine) { $gpu = [string][math]::Round((($mine | Measure-Object -Property CookedValue -Sum).Sum), 3) }
        elseif ($samples) { $gpu = '0 (no GPU engine counters for this process)' }
    } catch {
        $gpu = 'unavailable (GPU counters not exposed on this runner)'
    }
    $proc.WaitForExit()
    if (Test-Path $file) {
        Add-Content $file ("gpu_engine_percent " + $gpu)
    } else {
        Write-Warning "Missing probe report for $state (exit $($proc.ExitCode))"
    }
}

$summary = New-Object System.Collections.Generic.List[string]
$summary.Add('Aurora performance probe summary')
$summary.Add('state,cpu_percent,ram_mb,private_mb,frames_rendered,presents,loop_wakeups,hidden_loop_wakeups,audio_device_open,gpu_engine_percent,seconds')
foreach ($state in $states) {
    $file = Join-Path $outDir "$state.txt"
    if (!(Test-Path $file)) { continue }
    $data = @{}
    Get-Content $file | ForEach-Object {
        $parts = $_ -split ' ', 2
        if ($parts.Count -eq 2) { $data[$parts[0]] = $parts[1] }
    }
    $row = @(
        $state,
        $data['cpu_percent'],
        $data['ram_mb'],
        $data['private_mb'],
        $data['frames_rendered'],
        $data['presents'],
        $data['loop_wakeups'],
        $data['hidden_loop_wakeups'],
        $data['audio_device_open'],
        $data['gpu_engine_percent'],
        $data['seconds']
    ) -join ','
    $summary.Add($row)
}
$summaryPath = Join-Path $Root 'aurora-perf.txt'
$summary | Set-Content -Path $summaryPath
Get-Content $summaryPath
