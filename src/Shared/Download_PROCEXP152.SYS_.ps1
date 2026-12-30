param([Parameter(Mandatory = $true)] [string] $BuildDir,
      [Parameter(Mandatory = $true)] [string] $OutputDir)

Write-Host "Run script '$PSCommandPath'"

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"
$ProgressPreference = "SilentlyContinue"

$BuildDir = Resolve-Path $BuildDir
$OutputDir = Resolve-Path $OutputDir

Write-Host "BuildDir='$BuildDir'"
Write-Host "OutputDir='$OutputDir'"

Function DownloadFile($Uri, $OutFile) {
    if (Test-Path $OutFile) { return }
    Write-Host "Download '$Uri' -> '$OutFile'"
    Invoke-WebRequest -Uri $Uri -OutFile $OutFile
}

Function DownloadZipAndUnpack($Uri, $OutFile, $OutDir) {
    if (Test-Path $OutDir) { return }
    DownloadFile -Uri $Uri -OutFile $OutFile
    New-Item -ItemType Directory -Path $OutDir -Force > $null
    Write-Host "Extract '$OutFile' -> '$OutDir'"
    Expand-Archive -Path $OutFile -DestinationPath $OutDir -Force
}

Write-Host "Configure PROCEXP152.SYS file"

# There is no direct link to download PROCEXP152.SYS driver. However, the Handle tool contains it as a resource.
DownloadZipAndUnpack -Uri https://www.nirsoft.net/utils/resourcesextract-x64.zip `
                     -OutFile $BuildDir/resourcesextract-x64.zip `
                     -OutDir $BuildDir/resourcesextract
DownloadZipAndUnpack -Uri https://download.sysinternals.com/files/Handle.zip `
                     -OutFile $BuildDir/Handle.zip `
                     -OutDir $BuildDir/Handle

# ResourcesExtract can fail silently. Don't reuse output from a previous run.
$driver = "$BuildDir\handle64_103_BINRES.bin"
[System.IO.File]::Delete($driver)

# ResourcesExtract is a GUI application and requires backslashes in paths.
$arguments = '/Source "{0}\Handle\handle64.exe" /DestFolder "{0}" /ExtractBinary 1 /FileExistMode 1 /OpenDestFolder 0' -f $BuildDir
$process = Start-Process -FilePath "$BuildDir\resourcesextract\ResourcesExtract.exe" -ArgumentList $arguments -Wait -PassThru
if ($process.ExitCode -ne 0) {
  throw "ResourcesExtract failed. Error code: $($process.ExitCode)"
}

Copy-Item -LiteralPath $driver -Destination "$OutputDir\PROCEXP152.SYS" -Force
