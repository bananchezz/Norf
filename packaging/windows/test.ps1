# Test only on a fresh Windows runner. Never replace an existing Norf installation.
#Requires -Version 5.1
param([Parameter(Mandatory=$true)][string]$Setup)
$ErrorActionPreference = 'Stop'
if ($env:RUNNER_OS -ne 'Windows' -or $env:GITHUB_ACTIONS -ne 'true') {
    throw 'This test requires a disposable Windows CI runner.'
}
$Setup = (Resolve-Path -LiteralPath $Setup).Path
$base = Join-Path $env:LOCALAPPDATA 'Norf'
$bin = Join-Path $base 'bin'
$exe = Join-Path $bin 'norf.exe'
$registration = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\Norf'
if ((Test-Path $base) -or (Test-Path $registration)) { throw 'Existing installation found.' }
$key = [Microsoft.Win32.Registry]::CurrentUser.CreateSubKey('Environment')
function Read-UserPath {
    $key.GetValue('Path', $null, [Microsoft.Win32.RegistryValueOptions]::DoNotExpandEnvironmentNames)
}
function Run-Installer([string]$File) {
    $process = Start-Process -FilePath $File -ArgumentList '/S' -Wait -PassThru
    if ($process.ExitCode -ne 0) { throw "Setup failed with exit code $($process.ExitCode)" }
}
$original = Read-UserPath
if ($null -ne $original) { $kind = $key.GetValueKind('Path') }
try {
    $before = '%USERPROFILE%\Tools;C:\Another folder\' + [char]0x0416
    $key.SetValue('Path', $before, [Microsoft.Win32.RegistryValueKind]::ExpandString)
    foreach ($attempt in 1,2) {
        Run-Installer $Setup
        if ((Read-UserPath) -cne "$before;$bin") { throw 'Unexpected PATH after install or upgrade.' }
        if (!(Test-Path $registration)) { throw 'Missing uninstall registration.' }
        foreach ($file in 'norf.exe','libcurl-x64.dll','sqlite3.dll','norf-pkg.cmd') {
            if (!(Test-Path -LiteralPath (Join-Path $bin $file))) { throw "Missing $file" }
        }
        $version = & $exe --version
        if ($LASTEXITCODE -ne 0 -or $version -ne 'Norf 0.3.0') { throw 'Unexpected version.' }
        $sample = Join-Path $base 'main.norf'
        [IO.File]::WriteAllText($sample,'print(6 * 7)')
        $result = & $exe $sample
        if ($LASTEXITCODE -ne 0 -or $result -ne '42') { throw 'Program failed.' }
    }
    Run-Installer (Join-Path $base 'Uninstall.exe')
    if ((Test-Path $exe) -or (Test-Path $registration)) { throw 'Uninstall incomplete.' }
    if ((Read-UserPath) -cne $before) { throw 'PATH was not restored.' }
    if (!(Test-Path $sample)) { throw 'Uninstaller removed user data.' }
    Write-Output 'Windows setup, PATH, upgrade and removal passed'
} finally {
    if ($null -eq $original) { $key.DeleteValue('Path', $false) }
    else { $key.SetValue('Path', $original, $kind) }
    $key.Dispose()
}
