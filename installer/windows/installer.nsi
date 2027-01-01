; Windows installer. Made by package.py, which passes PAYLOAD, OUTPUT, VERSION and ICON.
; For the one person who runs it, without administrator rights, and without questions.
Unicode true
Name "Suit Yourself"
OutFile "${OUTPUT}"
InstallDir "$LOCALAPPDATA\Programs\Suit Yourself"
RequestExecutionLevel user
!ifdef QUICK
  SetCompressor zlib
!else
  SetCompressor /SOLID lzma
  SetCompressorDictSize 64
!endif
Icon "${ICON}"
UninstallIcon "${ICON}"
; The buttons and the bar of the Windows it runs on, and sharp text on scaled screens.
XPStyle on
ManifestDPIAware true
BrandingText "Suit Yourself ${VERSION}"
AutoCloseWindow true
ShowInstDetails nevershow
ShowUninstDetails nevershow
SubCaption 3 " "
VIProductVersion "${VERSION}.0"
VIAddVersionKey "ProductName" "Suit Yourself"
VIAddVersionKey "FileDescription" "Suit Yourself installer"
VIAddVersionKey "FileVersion" "${VERSION}"
VIAddVersionKey "ProductVersion" "${VERSION}"
VIAddVersionKey "LegalCopyright" "GPL-3.0"
!define UNINSTALL "Software\Microsoft\Windows\CurrentVersion\Uninstall\Suit Yourself"
!define LINKS "Software\Classes\suit-yourself"
!include LogicLib.nsh
!include WinVer.nsh
!include x64.nsh

Page instfiles
UninstPage uninstConfirm
UninstPage instfiles

Function .onInit
  ${IfNot} ${AtLeastWin10}
  ${OrIfNot} ${RunningX64}
    MessageBox MB_ICONSTOP "Suit Yourself needs Windows 10 or newer, 64-bit."
    Abort
  ${EndIf}
  ; Always this folder, because an update replaces everything in it.
  StrCpy $INSTDIR "$LOCALAPPDATA\Programs\Suit Yourself"
FunctionEnd

Section
  ; A folder with a running program in it can't be renamed.
  again:
  RMDir /r "$INSTDIR.old"
  ${If} ${FileExists} "$INSTDIR\*.*"
    ClearErrors
    Rename "$INSTDIR" "$INSTDIR.old"
    ${If} ${Errors}
      MessageBox MB_RETRYCANCEL|MB_ICONEXCLAMATION "Suit Yourself is still running. Close it, and then choose Retry." /SD IDCANCEL IDRETRY again
      Abort
    ${EndIf}
  ${EndIf}
  SetDetailsPrint textonly
  DetailPrint "Installing. Setup opens by itself in a moment."
  SetDetailsPrint none    ; not the name of each file
  SetOutPath "$INSTDIR"
  File /r "${PAYLOAD}/*"
  RMDir /r "$INSTDIR.old"
  WriteUninstaller "$INSTDIR\Uninstall.exe"
  CreateShortcut "$SMPROGRAMS\Suit Yourself.lnk" "$INSTDIR\Suit Yourself.exe"
  CreateShortcut "$DESKTOP\Suit Yourself.lnk" "$INSTDIR\Suit Yourself.exe"
  WriteRegStr HKCU "${UNINSTALL}" "DisplayName" "Suit Yourself"
  WriteRegStr HKCU "${UNINSTALL}" "DisplayVersion" "${VERSION}"
  WriteRegStr HKCU "${UNINSTALL}" "DisplayIcon" "$INSTDIR\Suit Yourself.exe"
  WriteRegStr HKCU "${UNINSTALL}" "InstallLocation" "$INSTDIR"
  WriteRegStr HKCU "${UNINSTALL}" "UninstallString" '"$INSTDIR\Uninstall.exe"'
  WriteRegDWORD HKCU "${UNINSTALL}" "NoModify" 1
  WriteRegDWORD HKCU "${UNINSTALL}" "NoRepair" 1
  ; Links such as suit-yourself://join/ABC234, which open a room for online play.
  WriteRegStr HKCU "${LINKS}" "" "URL:Suit Yourself"
  WriteRegStr HKCU "${LINKS}" "URL Protocol" ""
  WriteRegStr HKCU "${LINKS}\DefaultIcon" "" "$INSTDIR\Suit Yourself.exe"
  WriteRegStr HKCU "${LINKS}\shell\open\command" "" '"$INSTDIR\Suit Yourself.exe" --link "%1"'
SectionEnd

Function .onInstSuccess
  IfSilent +2
  Exec '"$INSTDIR\Suit Yourself.exe"'
FunctionEnd

Section un.Install
  ; Fixed paths only, never $INSTDIR from outside, because whole folders are deleted here.
  StrCpy $0 "$LOCALAPPDATA\Programs\Suit Yourself"
  StrCpy $1 "$LOCALAPPDATA\Suit Yourself"
  RMDir /r "$0\kit"
  RMDir /r "$0\python"
  RMDir /r "$0\app"
  Delete "$0\Suit Yourself.exe"
  Delete "$0\LICENSE.txt"
  Delete "$0\Uninstall.exe"
  RMDir "$0"
  Delete "$SMPROGRAMS\Suit Yourself.lnk"
  Delete "$DESKTOP\Suit Yourself.lnk"
  DeleteRegKey HKCU "${UNINSTALL}"
  DeleteRegKey HKCU "${LINKS}"
  RMDir /r "$1\game"
  RMDir /r "$1\work"
  RMDir /r "$1\disc"
  RMDir /r "$1\disc.new"
  Delete "$1\setup.json"
  Delete "$1\setup.log"
  Delete "$1\setup.open"
  ${If} ${FileExists} "$1\UserData\*.*"
    MessageBox MB_YESNO|MB_ICONQUESTION|MB_DEFBUTTON2 "Do you also want to delete your saved games, boards, mods and settings?$\n$\nChoose No to keep them for when you install Suit Yourself again." /SD IDNO IDNO keep
    RMDir /r "$1\UserData"
    keep:
  ${EndIf}
  ${IfNot} ${FileExists} "$1\UserData\*.*"
    Delete "$1\portable.txt"
    RMDir "$1"
  ${EndIf}
SectionEnd
