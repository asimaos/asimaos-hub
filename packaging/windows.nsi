; Asima Hub's installer for Windows 10 and 11 (packaging/windows.sh runs makensis with VERSION, SRC
; and OUTFILE): the program in Program Files, a Start menu entry, and an uninstaller that Windows'
; "Installed apps" lists.
Unicode true
!include "MUI2.nsh"

Name "Asima Hub"
OutFile "${OUTFILE}"
InstallDir "$PROGRAMFILES64\Asima Hub"
RequestExecutionLevel admin
SetCompressor /SOLID lzma
!define UNINSTALL "Software\Microsoft\Windows\CurrentVersion\Uninstall\AsimaHub"

!define MUI_ICON "${SRC}\..\hub.ico"
!define MUI_UNICON "${SRC}\..\hub.ico"
!define MUI_FINISHPAGE_RUN "$INSTDIR\bin\asimaos-hub.exe"
!insertmacro MUI_PAGE_LICENSE "${SRC}\LICENSE.txt"
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English"

Section "Asima Hub"
    SetShellVarContext all
    SetOutPath "$INSTDIR"
    File /r "${SRC}\*.*"
    CreateShortCut "$SMPROGRAMS\Asima Hub.lnk" "$INSTDIR\bin\asimaos-hub.exe"
    WriteUninstaller "$INSTDIR\Uninstall Asima Hub.exe"
    WriteRegStr HKLM "${UNINSTALL}" "DisplayName" "Asima Hub"
    WriteRegStr HKLM "${UNINSTALL}" "DisplayVersion" "${VERSION}"
    WriteRegStr HKLM "${UNINSTALL}" "Publisher" "The Asima OS project"
    WriteRegStr HKLM "${UNINSTALL}" "DisplayIcon" "$INSTDIR\bin\asimaos-hub.exe"
    WriteRegStr HKLM "${UNINSTALL}" "UninstallString" '"$INSTDIR\Uninstall Asima Hub.exe"'
    WriteRegStr HKLM "${UNINSTALL}" "URLInfoAbout" "https://asimaos.pages.dev/"
    WriteRegDWORD HKLM "${UNINSTALL}" "NoModify" 1
    WriteRegDWORD HKLM "${UNINSTALL}" "NoRepair" 1
SectionEnd

Section "Uninstall"
    SetShellVarContext all
    Delete "$SMPROGRAMS\Asima Hub.lnk"
    RMDir /r "$INSTDIR"
    DeleteRegKey HKLM "${UNINSTALL}"
SectionEnd
