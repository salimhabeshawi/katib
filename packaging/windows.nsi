; Installs Katib for the current user, without asking for an administrator.
Unicode true
SetCompressor /SOLID lzma
!include MUI2.nsh
!include FileFunc.nsh
!define KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\Katib"

Name "Katib"
OutFile "${OUTPUT}"
RequestExecutionLevel user
InstallDir "$LOCALAPPDATA\Programs\Katib"
InstallDirRegKey HKCU "${KEY}" "InstallLocation"
VIProductVersion "${VERSION}.0"
VIAddVersionKey "ProductName" "Katib"
VIAddVersionKey "FileDescription" "Katib setup"
VIAddVersionKey "FileVersion" "${VERSION}"
VIAddVersionKey "LegalCopyright" ""

!define MUI_ICON "${ICON}"
!define MUI_UNICON "${ICON}"
!define MUI_FINISHPAGE_RUN "$INSTDIR\katib.exe"
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English"
!insertmacro MUI_LANGUAGE "Arabic"

Function .onInit
  !insertmacro MUI_LANGDLL_DISPLAY
FunctionEnd

; Asks again while the file is in use.
!macro WaitUntilClosed
  ${Do}
    ${IfNot} ${FileExists} "$INSTDIR\katib.exe"
      ${ExitDo}
    ${EndIf}
    ClearErrors
    FileOpen $0 "$INSTDIR\katib.exe" a
    ${IfNot} ${Errors}
      FileClose $0
      ${ExitDo}
    ${EndIf}
    ${If} ${Cmd} `MessageBox MB_RETRYCANCEL|MB_ICONEXCLAMATION "Please close Katib first." /SD IDCANCEL IDCANCEL`
      Abort
    ${EndIf}
  ${Loop}
!macroend

Section
  !insertmacro WaitUntilClosed
  SetOutPath "$INSTDIR"
  File "/oname=katib.exe" "${BINARY}"
  File /r "${LICENCES}"
  WriteUninstaller "$INSTDIR\uninstall.exe"
  CreateShortcut "$SMPROGRAMS\Katib.lnk" "$INSTDIR\katib.exe"

  ; "Open with", without taking over .md files.
  WriteRegStr HKCU "Software\Classes\Applications\katib.exe\shell\open\command" "" '"$INSTDIR\katib.exe" "%1"'
  WriteRegStr HKCU "Software\Classes\Applications\katib.exe\SupportedTypes" ".md" ""
  WriteRegStr HKCU "Software\Classes\Applications\katib.exe\SupportedTypes" ".markdown" ""
  WriteRegStr HKCU "Software\Classes\Katib.md" "" "Markdown"
  WriteRegStr HKCU "Software\Classes\Katib.md\shell\open\command" "" '"$INSTDIR\katib.exe" "%1"'
  WriteRegStr HKCU "Software\Classes\.md\OpenWithProgids" "Katib.md" ""

  WriteRegStr HKCU "${KEY}" "DisplayName" "Katib"
  WriteRegStr HKCU "${KEY}" "DisplayVersion" "${VERSION}"
  WriteRegStr HKCU "${KEY}" "DisplayIcon" "$INSTDIR\katib.exe"
  WriteRegStr HKCU "${KEY}" "Publisher" "Katib"
  WriteRegStr HKCU "${KEY}" "InstallLocation" "$INSTDIR"
  WriteRegStr HKCU "${KEY}" "UninstallString" '"$INSTDIR\uninstall.exe"'
  WriteRegStr HKCU "${KEY}" "QuietUninstallString" '"$INSTDIR\uninstall.exe" /S'
  WriteRegDWORD HKCU "${KEY}" "NoModify" 1
  WriteRegDWORD HKCU "${KEY}" "NoRepair" 1
  ${GetSize} "$INSTDIR" "/S=0K" $0 $1 $2
  WriteRegDWORD HKCU "${KEY}" "EstimatedSize" $0
SectionEnd

; Settings and documents stay. Only files that were installed are removed.
Section "Uninstall"
  !insertmacro WaitUntilClosed
  Delete "$INSTDIR\katib.exe"
  Delete "$INSTDIR\uninstall.exe"
  Delete "$INSTDIR\licences\*.md"
  Delete "$INSTDIR\licences\*.txt"
  Delete "$INSTDIR\licences\*LICENSE*"
  Delete "$INSTDIR\licences\*OFL*"
  RMDir "$INSTDIR\licences"
  RMDir "$INSTDIR"
  Delete "$SMPROGRAMS\Katib.lnk"
  DeleteRegKey HKCU "Software\Classes\Applications\katib.exe"
  DeleteRegKey HKCU "Software\Classes\Katib.md"
  DeleteRegValue HKCU "Software\Classes\.md\OpenWithProgids" "Katib.md"
  DeleteRegKey HKCU "${KEY}"
SectionEnd
