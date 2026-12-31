# Webcam Broadcast Docente

Plugin indipendente per **Veyon Master** (4.11.7+) dedicato alla trasmissione video e audio da webcam su LAN fino a **28 PC studenti**. Progettato come modulo separato (`webcambroadcast.dll`), senza sostituire `webcam.dll` o altri plugin Veyon Plus.

## Stato del pacchetto Windows

La DLL del plugin e il runtime FFmpeg/FFplay sono prodotti separatamente. Il workflow Windows x64 crea un archivio completo con:

- `webcambroadcast.dll`;
- `ffmpeg.exe` e `ffplay.exe`;
- tutte le DLL MinGW UCRT64 necessarie, raccolte ricorsivamente dalle tabelle di importazione PE, includendo esplicitamente `SDL3.dll` perché `SDL2.dll` (SDL2-compat) la carica dinamicamente;
- inventario delle DLL runtime, checksum SHA-256 e istruzioni di installazione.

 e FFplay in un processo PowerShell con `PATH` isolato (senza la directory UCRT64) e verifica gli encoder `libx264` e `libopus`. Questi controlli non certificano l'avvio degli eseguibili: è necessario eseguire il test runtime sul PC Windows di prova.

## Correzioni di solidità implementate

1. **Configurazione reale persistente (`WebcamBroadcastConfiguration`):** `createConfigurationObject()` restituisce ora un oggetto `Configuration::Object` salvato via `QSettings` (nessun `nullptr`).
2. **Pagina impostazioni collegata (`WebcamBroadcastConfigPage`):** `resetWidgets()`, `connectWidgetsToProperties()` e `applyConfiguration()` sono collegati ai campi reali, con selezione webcam/microfono, verifica porte UDP/multicast, rotazione chiave SRTP e percorso FFmpeg personalizzato.
3. **Verifica reale dell'avvio stream:** parsing continuo di `stderr` di FFmpeg con watchdog di 6 secondi e classificazione degli errori in italiano (webcam occupata, permessi negati, encoder assente, porta occupata).
4. **Finestra studente integrata in Qt (`frameReady`):** il video decodificato da FFmpeg (`rgb24` pipe) viene disegnato direttamente dentro la finestra `WebcamBroadcastWorker` con scaling HiDPI e stato chiaro (`In attesa del docente`, `Connessione in corso`, `Connesso`, `Trasmissione in pausa`, `Trasmissione terminata`). L'audio usa `ffplay -nodisp`.
5. **SRTP AES-128:** implementazione dichiarata dal codice del plugin, da verificare ancora con un test di interoperabilità docente-studente.
6. **Hardware accel con fallback automatico:** test di 1 fotogramma per `h264_nvenc`, `h264_qsv`, `h264_amf` (AMD AMF), `h264_vaapi` e ripiego automatico su `libx264`.
7. **Consenso privacy configurabile:** il parametro `RequireConsent` è sincronizzato con le impostazioni.
8. **Riconnessione con backoff e chiusura pulita:** fino a 5 tentativi progressivi; arresto ordinato di FFmpeg/FFplay senza processi orfani e file log diagnostico in `%TEMP%\webcambroadcast-diag.log`.
9. **FFmpeg locale senza dipendere dal PATH:** ricerca in ordine `<Veyon>\ffmpeg\`, `plugins\ffmpeg\`, percorso personalizzato e infine `PATH`.
10. **Pannello docente (`WebcamBroadcastTeacherDialog`):** il comando della barra apre il pannello anche senza studenti selezionati; avvia una preview locale FFmpeg della webcam in un riquadro Qt e consente di iniziare la trasmissione agli studenti con un pulsante separato. Durante lo streaming la stessa acquisizione FFmpeg viene divisa tra uscita RTP H.264 e preview RGB24, senza aprire due volte la webcam.

## Specifiche configurate

- **Identificatore modulo:** `webcambroadcast` (classe C++: `WebcamBroadcastPlugin`)
- **Direzione flusso:** Docente → Studenti
- **Protocollo di trasporto:** RTP Multicast (UDP) (TTL: `1`)
- **Backend multimediale:** FFmpeg (libavcodec)
- **Sicurezza trasporto:** SRTP AES-128 (da collaudare end-to-end)
- **Visualizzazione client:** Finestra in primo piano
- **Video:** H264 · 1280x720 · 30 fps · 2200 kbps (GOP 1s)
- **Audio:** OPUS · 48000 Hz · 64 kbps
- **Banda stimata (28 PC):** 2.42 Mbps (2.42 Mbps per singolo flusso)

## Porte firewall da consentire in aula

| Servizio | Porta | Protocollo |
| --- | --- | --- |
| Video stream | `5004` | UDP Multicast |
| Audio stream | `5006` | UDP Multicast |
| Veyon Worker IPC | `11300` | TCP locale (localhost) |

## Ottenere il pacchetto Windows x64

1. Aprire **Actions → Compila Plugin Veyon DLL (Windows 11 x64)**.
2. Selezionare l'ultima esecuzione completata con esito positivo.
3. Scaricare l'artifact `veyon-plugin-webcambroadcast-win11-x64-completo`.
4. Estrarre lo ZIP mantenendo le sottocartelle.

### Installazione affiancata (senza toccare `webcam.dll`)

Copiare il file `webcambroadcast.dll` (o il nome DLL effettivo presente nell'archivio) in:

`C:\Program Files\Veyon\plugins\`

Copiare **l'intera cartella `ffmpeg`**, comprese tutte le sue DLL, in:

`C:\Program Files\Veyon\ffmpeg\`

Ripetere sui PC docente e studenti. Non copiare le DLL in `System32`, non rinominare o separare le DLL runtime e non modificare il `PATH` di Windows. Riavviare il servizio **VeyonService**. Le istruzioni sono anche nel file `INSTALLAZIONE.txt` dell'archivio.

> Non distribuire il precedente artifact che conteneva soltanto `ffmpeg.exe` e `ffplay.exe`: non si avvia sui PC senza le DLL mancanti.

> **Compatibilità ABI / Qt:** il plugin va compilato contro lo stesso ramo/tag Veyon e la versione Qt installata sui PC del laboratorio. La DLL del plugin è distinta dalla `webcam.dll` già funzionante e non deve sostituirla.

## Checklist di collaudo laboratorio (28 PC)

- [ ] Verifica convivenza con `webcam.dll` originale di Veyon Plus.
- [ ] Controllo rilevamento webcam/microfono reali e cambio periferica a caldo.
- [ ] Test avvio/stop multiplo (10 cicli consecutivi) verificando assenza di processi `ffmpeg.exe`/`ffplay.exe` residui.
- [ ] Test disconnessione cavo LAN su un PC studente e riconnessione automatica.
- [ ] Test avvio con webcam scollegata o occupata da un'altra app (es. Teams/OBS).
- [ ] Verifica multicast/IGMP snooping su switch e firewall su tutti i 28 PC simultanei.
- [ ] Test continuativo di almeno **2 ore** monitorando CPU, RAM, sincronia audio/video e log `webcambroadcast-diag.log`.
