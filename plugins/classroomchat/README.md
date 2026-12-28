# Classroom Chat (Veyon Plus)

Plugin separato per la comunicazione bidirezionale tra docente e studenti.

## Funzioni

- Chat privata docente-studente e invio a più PC selezionati.
- Comandi globali **Disattiva chat per la classe** e **Riattiva chat per la classe**.
- Abilitazione/disabilitazione individuale degli studenti e controlli amministrativi su scrittura, risposte e ricezione dei messaggi del docente.
- Cronologia locale persistente, ricerca ed esportazione.
- Sospensione, ripresa, chiusura e riapertura delle conversazioni.
- Richieste di aiuto con stato e conferme di consegna.
- Allegati **bidirezionali**: docente → studenti e studente → docente.
- Dimensione massima per singolo allegato: **2 GiB (2.147.483.648 byte)**.
- Trasferimento a blocchi da 64 KiB, controllo d'integrità SHA-256, gestione dei nomi duplicati e salvataggio atomico.
- Nessuna allowlist basata sull'estensione: sono selezionabili i formati elencati nei filtri e, tramite **Tutti i file**, anche altri tipi di file, sempre soggetti ai controlli di dimensione, nome, integrità e autorizzazione della conversazione.

## Formati selezionabili

I filtri della finestra allegati del docente e dello studente includono:

- **Testo e dati:** TXT, RTF, MD, CSV, LOG, XML, JSON, HTML e HTM.
- **Documenti e PDF:** PDF, DOC, DOCX, DOCM, DOTX, DOTM e ODT.
- **Fogli di calcolo:** XLS, XLSX, XLSM, XLSB e ODS.
- **Presentazioni:** PPT, PPTX, PPTM, PPS, PPSX, POTX e ODP.
- **Archivi compressi:** ZIP, 7Z, RAR, TAR, GZ, TGZ, BZ2 e XZ.
- **Adobe e grafica:** PSD, PSB, AI, AIT, EPS, INDD, INDT, IDML, PRPROJ, AEP e AEPX; immagini JPG/JPEG, PNG, GIF, TIF/TIFF, BMP, WEBP, SVG, RAW e DNG.
- **Audio e video:** MP3, WAV, M4A, AAC, FLAC, MP4, MOV, AVI, MKV e WEBM.
- **Tutti i file:** il filtro generale consente di scegliere anche estensioni non elencate sopra.

I filtri sono identici nelle finestre del docente e dello studente. L'estensione non determina da sola l'accettazione: il ricevitore controlla il nome sicuro e i metadati del trasferimento, la dimensione massima, la sequenza dei blocchi e l'hash SHA-256.

## Limite di 2 GiB

Il limite di 2 GiB è applicato da tutti i componenti del trasferimento:
- ClassroomChatFeaturePlugin::MaximumAttachmentSize
- ClassroomChatAttachmentSender::MaximumFileSize
- ClassroomChatAttachmentReceiver::MaximumFileSize

Il mittente rifiuta file vuoti, illeggibili o superiori a 2 GiB. Il PC ricevente verifica nuovamente la dimensione dichiarata e non completa il salvataggio finché byte ricevuti e SHA-256 non corrispondono ai valori attesi. I dati sono trasferiti in blocchi da 64 KiB anziché in un unico messaggio.

## Cartelle degli allegati

Gli allegati ricevuti vengono salvati nei Documenti dell'utente:

- Dal docente agli studenti: `Veyon Plus/Classroom Chat/Incoming teacher files`.
- Dagli studenti al docente: `Veyon Plus/Classroom Chat/Student submissions/<nome-PC>`.

## Comandi globali

I due comandi globali sono presenti nella finestra Classroom Chat. La disattivazione blocca l'invio degli studenti e le richieste di aiuto; la riattivazione ripristina la possibilità di comunicare senza cancellare la cronologia.

## Verifiche

La pipeline CI verifica la compilazione e sottopone installer e plugin a Microsoft Defender. Il funzionamento degli allegati, in particolare trasferimenti bidirezionali prossimi a 2 GiB, deve comunque essere verificato su PC docente e studente reali. Una compilazione riuscita non costituisce un test funzionale del trasferimento.
