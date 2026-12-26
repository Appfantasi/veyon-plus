# USB Storage Control (Windows x64)

Plugin aggiuntivo per Veyon Plus 4.11.7 / Qt 6. Espone due azioni in Veyon Master:

- **Blocca USB**: applica il criterio Windows `Deny_All=1`, imposta `USBSTOR\\Start=4` e `UASPStor\\Start=4` quando i servizi esistono, quindi disabilita i dischi USB attualmente enumerati.
- **Consenti USB**: imposta `Deny_All=0`, riporta i servizi presenti a `Start=3` e riabilita soltanto i devnode che il plugin aveva precedentemente disabilitato.

Il messaggio del docente viene inoltrato dal server al **Managed System Worker**. Il Worker gestito viene avviato da Veyon con privilegi SYSTEM. Gli errori di registro, SetupAPI e Configuration Manager vengono registrati nel log del Worker.

## File

- `CMakeLists.txt`
- `UsbStorageControlPlugin.h/.cpp`
- `UsbPolicy.h`
- `UsbControl.h`
- `usbstoragecontrol.qrc` e `usb-storage.xpm`

## Compilazione

Usare la stessa toolchain x64 e la stessa versione di Veyon installata sui PC. Per questa implementazione il target di riferimento è Veyon 4.11.7 con Qt 6 e MSYS2 UCRT64.

Da una shell MSYS2 UCRT64, dalla radice dei sorgenti Veyon Plus:

```bash
cmake -S . -B build -G Ninja \
  -DCMAKE_BUILD_TYPE=RelWithDebInfo \
  -DCMAKE_SYSTEM_PROCESSOR=x86_64 \
  -DWITH_QT6=ON

cmake --build build --target usbstoragecontrol
```

Per una compilazione completa del pacchetto Windows x64, usare il workflow CI del branch `feature/usb-storage-control`, che esegue anche la scansione Microsoft Defender e genera il manifest SHA-256.

Il file prodotto dal target è `build/plugins/usbstoragecontrol/usbstoragecontrol.dll` (il percorso preciso può variare in base alla directory di build).

## Installazione e prova

1. Eseguire prima una prova su un PC Windows 11 di laboratorio, non su tutti i PC del laboratorio.
2. Copiare `usbstoragecontrol.dll` nella cartella plugin della stessa installazione Veyon (normalmente `C:\\Program Files\\Veyon\\plugins`) su Master e sui PC Worker.
3. Riavviare il servizio Veyon sui PC studenti e riaprire Veyon Master.
4. Collegare una chiavetta USB e verificare che Windows la mostri in Gestione dispositivi sotto **Unità disco**.
5. Selezionare il PC di prova in Veyon Master e attivare **Blocca USB**. Controllare il log del Worker e verificare che il disco non risulti più avviato in Gestione dispositivi e che non sia accessibile da Esplora file.
6. Provare anche un disco/SSD USB UASP, se disponibile.
7. Attivare **Consenti USB** e verificare che i dispositivi disabilitati dal plugin vengano riattivati. Provare anche a scollegare e ricollegare una memoria dopo il ripristino.

## Note operative importanti

- `Deny_All` è il criterio Windows **All Removable Storage classes: Deny all access**: è più ampio delle sole chiavette USB e può impedire l'accesso anche ad altre classi di archiviazione rimovibile.
- Il criterio è scritto nella posizione di configurazione computer in HKLM. Un criterio di dominio/GPO può riapplicare un valore diverso durante il successivo aggiornamento dei criteri.
- I valori `Start=4` e `Start=3` seguono la strategia richiesta; il ripristino imposta il valore a 3 e non conserva un eventuale valore personalizzato precedente.
- Il plugin memorizza gli ID dei dispositivi disabilitati da lui, così **Consenti USB** non riabilita indiscriminatamente dispositivi che erano già disabilitati da Windows o da un amministratore.
- `CM_DISABLE_PERSIST` è disponibile da Windows 10 e mantiene la disabilitazione del devnode tra i riavvii.
- La build compilata non costituisce da sola una verifica funzionale: occorre collaudare chiavette USB e dispositivi UASP reali, con log Worker e privilegi effettivi del servizio.
