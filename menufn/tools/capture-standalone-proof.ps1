param(
    [Parameter(Mandatory = $true)][string]$ExePath,
    [Parameter(Mandatory = $true)][string]$OutDir
)

$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
Add-Type -AssemblyName System.Windows.Forms

$cs = @(
    'using System;',
    'using System.Runtime.InteropServices;',
    'public static class AuroraProof {',
    '  [StructLayout(LayoutKind.Sequential)] public struct RECT { public int Left, Top, Right, Bottom; }',
    '  [StructLayout(LayoutKind.Sequential)] public struct POINT { public int X, Y; }',
    '  [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);',
    '  [DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr h, int cmd);',
    '  [DllImport("user32.dll")] public static extern bool MoveWindow(IntPtr h, int x, int y, int w, int hgt, bool repaint);',
    '  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);',
    '  [DllImport("user32.dll")] public static extern bool GetClientRect(IntPtr h, out RECT r);',
    '  [DllImport("user32.dll")] public static extern bool ClientToScreen(IntPtr h, ref POINT p);',
    '  [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr h, IntPtr hdc, uint flags);',
    '  [DllImport("user32.dll")] public static extern IntPtr GetWindowDC(IntPtr h);',
    '  [DllImport("user32.dll")] public static extern int ReleaseDC(IntPtr h, IntPtr dc);',
    '  [DllImport("user32.dll")] public static extern bool SetCursorPos(int x, int y);',
    '  [DllImport("user32.dll")] public static extern void mouse_event(uint flags, uint dx, uint dy, uint data, UIntPtr extra);',
    '  [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();',
    '}'
) -join "`n"
Add-Type -TypeDefinition $cs

[void][AuroraProof]::SetProcessDPIAware()
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null

function Get-WindowShot([IntPtr]$hwnd) {
    $r = New-Object AuroraProof+RECT
    [void][AuroraProof]::GetWindowRect($hwnd, [ref]$r)
    $w = [Math]::Max(1, $r.Right - $r.Left)
    $h = [Math]::Max(1, $r.Bottom - $r.Top)
    $bmp = New-Object System.Drawing.Bitmap $w, $h
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    $g.Clear([System.Drawing.Color]::Black)
    $hdc = $g.GetHdc()
    $ok = [AuroraProof]::PrintWindow($hwnd, $hdc, 2)
    $g.ReleaseHdc($hdc)
    $g.Dispose()
    # PrintWindow can return an empty frame for some DirectX surfaces. Fall
    # back to a BitBlt from the window DC, then to the visible screen area.
    $sample = 0; $nonBlack = 0
    for ($y = 5; $y -lt $h; $y += 25) {
        for ($x = 5; $x -lt $w; $x += 25) {
            $p = $bmp.GetPixel($x, $y); $sample++
            if (($p.R + $p.G + $p.B) -gt 24) { $nonBlack++ }
        }
    }
    Write-Host ("PRINTWINDOW ok={0} {1}x{2} nonblack={3}/{4}" -f $ok, $w, $h, $nonBlack, $sample)
    if ($nonBlack -lt 8) {
        $bmp.Dispose()
        $bmp = New-Object System.Drawing.Bitmap $w, $h
        $g = [System.Drawing.Graphics]::FromImage($bmp)
        try {
            $g.CopyFromScreen($r.Left, $r.Top, 0, 0, (New-Object System.Drawing.Size $w, $h))
        } catch { Write-Host "screen fallback failed: $_" }
        $g.Dispose()
    }
    return $bmp
}

function Save-Bmp($bmp, [string]$path) {
    $bmp.Save($path, [System.Drawing.Imaging.ImageFormat]::Png)
    $bmp.Dispose()
    $fi = Get-Item $path
    $sha = (Get-FileHash $path -Algorithm SHA256).Hash.ToLower()
    Write-Host ("SAVED {0} size={1} sha256={2}" -f $fi.Name, $fi.Length, $sha)
}

function Click-Client([IntPtr]$hwnd, [int]$x, [int]$y, [int]$holdMs = 60) {
    $pt = New-Object AuroraProof+POINT
    $pt.X = $x; $pt.Y = $y
    [void][AuroraProof]::ClientToScreen($hwnd, [ref]$pt)
    [void][AuroraProof]::SetCursorPos($pt.X, $pt.Y)
    Start-Sleep -Milliseconds 160
    [AuroraProof]::mouse_event(0x0002, 0, 0, 0, [UIntPtr]::Zero)
    Start-Sleep -Milliseconds $holdMs
    [AuroraProof]::mouse_event(0x0004, 0, 0, 0, [UIntPtr]::Zero)
    Write-Host ("CLICK client=({0},{1}) screen=({2},{3})" -f $x, $y, $pt.X, $pt.Y)
}

$exe = (Resolve-Path $ExePath).Path
Write-Host "LAUNCH $exe from $(Split-Path -Parent $exe)"
$p = Start-Process -FilePath $exe -WorkingDirectory (Split-Path -Parent $exe) -PassThru
$deadline = (Get-Date).AddSeconds(25)
$hwnd = [IntPtr]::Zero
while ((Get-Date) -lt $deadline) {
    Start-Sleep -Milliseconds 250
    $p.Refresh()
    if ($p.HasExited) { throw "Aurora exited early with code $($p.ExitCode)" }
    if ($p.MainWindowHandle -ne [IntPtr]::Zero) { $hwnd = $p.MainWindowHandle; break }
}
if ($hwnd -eq [IntPtr]::Zero) { throw 'Aurora main window not found' }
Start-Sleep -Milliseconds 1800

# Fixed 1280x760 layout: matches the calibrated page coordinates below. The
# window is moved up 24 px so the bottom sound bar stays above the taskbar on
# a 1024x768 runner screen.
[void][AuroraProof]::ShowWindow($hwnd, 5)
[void][AuroraProof]::MoveWindow($hwnd, 0, -24, 1280, 760, $true)
Start-Sleep -Milliseconds 800
[void][AuroraProof]::SetForegroundWindow($hwnd)
Start-Sleep -Milliseconds 500
$wr = New-Object AuroraProof+RECT
[void][AuroraProof]::GetWindowRect($hwnd, [ref]$wr)
Write-Host ("WINDOW rect={0},{1} {2}x{3}" -f $wr.Left, $wr.Top, ($wr.Right - $wr.Left), ($wr.Bottom - $wr.Top))

# Shot 1: full app window. The custom title bar with the Aurora icon is at the top-left.
$shot1 = Get-WindowShot $hwnd
Save-Bmp $shot1 (Join-Path $OutDir 'standalone-proof-1.png')

# Shot 2: real primary screen taskbar strip while Aurora is running.
$bounds = [System.Windows.Forms.Screen]::PrimaryScreen.Bounds
$stripH = [Math]::Min(80, $bounds.Height)
$task = New-Object System.Drawing.Bitmap $bounds.Width, $stripH
$tg = [System.Drawing.Graphics]::FromImage($task)
$tg.CopyFromScreen($bounds.X, $bounds.Y + $bounds.Height - $stripH, 0, 0, (New-Object System.Drawing.Size $bounds.Width, $stripH))
$tg.Dispose()
Save-Bmp $task (Join-Path $OutDir 'standalone-proof-2.png')

# Shot 3: open the Prefire tab, click Preview On in the bottom sound bar and
# capture the window while the preview button is still hovered/playing.
[void][AuroraProof]::SetForegroundWindow($hwnd)
Start-Sleep -Milliseconds 250
Click-Client $hwnd 100 337
Start-Sleep -Milliseconds 800
$diag = Get-WindowShot $hwnd
Save-Bmp $diag (Join-Path $OutDir 'proof-prefire-page.png')
[void][AuroraProof]::SetForegroundWindow($hwnd)
Start-Sleep -Milliseconds 250
Click-Client $hwnd 912 719 90
Start-Sleep -Milliseconds 120
$shot3 = Get-WindowShot $hwnd
Save-Bmp $shot3 (Join-Path $OutDir 'standalone-proof-3.png')

# Diagnostics: all three proof files must be different real images.
$files = @('standalone-proof-1.png', 'standalone-proof-2.png', 'standalone-proof-3.png')
$hashes = @()
foreach ($f in $files) {
    $path = Join-Path $OutDir $f
    $item = Get-Item $path
    $hash = (Get-FileHash $path -Algorithm SHA256).Hash.ToLower()
    $hashes += $hash
    Write-Host ("PROOF {0} size={1} sha256={2}" -f $f, $item.Length, $hash)
    if ($item.Length -lt 2000) { throw "$f is too small to be a real screenshot" }
}
if (($hashes | Select-Object -Unique).Count -ne 3) { throw 'proof screenshots are not three different images' }

try {
    if (-not $p.HasExited) {
        if (-not $p.CloseMainWindow()) { $p.Kill() }
        if (-not $p.WaitForExit(3000)) { $p.Kill() }
    }
} catch { }
Write-Host 'STANDALONE PROOF OK'
