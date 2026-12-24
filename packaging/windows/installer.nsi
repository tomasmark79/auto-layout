!include "MUI2.nsh"

!ifndef APP_VERSION
  !define APP_VERSION "0.0.1"
!endif
!ifndef STAGE_DIR
  !define STAGE_DIR "..\..\build\package-windows-installer\stage"
!endif
!ifndef OUT_FILE
  !define OUT_FILE "..\..\build\AutoLayout-${APP_VERSION}-Setup.exe"
!endif

Unicode true
SetCompressor /SOLID lzma
RequestExecutionLevel user

Name "AutoLayout ${APP_VERSION}"
OutFile "${OUT_FILE}"
InstallDir "$LOCALAPPDATA\AutoLayout"
InstallDirRegKey HKCU "Software\AutoLayout" "InstallDir"

!define MUI_ABORTWARNING
!define MUI_FINISHPAGE_RUN "$INSTDIR\auto-layout.exe"
!define MUI_FINISHPAGE_RUN_PARAMETERS "--auto-windows --tray"
!define MUI_FINISHPAGE_RUN_TEXT "Launch AutoLayout now (system tray)"

!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_COMPONENTS
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH

!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES

!insertmacro MUI_LANGUAGE "English"

Section "AutoLayout (required)" SecCore
  SectionIn RO
  SetOutPath "$INSTDIR"

  File "${STAGE_DIR}\auto-layout.exe"
  File /r "${STAGE_DIR}\assets"

  WriteRegStr HKCU "Software\AutoLayout" "InstallDir" "$INSTDIR"
  WriteUninstaller "$INSTDIR\Uninstall.exe"

  WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\AutoLayout" \
    "DisplayName" "AutoLayout"
  WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\AutoLayout" \
    "DisplayVersion" "${APP_VERSION}"
  WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\AutoLayout" \
    "UninstallString" '"$INSTDIR\Uninstall.exe"'
  WriteRegDWORD HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\AutoLayout" \
    "NoModify" 1
  WriteRegDWORD HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\AutoLayout" \
    "NoRepair" 1

  CreateDirectory "$SMPROGRAMS\AutoLayout"
  CreateShortcut "$SMPROGRAMS\AutoLayout\AutoLayout.lnk" "$INSTDIR\auto-layout.exe" "--auto-windows --tray"
  CreateShortcut "$SMPROGRAMS\AutoLayout\AutoLayout (Shadow Mode).lnk" "$INSTDIR\auto-layout.exe" "--shadow-windows"
  CreateShortcut "$SMPROGRAMS\AutoLayout\Uninstall AutoLayout.lnk" "$INSTDIR\Uninstall.exe"
SectionEnd

Section "Start automatically on Windows login" SecStartup
  WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Run" "AutoLayout" \
    '"$INSTDIR\auto-layout.exe" --auto-windows --tray'
SectionEnd

!insertmacro MUI_FUNCTION_DESCRIPTION_BEGIN
  !insertmacro MUI_DESCRIPTION_TEXT ${SecCore} \
    "Installs AutoLayout, offline Czech/English dictionaries (~5.16M entries), and the czenglish layout profile."
  !insertmacro MUI_DESCRIPTION_TEXT ${SecStartup} \
    "Starts AutoLayout automatically in the system tray when you sign in to Windows."
!insertmacro MUI_FUNCTION_DESCRIPTION_END

Section "Uninstall"
  DeleteRegValue HKCU "Software\Microsoft\Windows\CurrentVersion\Run" "AutoLayout"
  DeleteRegKey HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\AutoLayout"
  DeleteRegKey HKCU "Software\AutoLayout"

  RMDir /r "$SMPROGRAMS\AutoLayout"
  RMDir /r "$INSTDIR\assets"
  Delete "$INSTDIR\auto-layout.exe"
  Delete "$INSTDIR\Uninstall.exe"
  RMDir "$INSTDIR"
SectionEnd
