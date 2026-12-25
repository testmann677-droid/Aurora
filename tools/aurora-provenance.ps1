param(
    [Parameter(Mandatory = $true)][string]$Root,
    [Parameter(Mandatory = $true)][string]$OutFile
)
$ErrorActionPreference = "Stop"
$exe = Join-Path $Root "menufn\aurora.exe"
$exeItem = Get-Item $exe
$hash = (Get-FileHash $exe -Algorithm SHA256).Hash.ToLower()
$os = Get-CimInstance Win32_OperatingSystem
$resourceLines = 0
try {
    $resourceLines = (& $exe --list-resources | Measure-Object -Line).Lines
} catch {
    $resourceLines = -1
}
$lines = @(
    "Aurora build provenance",
    "timestamp_utc: " + (Get-Date).ToUniversalTime().ToString("yyyy-MM-ddTHH:mm:ssZ"),
    "computer: " + $env:COMPUTERNAME,
    "windows: " + $os.Caption + " " + $os.Version,
    "runner_image: " + $env:ImageOS + " " + $env:ImageVersion,
    "git_commit: " + $env:GITHUB_SHA,
    "git_run: " + $env:GITHUB_SERVER_URL + "/" + $env:GITHUB_REPOSITORY + "/actions/runs/" + $env:GITHUB_RUN_ID,
    "exe_path: " + $exe,
    "exe_size_bytes: " + $exeItem.Length,
    "exe_sha256: " + $hash,
    "resource_count: " + $resourceLines,
    "build_number: 30",
    "round_label: Round 30"
)
Set-Content -Path $OutFile -Value $lines -Encoding ASCII
Get-Content $OutFile
