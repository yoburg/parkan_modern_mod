<#
.SYNOPSIS
  Готовит рабочую копию игры в .\run для запуска и отладки (оригинал .\Parkan не меняется).

  - копирует файлы игры (без инсталлятора и сторонних обёрток);
  - создаёт CD_ROM.CFG: PARKAN.EXE читает из него путь к «компакт-диску»
    (fopen("CD_ROM.CFG") -> fscanf "%s" -> strcat "\"), без него игра завершается
    с сообщением «Невозможно открыть CD_ROM.CFG!». Путь не должен содержать пробелов.
  - НЕ копирует D3D9.dll/dgVoodooCpl.exe: в папке лежит 64-битная сборка dgVoodoo D3D9,
    которая не может загрузиться в 32-битный процесс и игре (DirectDraw) не нужна.
#>
param(
    [string]$Source = (Join-Path $PSScriptRoot "..\Parkan"),
    [string]$Target = (Join-Path $PSScriptRoot "..\run")
)
$ErrorActionPreference = "Stop"
$Source = (Resolve-Path $Source).Path
New-Item -ItemType Directory -Force $Target | Out-Null
$Target = (Resolve-Path $Target).Path

if ($Target -match '\s') { throw "Путь '$Target' содержит пробелы: игра читает CD_ROM.CFG через %s" }

$exclude = @('D3D9.dll', 'dgVoodooCpl.exe', 'SETUP.EXE', 'UNINST.EXE', 'INSTALL.DAT', 'AUTORUN.INF')
Get-ChildItem $Source -File | Where-Object { $exclude -notcontains $_.Name } | ForEach-Object {
    $dst = Join-Path $Target $_.Name
    if (-not (Test-Path $dst) -or (Get-Item $dst).Length -ne $_.Length) {
        Copy-Item $_.FullName $dst
    }
}

# Путь «CD» = сама рабочая папка (игра добавляет завершающий '\')
Set-Content -Path (Join-Path $Target "CD_ROM.CFG") -Value $Target -NoNewline -Encoding ascii
Write-Host "Готово: $Target"
Write-Host "CD_ROM.CFG -> $(Get-Content (Join-Path $Target 'CD_ROM.CFG'))"
