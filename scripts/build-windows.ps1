<#
Build Singularity on a Windows PC and make the package, as the Windows job
of .github/workflows/build.yml does: configure, build, the core's tests, a
self-contained folder (Qt's DLLs and Italian texts by windeployqt, the
compiler's runtime), that folder tried on its own, and a zip of it.

Needs, once: Visual Studio 2022 with "Desktop development with C++" and
Python 3 (on PATH). With -Setup it installs Qt 6.8.3 for MSVC 2022 64-bit
(aqtinstall, into C:\Qt) if missing.

Run from the repository's folder, in any PowerShell:
  powershell -ExecutionPolicy Bypass -File scripts\build-windows.ps1 -Setup   # the first time
  powershell -ExecutionPolicy Bypass -File scripts\build-windows.ps1          # then
The zip lands in the repository's folder: Singularity-v<version>-windows.zip.
#>
param(
  [switch]$Setup,
  [string]$Qt = "C:\Qt\6.8.3\msvc2022_64"
)
$ErrorActionPreference = "Stop"
Set-Location (Split-Path -Parent $PSScriptRoot)

function Step($text) { Write-Host ""; Write-Host "== $text" -ForegroundColor Cyan }
function Fail($text) { Write-Host ""; Write-Host "ERRORE: $text" -ForegroundColor Red; exit 1 }

$cmake = (Get-Command cmake -ErrorAction SilentlyContinue).Source
if (-not $cmake) {
  $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
  if (Test-Path $vswhere) {
    $vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    $candidate = "$vs\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
    if ($vs -and (Test-Path $candidate)) { $cmake = $candidate }
  }
}
if (-not $cmake) { Fail "CMake non trovato: installa Visual Studio 2022 con 'Sviluppo di applicazioni desktop con C++'" }

$version = (Select-String -Path "CMakeLists.txt" -Pattern 'project\(singularity VERSION ([0-9.]+)').Matches[0].Groups[1].Value
Write-Host "Singularity $version" -ForegroundColor Green

if ($Setup) {
  Step "Qt 6.8.3 (MSVC 2022 64-bit)"
  if (Test-Path "$Qt\bin\windeployqt.exe") { Write-Host "c'è già: $Qt" } else {
    if (-not (Get-Command python -ErrorAction SilentlyContinue)) { Fail "Python non trovato nel PATH: installalo da python.org spuntando 'Add to PATH'" }
    python -m pip install --quiet --upgrade aqtinstall
    if ($LASTEXITCODE -ne 0) { Fail "pip non è riuscito a installare aqtinstall" }
    python -m aqt install-qt windows desktop 6.8.3 win64_msvc2022_64 -O (Split-Path (Split-Path $Qt))
    if ($LASTEXITCODE -ne 0) { Fail "l'installazione di Qt non è riuscita" }
  }
}
if (-not (Test-Path "$Qt\bin\windeployqt.exe")) { Fail "Qt non trovato in $Qt (lancia con -Setup, o indica -Qt <cartella del kit>)" }

Step "Configurazione e compilazione"
& $cmake -S . -B out -A x64 -DCMAKE_PREFIX_PATH="$Qt"
if ($LASTEXITCODE -ne 0) { Fail "configurazione non riuscita" }
& $cmake --build out --config RelWithDebInfo --parallel
if ($LASTEXITCODE -ne 0) { Fail "compilazione non riuscita" }

Step "Test del calcolo"
.\out\RelWithDebInfo\sing-tests.exe
if ($LASTEXITCODE -ne 0) { Fail "i test non passano" }

Step "Pacchetto"
$pkg = "Singularity-windows"
if (Test-Path $pkg) { Remove-Item -Recurse -Force $pkg }
New-Item -ItemType Directory $pkg | Out-Null
Copy-Item out\RelWithDebInfo\Singularity.exe $pkg
& "$Qt\bin\windeployqt.exe" --release --translations "it,fr,de,es,pl" "$pkg\Singularity.exe"
if ($LASTEXITCODE -ne 0) { Fail "windeployqt non riuscito" }
foreach ($dll in "vcruntime140.dll", "vcruntime140_1.dll", "msvcp140.dll", "msvcp140_1.dll", "msvcp140_2.dll") {
  if ((Test-Path "C:\Windows\System32\$dll") -and -not (Test-Path "$pkg\$dll")) { Copy-Item "C:\Windows\System32\$dll" $pkg }
}

Step "Il pacchetto da solo (dimostrazione senza finestra)"
$shots = "$PWD\check-shots"
if (Test-Path $shots) { Remove-Item -Recurse -Force $shots }
$saved = $env:PATH
$env:PATH = "C:\Windows\System32;C:\Windows"
$env:QT_QPA_PLATFORM = "offscreen"
& ".\$pkg\Singularity.exe" --demo-shots $shots "$PWD\tests\data" | Out-Host
$env:PATH = $saved
Remove-Item Env:\QT_QPA_PLATFORM
if (-not (Test-Path "$shots\7-butler-volmer.png")) { Fail "il programma impacchettato non ha completato la dimostrazione" }
Remove-Item -Recurse -Force $shots
if (Test-Path "$pkg\debug") { Remove-Item -Recurse -Force "$pkg\debug" }

$zip = "Singularity-v$version-windows.zip"
if (Test-Path $zip) { Remove-Item $zip }
Compress-Archive -Path $pkg -DestinationPath $zip
Write-Host ""
Write-Host ("Fatto: {0} ({1:N1} MB)" -f $zip, ((Get-Item $zip).Length / 1MB)) -ForegroundColor Green
