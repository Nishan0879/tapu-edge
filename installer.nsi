; Makes Tapu-Edge-Setup.exe. No administrator rights are necessary.
Unicode true
Name "Tapu Edge"
OutFile "Tapu-Edge-Setup.exe"
InstallDir "$LOCALAPPDATA\Programs\Tapu Edge"
RequestExecutionLevel user
SetCompressor /SOLID lzma
Icon "tapu-edge.ico"
UninstallIcon "tapu-edge.ico"
VIProductVersion "0.3.1.0"
VIAddVersionKey "ProductName" "Tapu Edge"
VIAddVersionKey "FileDescription" "Tapu Edge installer"
VIAddVersionKey "FileVersion" "0.3.1"
VIAddVersionKey "LegalCopyright" "Nishan Chaulagain, MIT license"
!include LogicLib.nsh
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
  WriteRegStr HKCU "${UNKEY}" "DisplayVersion" "0.3.1"
  WriteRegStr HKCU "${UNKEY}" "Publisher" "Nishan Chaulagain"
  WriteRegStr HKCU "${UNKEY}" "DisplayIcon" "$INSTDIR\TapuEdge.exe"
  WriteRegStr HKCU "${UNKEY}" "UninstallString" '"$INSTDIR\Uninstall.exe"'
  WriteRegStr HKCU "${UNKEY}" "QuietUninstallString" '"$INSTDIR\Uninstall.exe" /S'
  WriteRegDWORD HKCU "${UNKEY}" "NoModify" 1
  WriteRegDWORD HKCU "${UNKEY}" "NoRepair" 1
  ${IfNot} ${Silent}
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
