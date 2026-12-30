#Requires -RunAsAdministrator

Function Info($msg) {
  Write-Host -ForegroundColor DarkGreen "`nINFO: $msg`n"
}

Function Error($msg) {
  Write-Host -ForegroundColor Red "`n`nERROR: $msg"
  exit 1
}

Function CheckReturnCodeOfPreviousCommand($msg) {
  if ($LASTEXITCODE -ne 0) {
    Error "${msg}. Error code: $LASTEXITCODE"
  }
}

Function GetVersion() {
  try { $tag = git -C $PSScriptRoot describe --exact-match --tags HEAD 2> $null } catch { $tag = $null }
  if (-not $tag) {
    Info "The commit is not tagged. Use 'v0.0' as a tag instead"
    $tag = "v0.0"
  }

  return $tag.Substring(1)
}

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"
$ProgressPreference = "SilentlyContinue"

$root = Resolve-Path $PSScriptRoot
$buildDir = "$root/build/x64-Release"
$installerVersion = GetVersion

Info "InstallerVersion: '$installerVersion'"

Info "Open Visual Studio Developer PowerShell"
$vswhereCommand = Get-Command -Name "${Env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$installationPath = & $vswhereCommand -prerelease -latest -property installationPath
& "$installationPath\Common7\Tools\Launch-VsDevShell.ps1" -Arch x64 -HostArch x64 -SkipAutomaticLocation

Info "Build project"
cmake -S $root `
      -B $buildDir `
      -G Ninja `
      -D CMAKE_BUILD_TYPE=Release `
      -D INSTALLER_VERSION=$installerVersion
CheckReturnCodeOfPreviousCommand "cmake cache failed"

Info "Cmake build"
cmake --build $buildDir
CheckReturnCodeOfPreviousCommand "cmake build failed"

Info "Uninstall the existing 'DOpusScriptingExtensions.FileLockingInfoProvider'"
Info "Search if 'DOpusScriptingExtensions.FileLockingInfoProvider' is installed"
$app = Get-CimInstance Win32_Product -Filter "Name = 'DOpusScriptingExtensions.FileLockingInfoProvider'"
if ($app) {
  Info "Uninstall existing 'DOpusScriptingExtensions.FileLockingInfoProvider' installation"
  Invoke-CimMethod -InputObject $app -MethodName Uninstall
}

$installerPath = Resolve-Path "$buildDir/DOpusScriptingExtensions.FileLockingInfoProvider.Installer.msi"
Info "Install $installerPath"
$msiexecProcess = Start-Process -FilePath "msiexec.exe" `
                                -ArgumentList @("/i", $installerPath,
                                                "/norestart",
                                                "/L*v", "$buildDir/Installer.log") `
                                -Wait `
                                -PassThru
if ($msiexecProcess.ExitCode -ne 0) {
  Error "installation failed"
}

Info "Run unit tests"
& "$buildDir/UnitTest.exe"
CheckReturnCodeOfPreviousCommand "unit tests failed"

Info "Run tests"
cscript "$root/src/Test/test.js"
CheckReturnCodeOfPreviousCommand "tests failed"

Info "Create installer zip archive"
Compress-Archive -Force -Path "$buildDir/DOpusScriptingExtensions.FileLockingInfoProvider.Installer.msi" -DestinationPath "$buildDir/DOpusScriptingExtensions.FileLockingInfoProvider.Installer.zip"
