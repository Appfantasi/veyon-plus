# Veyon Plus - Windows x64 package

Il pacchetto Windows x64 comprende l'installer Veyon Plus e i plugin aggiuntivi compilati per la stessa versione e toolchain:

- **Classroom Chat**: chat docente-studente, comandi globali, cronologia persistente e allegati bidirezionali fino a 2 GiB per file; i filtri di invio includono formati Adobe, TXT, PDF, Word, Excel, PowerPoint, OpenDocument, archivi ZIP/7Z/RAR, immagini, audio e video, oltre a «Tutti i file».
- **Student Connect**: messaggistica separata tra studenti, con autorizzazioni e gestione di coppie e gruppi controllate dal docente.
- **USB Storage Control**: blocco/consenso delle memorie USB; le tavolette grafiche e le periferiche HID devono restare utilizzabili.
- **Webcam**: plugin webcam Veyon Plus.
- **Demo con audio**: trasmissione Demo con audio di sistema.

Il plugin nativo **File Transfer** di Veyon resta incluso nell'installer; il relativo `filetransfer.dll` viene inoltre copiato nell'artefatto CI e nella sottocartella `plugins` dello ZIP, insieme a Classroom Chat, Student Connect, USB Storage Control, Webcam e Demo. È una copia della stessa build, destinata a manutenzione e verifica controllate: non sostituire manualmente plugin già installati senza una procedura di manutenzione.

La pipeline deve eseguire Microsoft Defender su installer e DLL, generare il report antivirus e il manifest SHA-256. Se SignPath non è configurato, il pacchetto viene pubblicato come **UNSIGNED** e non deve essere presentato come firmato.

La compilazione CI e la scansione antivirus non sostituiscono i test funzionali sui PC docente e studente.

Veyon e le sue componenti originali restano soggetti alla licenza GPLv2; vedere [COPYING](COPYING).
