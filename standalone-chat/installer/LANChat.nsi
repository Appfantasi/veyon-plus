Unicode true
!include "MUI2.nsh"
!include "LogicLib.nsh"

!ifndef STAGING_DIR
  !error "STAGING_DIR must point to the prepared Windows x64 package directory"
!endif

!define APP_NAME "LAN Chat"
!define APP_VERSION "0.2.0"
!define APP_PUBLISHER "Appfantasi"
!define UNINSTALL_KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\LANChat"

Name "${APP_NAME} ${APP_VERSION}"
OutFile "..\..\dist\LANChat-Setup-x64.exe"
InstallDir "$PROGRAMFILES64\LAN Chat"
InstallDirRegKey HKLM "Software\Appfantasi\LANChat" "InstallLocation"
RequestExecutionLevel admin
ShowInstDetails show
ShowUnInstDetails show

!define MUI_ABORTWARNING
!define MUI_COMPONENTSPAGE_SMALLDESC
!define MUI_FINISHPAGE_RUN "$INSTDIR\Client\lan-chat-client.exe"
!define MUI_FINISHPAGE_RUN_TEXT "Avvia LAN Chat"

!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_COMPONENTS
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES

!insertmacro MUI_LANGUAGE "Italian"

InstType "PC studente - solo client"
InstType "PC docente - server e client"

Function .onInit
  SetRegView 64
  SetShellVarContext all
FunctionEnd

Section "Client LAN Chat (necessario)" SEC_CLIENT
  SectionIn 1 2 RO
  SetOutPath "$INSTDIR\Client"
  File /r "${STAGING_DIR}\client\*.*"

  CreateDirectory "$SMPROGRAMS\LAN Chat"
  CreateShortcut "$SMPROGRAMS\LAN Chat\LAN Chat.lnk" "$INSTDIR\Client\lan-chat-client.exe" "" "$INSTDIR\Client\lan-chat-client.exe" 0
  CreateShortcut "$DESKTOP\LAN Chat.lnk" "$INSTDIR\Client\lan-chat-client.exe" "" "$INSTDIR\Client\lan-chat-client.exe" 0
SectionEnd

Section /o "Server LAN Chat (solo PC docente)" SEC_SERVER
  SectionIn 2
  SetOutPath "$INSTDIR\Server"
  File /r "${STAGING_DIR}\server\*.*"

  CreateShortcut "$SMPROGRAMS\LAN Chat\Genera certificati LAN Chat.lnk" "$SYSDIR\WindowsPowerShell\v1.0\powershell.exe" '-NoExit -NoProfile -ExecutionPolicy Bypass -File "$INSTDIR\Server\tools\New-LanChatCertificates.ps1"' "$INSTDIR\Server\lan-chat-server.exe" 0 SW_SHOWNORMAL
  CreateShortcut "$SMPROGRAMS\LAN Chat\Crea account LAN Chat.lnk" "$SYSDIR\WindowsPowerShell\v1.0\powershell.exe" '-NoExit -NoProfile -ExecutionPolicy Bypass -File "$INSTDIR\Server\tools\Add-LanChatAccount.ps1"' "$INSTDIR\Server\lan-chat-server.exe" 0 SW_SHOWNORMAL
  CreateShortcut "$SMPROGRAMS\LAN Chat\Avvia server LAN Chat.lnk" "$SYSDIR\WindowsPowerShell\v1.0\powershell.exe" '-NoExit -NoProfile -ExecutionPolicy Bypass -File "$INSTDIR\Server\tools\Start-LanChatServer.ps1"' "$INSTDIR\Server\lan-chat-server.exe" 0 SW_SHOWNORMAL

  ; Permit inbound TLS traffic only on Domain and Private Windows network profiles.
  ExecWait '"$SYSDIR\netsh.exe" advfirewall firewall add rule name=LANChat-TLS-38473 dir=in action=allow protocol=TCP localport=38473 profile=domain,private' $0
  ${If} $0 != 0
    MessageBox MB_ICONEXCLAMATION|MB_OK "Windows Firewall non ha confermato la creazione della regola LAN Chat. Potrebbe essere necessario configurarla manualmente."
  ${EndIf}
SectionEnd

Section -Post
  WriteUninstaller "$INSTDIR\Uninstall.exe"
  WriteRegStr HKLM "Software\Appfantasi\LANChat" "InstallLocation" "$INSTDIR"
  WriteRegStr HKLM "${UNINSTALL_KEY}" "DisplayName" "${APP_NAME}"
  WriteRegStr HKLM "${UNINSTALL_KEY}" "DisplayVersion" "${APP_VERSION}"
  WriteRegStr HKLM "${UNINSTALL_KEY}" "Publisher" "${APP_PUBLISHER}"
  WriteRegStr HKLM "${UNINSTALL_KEY}" "InstallLocation" "$INSTDIR"
  WriteRegStr HKLM "${UNINSTALL_KEY}" "UninstallString" '"$INSTDIR\Uninstall.exe"'
SectionEnd

!insertmacro MUI_FUNCTION_DESCRIPTION_BEGIN
  !insertmacro MUI_DESCRIPTION_TEXT ${SEC_CLIENT} "Installa il programma utilizzato per collegarsi al server LAN Chat. Selezionato in entrambe le modalita."
  !insertmacro MUI_DESCRIPTION_TEXT ${SEC_SERVER} "Installa il server centrale e gli strumenti di configurazione. Selezionare soltanto sul PC docente."
!insertmacro MUI_FUNCTION_DESCRIPTION_END

Section "Uninstall"
  SetShellVarContext all
  IfFileExists "$INSTDIR\Server\lan-chat-server.exe" 0 skip_firewall_cleanup
    ExecWait '"$SYSDIR\netsh.exe" advfirewall firewall delete rule name=LANChat-TLS-38473'
    DetailPrint "Regola firewall LAN Chat rimossa."
  skip_firewall_cleanup:

  Delete "$SMPROGRAMS\LAN Chat\LAN Chat.lnk"
  Delete "$SMPROGRAMS\LAN Chat\Genera certificati LAN Chat.lnk"
  Delete "$SMPROGRAMS\LAN Chat\Crea account LAN Chat.lnk"
  Delete "$SMPROGRAMS\LAN Chat\Avvia server LAN Chat.lnk"
  RMDir "$SMPROGRAMS\LAN Chat"
  Delete "$DESKTOP\LAN Chat.lnk"

  Delete "$INSTDIR\Uninstall.exe"
  RMDir /r "$INSTDIR\Client"
  RMDir /r "$INSTDIR\Server"
  RMDir "$INSTDIR"
  DeleteRegKey HKLM "${UNINSTALL_KEY}"
  DeleteRegKey HKLM "Software\Appfantasi\LANChat"
  ; Deliberately preserve certificates and databases in ProgramData/AppData.
SectionEnd
