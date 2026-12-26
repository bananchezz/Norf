#Requires -Version 5.0
[CmdletBinding()]
param(
    [ValidateNotNullOrEmpty()][string]$Prefix,
    [switch]$NoPath,
    [switch]$Help
)

# Preserve the original spelling, order, and environment variable references.
function Add-NorfPathEntry([string]$PathValue, [string]$Directory) {
    foreach ($entry in ($PathValue -split ';')) {
        $expanded = [Environment]::ExpandEnvironmentVariables($entry.Trim().Trim('"'))
        if ($expanded.Replace('/', '\').TrimEnd('\') -ieq $Directory.TrimEnd('\')) {
            return $PathValue
        }
    }
    if ($PathValue -and !$PathValue.EndsWith(';')) { $PathValue += ';' }
    return $PathValue + $Directory
}

if ($Help) {
    Write-Output @'
Usage: .\install.ps1 [-Prefix DIRECTORY] [-NoPath] [-Help]
Install or update the adjacent norf.exe for the current Windows user.
  -Prefix DIRECTORY  Install in DIRECTORY\bin (default: %LOCALAPPDATA%\Norf\bin).
  -NoPath            Leave PATH unchanged.
  -Help              Print these instructions and exit.
Administrator access is not needed. Reopen your terminal after installation.
'@
    return
}

$ErrorActionPreference = 'Stop'
if ($env:OS -ne 'Windows_NT') { throw 'This installer requires Windows.' }

$source = Join-Path $PSScriptRoot 'norf.exe'
if (![IO.File]::Exists($source)) { throw "Missing $source. Extract the complete Windows archive first." }
if (!$Prefix) {
    if (!$env:LOCALAPPDATA) { throw 'LOCALAPPDATA is missing. Specify -Prefix DIRECTORY.' }
    $Prefix = Join-Path $env:LOCALAPPDATA 'Norf'
}
$provider = $null
$drive = $null
$root = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath(
    $Prefix, [ref]$provider, [ref]$drive)
if ($provider.Name -ne 'FileSystem') { throw 'Choose a filesystem directory for -Prefix.' }
$bin = [IO.Path]::Combine($root, 'bin')
$target = [IO.Path]::Combine($bin, 'norf.exe')
if (!$NoPath -and $bin.Contains(';')) {
    throw 'PATH entries cannot contain semicolons. Choose another -Prefix or use -NoPath.'
}

[void][IO.Directory]::CreateDirectory($bin)
if ([IO.Directory]::Exists($target)) { throw "A directory already exists at $target." }

# Stage on the destination volume. A failed copy must not truncate an older installation.
if ($source -ine $target) {
    $stage = [IO.Path]::Combine($bin, [IO.Path]::GetRandomFileName())
    try {
        [IO.File]::Copy($source, $stage)
        if ([IO.File]::Exists($target)) {
            [IO.File]::Replace($stage, $target, [NullString]::Value)
        } else {
            [IO.File]::Move($stage, $target)
        }
    } catch {
        throw "Cannot install $target. Close running Norf processes and check write permissions. $($_.Exception.Message)"
    } finally {
        if ([IO.File]::Exists($stage)) { [IO.File]::Delete($stage) }
    }
}
foreach ($helper in @('norf-pkg','norf-pkg.cmd','libcurl-x64.dll','sqlite3.dll')) {
    $from = Join-Path $PSScriptRoot $helper
    $to = Join-Path $bin $helper
    if ([IO.File]::Exists($from) -and $from -ine $to) {
        if ([IO.File]::Exists($to) -and ([IO.File]::GetAttributes($to) -band [IO.FileAttributes]::ReparsePoint)) {
            throw "Refusing to replace a link at $to"
        }
        [IO.File]::Copy($from, $to, $true)
    }
}
Write-Output "Installed $target"
if ($NoPath) { return }

# Read the unexpanded, per-user value. Writing the process PATH here would
# duplicate machine entries and could flatten variables such as %USERPROFILE%.
$key = [Microsoft.Win32.Registry]::CurrentUser.CreateSubKey('Environment')
try {
    $original = $key.GetValue('Path', $null, [Microsoft.Win32.RegistryValueOptions]::DoNotExpandEnvironmentNames)
    $kind = [Microsoft.Win32.RegistryValueKind]::ExpandString
    if ($null -ne $original) {
        $kind = $key.GetValueKind('Path')
        if ($kind -notin @('String', 'ExpandString')) { throw 'Unexpected PATH type. User PATH left unchanged.' }
    }
    $updated = Add-NorfPathEntry $original $bin
    if ($updated.Length -gt 32766) { throw 'User PATH is too long. PATH left unchanged.' }
    if ($updated -cne $original) { $key.SetValue('Path', $updated, $kind) }
} finally {
    $key.Dispose()
}

# Tell Explorer to refresh the environment for newly opened terminals.
if ($updated -cne $original) {
    try {
        if (!('Norf.Setup' -as [type])) {
            Add-Type -Namespace Norf -Name Setup -MemberDefinition @'
[System.Runtime.InteropServices.DllImport("user32.dll", CharSet = System.Runtime.InteropServices.CharSet.Unicode)]
public static extern System.IntPtr SendMessageTimeout(System.IntPtr hwnd, uint msg,
    System.UIntPtr wp, string lp, uint flags, uint timeout, out System.UIntPtr result);
'@
        }
        $result = [UIntPtr]::Zero
        $sent = [Norf.Setup]::SendMessageTimeout([IntPtr]65535, 26, [UIntPtr]::Zero,
            'Environment', 2, 2000, [ref]$result)
        if ($sent -eq [IntPtr]::Zero) { throw 'Environment broadcast timed out.' }
    } catch {
        Write-Warning 'User PATH was updated. Sign out and back in if your terminal cannot find Norf.'
    }
}
$env:Path = Add-NorfPathEntry $env:Path $bin
Write-Output 'Reopen your terminal and run: norf --version'
