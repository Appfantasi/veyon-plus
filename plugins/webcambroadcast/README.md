# Webcam Broadcast Docente

Plugin indipendente per **Veyon Master** (4.11.7+) dedicato alla trasmissione video e audio da webcam su LAN fino a **28 PC studenti**. Progettato come modulo separato (`webcambroadcast.dll`), senza sostituire `webcam.dll` o altri plugin Veyon Plus.

## Correzioni di solidità implementate

1. **Configurazione reale persistente (`WebcamBroadcastConfiguration`):** `createConfigurationObject()` restituisce ora un oggetto `Configuration::Object` salvato via `QSettings` (nessun `nullptr`).
2. **Pagina impostazioni collegata (`WebcamBroadcastConfigPage`):** `resetWidgets()`, `connectWidgetsToProperties()` e `applyConfiguration()` sono collegati ai campi reali, con selezione webcam/microfono, verifica porte UDP/multicast, rotazione chiave SRTP e percorso FFmpeg personalizzato.
3. **Verifica reale dell'avvio stream:** parsing continuo di `stderr` di FFmpeg con watchdog di 6 secondi e classificazione degli errori in italiano (webcam occupata, permessi negati, encoder assente, porta occupata).
4. **Finestra studente integrata in Qt (`frameReady`):** il video decodificato da FFmpeg (`rgb24` pipe) viene disegnato direttamente dentro la finestra `WebcamBroadcastWorker` con scaling HiDPI e stato chiaro (`In attesa del docente`, `Connessione in corso`, `Connesso`, `Trasmissione in pausa`, `Trasmissione terminata`). L'audio usa `ffplay -nodisp`.
5. **SRTP AES-128 reale:** quando la crittografia è attiva, genera una chiave 30-byte (`QRandomGenerator::system()`), la distribuisce via `FeatureMessage` e applica `-srtp_out_suite` / `-srtp_in_suite` e URL `srtp://`.
6. **Hardware accel con fallback automatico:** test reale di 1 fotogramma per `h264_nvenc`, `h264_qsv`, `h264_amf` (AMD AMF), `h264_vaapi` e ripiego automatico su `libx264`.
7. **Consenso privacy configurabile:** il parametro `RequireConsent` non è più hardcoded ed è sincronizzato con le impostazioni.
8. **Riconnessione con backoff e chiusura pulita:** fino a 5 tentativi progressivi; arresto ordinato di FFmpeg/FFplay senza processi orfani e file log diagnostico in `%TEMP%\webcambroadcast-diag.log`.
9. **FFmpeg locale senza dipendere dal PATH:** ricerca in ordine `<Veyon>\ffmpeg\`, `plugins\ffmpeg\`, percorso personalizzato e infine `PATH`.
10. **Pannello docente (`WebcamBroadcastTeacherDialog`):** incluso (Avvia/Pausa/Stop, Mic ON/OFF, Cam ON/OFF, Fullscreen, volume, VU meter, messaggio aula e contatore PC).

## Specifiche configurate

- **Identificatore modulo:** `webcambroadcast` (classe C++: `WebcamBroadcastPlugin`)
- **Direzione flusso:** Docente → Studenti
- **Protocollo di trasporto:** RTP Multicast (UDP) (TTL: `1`)
- **Backend multimediale:** FFmpeg (libavcodec)
- **Sicurezza trasporto:** SRTP AES-128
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

## Ottenere il file `.dll` per Windows (Veyon 4.11.7+)

Un browser non può generare direttamente una DLL Windows nativa: questo pacchetto fornisce sorgenti C++/Qt completi e due percorsi di compilazione:

1. **GitHub Actions (senza installare compilatori in locale):**
   - Carica questa cartella su un repository GitHub mantenendo `.github/workflows/build-windows-dll.yml` nella root.
   - Esegui **Actions → Compila Plugin Veyon DLL → Run workflow**.
   - Scarica l'artifact `veyon-plugin-webcambroadcast-windows-dll` (include `*.dll` e `ffmpeg\ffmpeg.exe`/`ffplay.exe`).
2. **Compilazione locale Windows (MSYS2 MinGW64):**
   - Esegui `build-windows.ps1 -VeyonSrc ..\veyon -CopyToVeyon`.
3. **Installazione affiancata (senza toccare `webcam.dll`):**
   - Copia `libwebcambroadcast.dll` (o `webcambroadcast.dll`) in `C:\Program Files\Veyon\plugins\`.
   - Copia `ffmpeg.exe` e `ffplay.exe` in `C:\Program Files\Veyon\ffmpeg\`.
   - Riavvia **VeyonService**.

> **Compatibilità ABI / Qt:** compila sempre contro lo stesso tag Veyon e versione Qt installati sui PC del laboratorio. Verifica anche la firma esatta di `Configuration::Object` nella tua minor release di `veyon-core`.

## Checklist di collaudo laboratorio (28 PC)

- [ ] Verifica convivenza con `webcam.dll` originale di Veyon Plus.
- [ ] Controllo rilevamento webcam/microfono reali e cambio periferica a caldo.
- [ ] Test avvio/stop multiplo (10 cicli consecutivi) verificando assenza di processi `ffmpeg.exe`/`ffplay.exe` residui.
- [ ] Test disconnessione cavo LAN su un PC studente e riconnessione automatica.
- [ ] Test avvio con webcam scollegata o occupata da un'altra app (es. Teams/OBS).
- [ ] Verifica multicast/IGMP snooping su switch e firewall su tutti i 28 PC simultanei.
- [ ] Test continuativo di almeno **2 ore** monitorando CPU, RAM, sincronia audio/video e log `webcambroadcast-diag.log`.

## Comando pipeline FFmpeg di test rapido

```bash
ffmpeg -hide_banner -loglevel warning -f v4l2 /* Windows: dshow */ -framerate 30 -video_size 1280x720 -i /dev/video0 -f pulse /* Windows: dshow */ -ar 48000 -ac 1 -i default -af afftdn=nf=-25,highpass=f=85,lowpass=f=12000 -c:v libx264 -preset ultrafast -tune zerolatency -b:v 2200k -g 30 -c:a libopus -b:a 64k -f rtp rtp://239.255.42.10:5004?ttl=1&qos=46
```
