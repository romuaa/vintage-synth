# Windows rows (the step runs with shell: pwsh): put the Visual Studio developer environment into the
# environment of the later steps. Ninja + cl.exe needs it. Uses the newest installed Visual Studio (never a
# hardcoded version); its bundled Ninja comes onto PATH with it.
#
# Environment: MSVC_ARCH = x64 | arm64 (the matrix row's msvc_arch); GITHUB_ENV (set by GitHub Actions).
$vs = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -property installationPath
Write-Host "Visual Studio: $vs"
cmd /c "`"$vs\VC\Auxiliary\Build\vcvarsall.bat`" $env:MSVC_ARCH >nul && set" | ForEach-Object {
  if ($_ -match '^([^=]+)=(.*)$') { "$($Matches[1])=$($Matches[2])" | Out-File $env:GITHUB_ENV -Append -Encoding utf8 }
}
