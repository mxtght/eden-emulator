; SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
; SPDX-License-Identifier: GPL-3.0-or-later

; Installer of the version with Cloud Save Sync. Based on dist/installer.nsi, with its own name,
; folder and registry keys: the official Eden can stay installed next to it.
; Built by scripts/creer_installateur.py.

!ifndef PRODUCT_VERSION
  !error "PRODUCT_VERSION must be defined"
!endif
!ifndef SOURCE_DIR
  !error "SOURCE_DIR must be defined"
!endif
!ifndef OUTPUT
  !error "OUTPUT must be defined"
!endif
!ifndef FILES_LIST
  !error "FILES_LIST must be defined"
!endif
!ifndef REPOSITORY
  !error "REPOSITORY must be defined"
!endif

Unicode true
ManifestDPIAware true
RequestExecutionLevel user

!define PRODUCT_NAME "Eden Cloud Sync"
!define PRODUCT_UNINST_KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\EdenCloudSync"

Name "${PRODUCT_NAME}"
OutFile "${OUTPUT}"
SetCompressor /SOLID lzma
InstallDir "$LOCALAPPDATA\Programs\${PRODUCT_NAME}"
InstallDirRegKey HKCU "${PRODUCT_UNINST_KEY}" "InstallLocation"

!include "MUI2.nsh"
!include "x64.nsh"
!include "WinVer.nsh"
!include "FileFunc.nsh"

!define MUI_ICON "${REPOSITORY}\dist\eden.ico"
!insertmacro MUI_PAGE_LICENSE "${REPOSITORY}\LICENSE.txt"
!insertmacro MUI_PAGE_COMPONENTS
!define MUI_PAGE_CUSTOMFUNCTION_LEAVE CheckFolder
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!define MUI_FINISHPAGE_RUN "$INSTDIR\eden.exe"
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English"
!insertmacro MUI_LANGUAGE "French"

LangString TextWindows ${LANG_ENGLISH} "Windows 11, 64-bit, is required."
LangString TextWindows ${LANG_FRENCH} "Windows 11 (64 bits) est nécessaire."
LangString TextRunning ${LANG_ENGLISH} "Close Eden, then try again."
LangString TextRunning ${LANG_FRENCH} "Fermer Eden, puis réessayer."
LangString TextFolder ${LANG_ENGLISH} "This folder is not empty. Choose another one."
LangString TextFolder ${LANG_FRENCH} "Ce dossier n'est pas vide. En choisir un autre."
LangString TextInstalled ${LANG_ENGLISH} "${PRODUCT_NAME} is already installed in another folder:$\r$\n$1$\r$\n$\r$\nUpdate it there, or uninstall it first."
LangString TextInstalled ${LANG_FRENCH} "${PRODUCT_NAME} est déjà installé dans un autre dossier :$\r$\n$1$\r$\n$\r$\nLe mettre à jour dans ce dossier, ou le désinstaller d'abord."
LangString TextShortcut ${LANG_ENGLISH} "Desktop shortcut"
LangString TextShortcut ${LANG_FRENCH} "Raccourci sur le bureau"

Function .onInit
  ${IfNot} ${RunningX64}
  ${OrIfNot} ${AtLeastWin11}
    MessageBox MB_ICONSTOP "$(TextWindows)" /SD IDOK
    Abort
  ${EndIf}
FunctionEnd

; Removing this version later must not remove another Eden, installed there before.
Function CheckFolder
  ReadRegStr $1 HKCU "${PRODUCT_UNINST_KEY}" "InstallLocation"
  ; Only one can be listed by Windows: the other would stay forgotten on the disk.
  ${If} $1 != ""
  ${AndIf} $1 != $INSTDIR
  ${AndIf} ${FileExists} "$1\uninst.exe"
    MessageBox MB_ICONEXCLAMATION "$(TextInstalled)" /SD IDOK
    Abort
  ${EndIf}
  ${If} $1 != $INSTDIR
  ${AndIf} ${FileExists} "$INSTDIR\*.*"
    FindFirst $0 $2 "$INSTDIR\*.*"
    ${DoWhile} $2 != ""
      ${If} $2 != "."
      ${AndIf} $2 != ".."
        FindClose $0
        MessageBox MB_ICONEXCLAMATION "$(TextFolder)" /SD IDOK
        Abort
      ${EndIf}
      FindNext $0 $2
    ${Loop}
    FindClose $0
  ${EndIf}
FunctionEnd

; A program in use cannot be replaced: ask before touching anything.
!macro WaitUntilClosed PROGRAM
  ${Do}
    ${IfNot} ${FileExists} "$INSTDIR\${PROGRAM}"
      ${ExitDo}
    ${EndIf}
    ClearErrors
    FileOpen $0 "$INSTDIR\${PROGRAM}" a
    ${IfNot} ${Errors}
      FileClose $0
      ${ExitDo}
    ${EndIf}
    MessageBox MB_RETRYCANCEL|MB_ICONEXCLAMATION "$(TextRunning)" /SD IDCANCEL IDRETRY +2
    Abort
  ${Loop}
!macroend

Section "${PRODUCT_NAME}"
  SectionIn RO
  ${If} ${Silent}
    Call CheckFolder
  ${EndIf}
  !insertmacro WaitUntilClosed "eden.exe"
  !insertmacro WaitUntilClosed "eden-cli.exe"
  ; Files the new version no longer has must not stay.
  ${If} ${FileExists} "$INSTDIR\uninst.exe"
    StrCpy $3 0
    ${If} ${FileExists} "$DESKTOP\${PRODUCT_NAME}.lnk"
      StrCpy $3 1
    ${EndIf}
    ExecWait '"$INSTDIR\uninst.exe" /S _?=$INSTDIR'
    ; If the update stops here, this folder must still be accepted.
    WriteRegStr HKCU "${PRODUCT_UNINST_KEY}" "InstallLocation" "$INSTDIR"
    ${If} $3 == 1
      SetOutPath "$INSTDIR"
      CreateShortCut "$DESKTOP\${PRODUCT_NAME}.lnk" "$INSTDIR\eden.exe"
    ${EndIf}
  ${EndIf}
  SetOutPath "$INSTDIR"
  File /r "${SOURCE_DIR}\*"
  WriteUninstaller "$INSTDIR\uninst.exe"
  CreateShortCut "$SMPROGRAMS\${PRODUCT_NAME}.lnk" "$INSTDIR\eden.exe"

  WriteRegStr HKCU "${PRODUCT_UNINST_KEY}" "DisplayName" "${PRODUCT_NAME}"
  WriteRegStr HKCU "${PRODUCT_UNINST_KEY}" "DisplayVersion" "${PRODUCT_VERSION}"
  WriteRegStr HKCU "${PRODUCT_UNINST_KEY}" "UninstallString" '"$INSTDIR\uninst.exe"'
  WriteRegStr HKCU "${PRODUCT_UNINST_KEY}" "QuietUninstallString" '"$INSTDIR\uninst.exe" /S'
  WriteRegStr HKCU "${PRODUCT_UNINST_KEY}" "DisplayIcon" "$INSTDIR\eden.exe"
  WriteRegStr HKCU "${PRODUCT_UNINST_KEY}" "InstallLocation" "$INSTDIR"
  WriteRegDWORD HKCU "${PRODUCT_UNINST_KEY}" "NoModify" 1
  WriteRegDWORD HKCU "${PRODUCT_UNINST_KEY}" "NoRepair" 1
  ${GetSize} "$INSTDIR" "/S=0K" $0 $1 $2
  WriteRegDWORD HKCU "${PRODUCT_UNINST_KEY}" "EstimatedSize" $0
SectionEnd

Section /o "$(TextShortcut)"
  CreateShortCut "$DESKTOP\${PRODUCT_NAME}.lnk" "$INSTDIR\eden.exe"
SectionEnd

; Saves and settings are elsewhere, and never touched. Only the files installed are removed.
Section Uninstall
  !insertmacro WaitUntilClosed "eden.exe"
  !insertmacro WaitUntilClosed "eden-cli.exe"
  !include "${FILES_LIST}"
  Delete "$INSTDIR\uninst.exe"
  RMDir "$INSTDIR"
  Delete "$DESKTOP\${PRODUCT_NAME}.lnk"
  Delete "$SMPROGRAMS\${PRODUCT_NAME}.lnk"
  DeleteRegKey HKCU "${PRODUCT_UNINST_KEY}"
SectionEnd
