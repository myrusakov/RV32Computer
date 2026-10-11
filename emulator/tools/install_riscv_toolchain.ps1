[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'

$toolVersion = '15.2.0-1'
$archiveName = "xpack-riscv-none-elf-gcc-$toolVersion-win32-x64.zip"
$expectedSha256 = '85ef714dacd273b1dadf4af4892774520ac01915bfa6da816a56e7e41591e09e'
$downloadUrl = "https://github.com/xpack-dev-tools/riscv-none-elf-gcc-xpack/releases/download/v$toolVersion/$archiveName"

$repositoryRoot = [System.IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$toolsDirectory = Join-Path $repositoryRoot '.tools'
$installDirectory = Join-Path $toolsDirectory "xpack-riscv-none-elf-gcc-$toolVersion"
$compilerPath = Join-Path $installDirectory 'bin\riscv-none-elf-g++.exe'
$archivePath = Join-Path $toolsDirectory $archiveName

if (Test-Path -LiteralPath $compilerPath)
{
    Write-Host "RISC-V toolchain is already installed at $installDirectory"
    exit 0
}

New-Item -ItemType Directory -Force -Path $toolsDirectory | Out-Null
Write-Host "Downloading $archiveName (about 444 MiB)..."
Invoke-WebRequest -Uri $downloadUrl -OutFile $archivePath

$actualSha256 = (Get-FileHash -Algorithm SHA256 -LiteralPath $archivePath).Hash.ToLowerInvariant()
if ($actualSha256 -ne $expectedSha256)
{
    Remove-Item -LiteralPath $archivePath -Force
    throw "Toolchain SHA-256 mismatch: expected $expectedSha256, got $actualSha256"
}

Write-Host 'Checksum verified. Extracting toolchain...'
Expand-Archive -LiteralPath $archivePath -DestinationPath $toolsDirectory -Force
Remove-Item -LiteralPath $archivePath -Force

if (-not (Test-Path -LiteralPath $compilerPath))
{
    throw "Toolchain archive did not create the expected compiler: $compilerPath"
}

Write-Host "RISC-V toolchain installed at $installDirectory"
