# Installs an old version, lets it find the new one on GitHub, clicks the button, and checks the result.
$ErrorActionPreference = 'Stop'
Add-Type @"
using System; using System.Text; using System.Runtime.InteropServices;
public class W {
  [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern IntPtr FindWindow(string c, string t);
  [DllImport("user32.dll")] public static extern IntPtr GetDlgItem(IntPtr w, int id);
  [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern int SendMessage(IntPtr w, int m, IntPtr a, StringBuilder b);
  [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr w, int m, IntPtr a, IntPtr b);
  [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr w);
  public static string Text(IntPtr w) { var s = new StringBuilder(200); SendMessage(w, 13, (IntPtr)200, s); return s.ToString(); }
}
"@
Add-Type -AssemblyName System.Windows.Forms, System.Drawing
$out = "$PWD\test-results\windows-update.txt"; New-Item -Force -ItemType Directory test-results | Out-Null; Set-Content $out (Get-CimInstance Win32_OperatingSystem).Caption
$script:bad = 0
function Say($s) { Write-Host $s; Add-Content $out $s }
function Ok($n, $v) { if ($v) { Say "PASS $n" } else { Say "FAIL $n"; $script:bad++ } }
function Main { [W]::FindWindow('TapuEdgeMain', [NullString]::Value) }
function Btn { $m = Main; if ($m -eq 0) { return '' }; [W]::Text([W]::GetDlgItem($m, 203)) }
function Until($sec, $f) { for ($i = 0; $i -lt $sec * 4; $i++) { if (& $f) { return $true }; Start-Sleep -Milliseconds 250 }; $false }
function Click { [void][W]::PostMessage([W]::GetDlgItem((Main), 203), 245, 0, 0) }
function Shot($n) { $b = New-Object Drawing.Bitmap 1024, 768; $g = [Drawing.Graphics]::FromImage($b); $g.CopyFromScreen(0, 0, 0, 0, $b.Size); $b.Save("$PWD\test-results\windows-$n.png"); $g.Dispose(); $b.Dispose() }
$exe = "$env:LOCALAPPDATA\Programs\Tapu Edge\TapuEdge.exe"
function Ver { if (Test-Path $exe) { (Get-Item $exe).VersionInfo.FileVersion } else { 'none' } }
function Stop-Edge { $m = Main; if ($m -ne 0) { [void][W]::PostMessage($m, 273, 202, 0); [void](Until 5 { (Main) -eq 0 }) }; Start-Sleep 1 }

# 1. a changed file must not run
Start-Process "$PWD\test-update\old-bad.exe" '/S' -Wait; Ok 'old version installs' ((Ver) -eq '0.3.9')
New-Item -Force 'HKCU:\Software\TapuEdge' | Out-Null; Set-ItemProperty 'HKCU:\Software\TapuEdge' Width 13
Start-Process $exe; Ok 'finds the new version by itself' (Until 45 { (Btn) -eq 'Update to 0.4.0' }); Shot 'found'
Click; $r = Until 60 { (Btn) -like 'It did not work*' }; Say "button: $(Btn)"; Start-Sleep 4
Ok 'refuses a changed file' ($r -and (Ver) -eq '0.3.9' -and (Get-Process TapuEdge -ErrorAction SilentlyContinue)); Stop-Edge

# 2. the real update
Start-Process "$PWD\test-update\old-good.exe" '/S' -Wait
Set-ItemProperty 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Run' TapuEdge "`"$exe`" --hidden"
Start-Process $exe '--hidden'; [void](Until 5 { (Main) -ne 0 }); Ok 'starts hidden' (-not [W]::IsWindowVisible((Main)))
Ok 'finds it while hidden' (Until 45 { (Btn) -eq 'Update to 0.4.0' }); Shot 'message'
$old = (Get-Process TapuEdge).Id; Click
Ok 'installs version 0.4.0' (Until 90 { (Ver) -eq '0.4.0' })
Ok 'starts again by itself' (Until 20 { $p = Get-Process TapuEdge -ErrorAction SilentlyContinue; $p -and $p.Id -ne $old -and (Main) -ne 0 }); Start-Sleep 2; Shot 'after'
Ok 'keeps the settings' ((Get-ItemProperty 'HKCU:\Software\TapuEdge').Width -eq 13)
Ok 'still starts with Windows' ((Get-ItemProperty 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Run').TapuEdge -eq "`"$exe`" --hidden")
Ok 'Windows shows the new version' ((Get-ItemProperty 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\TapuEdge').DisplayVersion -eq '0.4.0')

# 3. the new version, opened from its second start
Start-Process $exe; [void](Until 5 { [W]::IsWindowVisible((Main)) }); Ok 'one copy only' (@(Get-Process TapuEdge).Count -eq 1); Shot 'window'
Click; Ok 'the button answers' (Until 40 { (Btn) -in 'You have the newest version', 'No answer. Try again' }); Say "button: $(Btn)"
Stop-Edge
# 4. a normal silent install must not start the program, and uninstall must clean up
Start-Process "$PWD\release\Tapu-Edge-Setup.exe" '/S' -Wait; Start-Sleep 2; Ok 'silent install does not start it' ((Main) -eq 0)
Start-Process "$env:LOCALAPPDATA\Programs\Tapu Edge\Uninstall.exe" '/S' -Wait; Ok 'uninstalls' (Until 10 { -not (Test-Path $exe) })
Say "$script:bad failed"; exit $script:bad
