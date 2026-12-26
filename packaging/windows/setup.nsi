Unicode true
RequestExecutionLevel user
!include "MUI2.nsh"
!include "LogicLib.nsh"
!include "x64.nsh"
!include "WinMessages.nsh"

!define APPKEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\Norf"
Name "Norf ${VERSION}"
OutFile "${OUTPUT}"
InstallDir "$LOCALAPPDATA\Norf"
ShowInstDetails show
SetCompressor /SOLID lzma
VIProductVersion "${VERSION}.0"
VIAddVersionKey "ProductName" "Norf"
VIAddVersionKey "ProductVersion" "${VERSION}"
VIAddVersionKey "FileVersion" "${VERSION}"
VIAddVersionKey "FileDescription" "Norf setup"
VIAddVersionKey "LegalCopyright" "Norf contributors"

!define MUI_ABORTWARNING
!define MUI_WELCOMEPAGE_TEXT "Install or update Norf for your account. Setup places Norf in $LOCALAPPDATA\Norf\bin and adds the directory to your user PATH. Close running Norf applications first."
!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_LICENSE "${INPUT}/LICENSE"
!insertmacro MUI_PAGE_INSTFILES
!define MUI_FINISHPAGE_TEXT "Open a new terminal and run norf --version. In a folder containing a Norf program, run norf main.norf."
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English"

Var UserPath
Var BinPath
Var EntryStart
Var EntryEnd
Var Found
Var PathType

; Work with the unexpanded user value. Do not copy the machine PATH into HKCU.
; Abort if NSIS cannot fit it rather than silently truncating other entries.
!macro PathFunctions prefix
Function ${prefix}InspectPath
    StrCpy $BinPath "$INSTDIR\bin"
    StrCpy $PathType 2
    ClearErrors
    ReadRegStr $UserPath HKCU "Environment" "Path"
    ${If} ${Errors}
        StrCpy $0 0
        scan:
        ClearErrors
        EnumRegValue $1 HKCU "Environment" $0
        IfErrors absent
        StrCmp $1 "Path" fail
        IntOp $0 $0 + 1
        Goto scan
        fail:
        MessageBox MB_ICONSTOP "User PATH cannot be read safely. Use the portable archive instead." /SD IDOK
        Abort
        absent:
        StrCpy $UserPath ""
    ${Else}
        System::Call 'advapi32::RegOpenKeyExW(p 0x80000001,w "Environment",i 0,i 1,*p .r0)i.r1'
        StrCmp $1 0 +2
        Abort
        System::Call 'advapi32::RegQueryValueExW(p r0,w "Path",p 0,*i .r1,p 0,p 0)i.r2'
        System::Call 'advapi32::RegCloseKey(p r0)'
        StrCmp $2 0 +2
        Abort
        StrCpy $PathType $1
        StrCmp $PathType 1 +3
        StrCmp $PathType 2 +2
        Abort
    ${EndIf}
    StrCpy $Found 0
    StrCpy $EntryStart 0
    StrCpy $EntryEnd 0
    next:
    StrCpy $0 $UserPath 1 $EntryEnd
    StrCmp $0 "" inspect
    StrCmp $0 ";" inspect
    IntOp $EntryEnd $EntryEnd + 1
    Goto next
    inspect:
    IntOp $1 $EntryEnd - $EntryStart
    StrCpy $2 $UserPath $1 $EntryStart
    ExpandEnvStrings $3 $2
    StrCmp $3 "$BinPath" match
    StrCmp $3 "$BinPath\" match
    StrCmp $3 '"$BinPath"' match
    StrCmp $0 "" done
    IntOp $EntryEnd $EntryEnd + 1
    StrCpy $EntryStart $EntryEnd
    Goto next
    match:
    StrCpy $Found 1
    done:
FunctionEnd

Function ${prefix}SavePath
    ClearErrors
    ${If} $PathType == 1
        WriteRegStr HKCU "Environment" "Path" "$UserPath"
    ${Else}
        WriteRegExpandStr HKCU "Environment" "Path" "$UserPath"
    ${EndIf}
    IfErrors 0 +2
    Abort
    SendMessage ${HWND_BROADCAST} ${WM_SETTINGCHANGE} 0 "STR:Environment" /TIMEOUT=2000
FunctionEnd
!macroend
!insertmacro PathFunctions ""
!insertmacro PathFunctions "un."

Function .onInit
    ${IfNot} ${RunningX64}
        MessageBox MB_ICONSTOP "Norf requires 64-bit Windows." /SD IDOK
        Abort
    ${EndIf}
    SetRegView 64
    StrCpy $INSTDIR "$LOCALAPPDATA\Norf"
FunctionEnd

Section
    Call InspectPath
    ${If} $Found == 0
        StrLen $0 $UserPath
        StrLen $1 $BinPath
        IntOp $0 $0 + $1
        IntOp $0 $0 + 2
        ${If} $0 >= ${NSIS_MAX_STRLEN}
            MessageBox MB_ICONSTOP "User PATH is too long for setup. Use install.ps1 from the portable archive." /SD IDOK
            Abort
        ${EndIf}
    ${EndIf}
    SetOutPath "$INSTDIR\bin"
    File "${INPUT}/norf.exe"
    File "${INPUT}/libcurl-x64.dll"
    File "${INPUT}/sqlite3.dll"
    File "${INPUT}/norf-pkg"
    File "${INPUT}/norf-pkg.cmd"
    SetOutPath "$INSTDIR"
    File "${INPUT}/LICENSE"
    File "${NOTICES}"
    WriteUninstaller "$INSTDIR\Uninstall.exe"
    WriteRegStr HKCU "${APPKEY}" "DisplayName" "Norf"
    WriteRegStr HKCU "${APPKEY}" "DisplayVersion" "${VERSION}"
    WriteRegStr HKCU "${APPKEY}" "Publisher" "Norf contributors"
    WriteRegStr HKCU "${APPKEY}" "InstallLocation" "$INSTDIR"
    WriteRegStr HKCU "${APPKEY}" "UninstallString" '"$INSTDIR\Uninstall.exe"'
    WriteRegStr HKCU "${APPKEY}" "QuietUninstallString" '"$INSTDIR\Uninstall.exe" /S'
    WriteRegDWORD HKCU "${APPKEY}" "NoModify" 1
    WriteRegDWORD HKCU "${APPKEY}" "NoRepair" 1
    ${If} $Found == 0
        ${If} $UserPath != ""
            StrCpy $UserPath "$UserPath;"
        ${EndIf}
        StrCpy $UserPath "$UserPath$BinPath"
        Call SavePath
        WriteRegDWORD HKCU "${APPKEY}" "AddedToPath" 1
    ${EndIf}
SectionEnd

Section "Uninstall"
    SetRegView 64
    StrCpy $INSTDIR "$LOCALAPPDATA\Norf"
    ReadRegDWORD $0 HKCU "${APPKEY}" "AddedToPath"
    ${If} $0 == 1
        Call un.InspectPath
        ${If} $Found == 1
            ${If} $EntryStart == 0
                StrCpy $0 ""
                IntOp $EntryEnd $EntryEnd + 1
            ${Else}
                IntOp $EntryStart $EntryStart - 1
                StrCpy $0 $UserPath $EntryStart
            ${EndIf}
            StrCpy $1 $UserPath "" $EntryEnd
            StrCpy $UserPath "$0$1"
            Call un.SavePath
        ${EndIf}
    ${EndIf}
    ; Keep any scripts, packages and other files the user placed here.
    Delete "$INSTDIR\bin\norf.exe"
    Delete "$INSTDIR\bin\libcurl-x64.dll"
    Delete "$INSTDIR\bin\sqlite3.dll"
    Delete "$INSTDIR\bin\norf-pkg"
    Delete "$INSTDIR\bin\norf-pkg.cmd"
    Delete "$INSTDIR\LICENSE"
    Delete "$INSTDIR\THIRD_PARTY.txt"
    Delete "$INSTDIR\Uninstall.exe"
    RMDir "$INSTDIR\bin"
    RMDir "$INSTDIR"
    DeleteRegKey HKCU "${APPKEY}"
SectionEnd
