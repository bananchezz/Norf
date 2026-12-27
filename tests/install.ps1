#Requires -Version 5.0
[CmdletBinding()]
param([Parameter(Mandatory = $true)][string]$Binary)

$ErrorActionPreference = 'Stop'
$temp = Join-Path ([IO.Path]::GetTempPath()) ('norf test ' + [guid]::NewGuid().ToString('N'))
$oldLocal = $env:LOCALAPPDATA
$oldPath = $env:Path
[void][IO.Directory]::CreateDirectory($temp)
try {
    $installer = Join-Path $temp 'install.ps1'
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot '..\install.ps1') -Destination $installer
    $usage = . $installer -Help
    if ($usage -notmatch 'NoPath') { throw 'Missing help text.' }

    # Test the PATH transformation in memory. All installs below use -NoPath.
    $env:LOCALAPPDATA = Join-Path $temp 'Local data'
    $bin = Join-Path $env:LOCALAPPDATA 'Norf\bin'
    $before = '%USERPROFILE%\Tools;C:\Program Files\Another Tool'
    $after = Add-NorfPathEntry $before $bin
    if ($after -cne "$before;$bin") { throw 'Existing PATH entries changed.' }
    foreach ($p in @($after, ($before + ';"%LOCALAPPDATA%\NORF\BIN\"'))) {
        if ((Add-NorfPathEntry $p $bin) -cne $p) { throw 'Duplicate PATH entry.' }
    }
    if ((Add-NorfPathEntry '' $bin) -cne $bin) { throw 'Empty PATH failed.' }

    $missing = $false
    try { & $installer -NoPath } catch { $missing = $_.Exception.Message -like 'Missing *' }
    if (!$missing) { throw 'Expected an error for a missing executable.' }
    Copy-Item -LiteralPath $Binary -Destination (Join-Path $temp 'norf.exe')
    foreach ($dll in 'libcurl-x64.dll', 'sqlite3.dll') {
        Copy-Item -LiteralPath (Join-Path (Split-Path -Parent $Binary) $dll) -Destination $temp
    }
    foreach ($tool in 'norf-pkg', 'norf-pkg.cmd') {
        Copy-Item -LiteralPath (Join-Path $PSScriptRoot "..\$tool") -Destination $temp
    }
    & $installer -NoPath
    foreach ($tool in 'norf-pkg', 'norf-pkg.cmd', 'libcurl-x64.dll', 'sqlite3.dll') {
        if (!(Test-Path -LiteralPath (Join-Path $bin $tool))) { throw "Missing $tool" }
    }
    $exe = Join-Path $bin 'norf.exe'
    $version = & $exe --version
    if ($LASTEXITCODE -ne 0 -or $version -notmatch '^Norf ') { throw 'Default installation failed.' }

    $custom = Join-Path $temp 'Custom prefix'
    $target = Join-Path $custom 'bin\norf.exe'
    [void][IO.Directory]::CreateDirectory((Split-Path -Parent $target))
    [IO.File]::WriteAllText($target, 'old executable')
    & $installer -Prefix $custom -NoPath
    & $installer -Prefix $custom -NoPath
    if ((Get-FileHash -LiteralPath $target).Hash -ne (Get-FileHash -LiteralPath $Binary).Hash) {
        throw 'Upgrade did not install the packaged executable.'
    }
    if ($env:Path -cne $oldPath) { throw '-NoPath changed the process PATH.' }
    Write-Output 'Windows installer tests passed.'
} finally {
    $env:LOCALAPPDATA = $oldLocal
    $env:Path = $oldPath
    Remove-Item -LiteralPath $temp -Recurse -Force
}
