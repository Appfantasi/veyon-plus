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
- Dimensione massima per allegato: **2 GiB**.
- Controllo d'integrità SHA-256, trasferimento a blocchi, gestione dei nomi duplicati e salvataggio atomico.
- Filtri per i formati Adobe e grafici, tra cui PSD, PSB, AI, EPS, INDD, IDML, PRPROJ, AEP e PDF.

## Cartelle degli allegati

Gli allegati ricevuti vengono salvati nei Documenti dell'utente:

- Dal docente agli studenti: `Veyon Plus/Classroom Chat/Incoming teacher files`.
- Dagli studenti al docente: `Veyon Plus/Classroom Chat/Student submissions/<nome-PC>`.

## Comandi globali

I due comandi globali sono presenti nella finestra Classroom Chat. La disattivazione blocca l'invio degli studenti e le richieste di aiuto; la riattivazione ripristina la possibilità di comunicare senza cancellare la cronologia.

## Verifiche

La pipeline CI verifica la compilazione e sottopone installer e plugin a Microsoft Defender. Il funzionamento degli allegati, in particolare con file di grandi dimensioni, deve comunque essere verificato su PC docente e studente reali.
