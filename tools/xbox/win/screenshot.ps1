# Runs in the interactive session (through run-interactive.ps1): saves the primary screen as PNG.
param([string]$Path = 'C:\eden-xbox\logs\screen.png')
Add-Type -AssemblyName System.Windows.Forms, System.Drawing
$r = [System.Windows.Forms.Screen]::PrimaryScreen.Bounds
$bmp = New-Object System.Drawing.Bitmap $r.Width, $r.Height
$g = [System.Drawing.Graphics]::FromImage($bmp)
$g.CopyFromScreen($r.Location, [System.Drawing.Point]::Empty, $r.Size)
$bmp.Save($Path, [System.Drawing.Imaging.ImageFormat]::Png)
"saved $Path ($($r.Width)x$($r.Height))"
