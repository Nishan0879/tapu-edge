; Makes Tapu-Edge-Setup.exe. No administrator rights are necessary.
Unicode true
!ifndef VER
  !error "Use build.sh. It gives the version."
!endif
Name "Tapu Edge"
OutFile "Tapu-Edge-Setup.exe"
InstallDir "$LOCALAPPDATA\Programs\Tapu Edge"
RequestExecutionLevel user
SetCompressor /SOLID lzma
Icon "tapu-edge.ico"
UninstallIcon "tapu-edge.ico"
VIProductVersion "${VER}.0"
VIAddVersionKey "ProductName" "Tapu Edge"
VIAddVersionKey "FileDescription" "Tapu Edge installer"
VIAddVersionKey "FileVersion" "${VER}"
VIAddVersionKey "LegalCopyright" "Nishan Chaulagain, MIT license"
!include LogicLib.nsh
!include FileFunc.nsh
!define UNKEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\TapuEdge"
AutoCloseWindow true
Page instfiles
UninstPage uninstConfirm
UninstPage instfiles

!macro CloseEdge
  ; ask the open program to quit (its own Quit command), then wait for it
  FindWindow $0 "TapuEdgeMain"
  ${If} $0 <> 0
    SendMessage $0 0x0111 202 0 /TIMEOUT=2000
    ${For} $1 1 30
      FindWindow $0 "TapuEdgeMain"
      ${If} $0 = 0
        ${Break}
      ${EndIf}
      Sleep 100
    ${Next}
    Sleep 300
  ${EndIf}
!macroend

Section
  !insertmacro CloseEdge
  SetOutPath $INSTDIR
  ; the closed program can keep its file for a moment
  ${For} $1 1 40
    ClearErrors
    Delete "$INSTDIR\TapuEdge.exe"
    ${IfNot} ${Errors}
      ${Break}
    ${EndIf}
    Sleep 200
  ${Next}
  File "TapuEdge.exe"
  File "LICENSE"
  WriteUninstaller "$INSTDIR\Uninstall.exe"
  CreateShortcut "$SMPROGRAMS\Tapu Edge.lnk" "$INSTDIR\TapuEdge.exe"
  ; if it already starts with Windows, start this copy
  ReadRegStr $0 HKCU "Software\Microsoft\Windows\CurrentVersion\Run" "TapuEdge"
  ${If} $0 != ""
    WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Run" "TapuEdge" '"$INSTDIR\TapuEdge.exe" --hidden'
  ${EndIf}
  WriteRegStr HKCU "${UNKEY}" "DisplayName" "Tapu Edge"
  WriteRegStr HKCU "${UNKEY}" "DisplayVersion" "${VER}"
  WriteRegStr HKCU "${UNKEY}" "Publisher" "Nishan Chaulagain"
  WriteRegStr HKCU "${UNKEY}" "DisplayIcon" "$INSTDIR\TapuEdge.exe"
  WriteRegStr HKCU "${UNKEY}" "UninstallString" '"$INSTDIR\Uninstall.exe"'
  WriteRegStr HKCU "${UNKEY}" "QuietUninstallString" '"$INSTDIR\Uninstall.exe" /S'
  WriteRegDWORD HKCU "${UNKEY}" "NoModify" 1
  WriteRegDWORD HKCU "${UNKEY}" "NoRepair" 1
  ; /UPDATE: Tapu Edge started this installer, so start Tapu Edge again
  ClearErrors
  ${GetParameters} $2
  ${GetOptions} $2 "/UPDATE" $3
  ${IfNot} ${Errors}
    Exec '"$INSTDIR\TapuEdge.exe" --updated'
  ${ElseIfNot} ${Silent}
    Exec '"$INSTDIR\TapuEdge.exe"'
  ${EndIf}
SectionEnd

Section Uninstall
  !insertmacro CloseEdge
  DeleteRegValue HKCU "Software\Microsoft\Windows\CurrentVersion\Run" "TapuEdge"
  DeleteRegKey HKCU "Software\TapuEdge"
  DeleteRegKey HKCU "${UNKEY}"
  Delete "$SMPROGRAMS\Tapu Edge.lnk"
  Delete "$INSTDIR\TapuEdge.exe"
  Delete "$INSTDIR\LICENSE"
  Delete "$INSTDIR\Uninstall.exe"
  RMDir "$INSTDIR"
SectionEnd
