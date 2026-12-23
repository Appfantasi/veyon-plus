# Classroom Chat (Veyon Plus)

Plugin Classroom Chat per Veyon 4.11.7 x64, sviluppato nel branch `feature/classroomchat-persistent-history`.

## Funzioni presenti nel codice

- Chat bidirezionale docente-studente con conversazioni instradate sulla connessione Veyon autenticata.
- Invio a uno studente, a più PC selezionati o ai membri di un gruppo.
- Cronologia locale persistente, limitata agli ultimi 500 messaggi per conversazione/PC.
- Sospensione, riattivazione, chiusura e riapertura delle conversazioni.
- Controlli amministrativi per disattivare la chat della classe, disabilitare la chat di un singolo studente e bloccare/sbloccare la sua scrittura.
- Richieste di aiuto con stati in attesa, presa in carico e risolta; coda lato server persistita nelle impostazioni del servizio.
- Notifiche, ricevute di consegna, limiti di lunghezza e protezione dagli invii troppo frequenti.
- Esportazione della conversazione in TXT.
- Gestione gruppi docente locale: creazione, aggiornamento membri, rinomina, eliminazione, esportazione e importazione JSON.

## Importazione ed esportazione dei gruppi

I gruppi vengono salvati localmente nelle impostazioni Qt del profilo docente. L'esportazione produce un file JSON con identificatore di formato e versione dello schema. L'importazione valida struttura, versione, nomi, duplicati e quantità di membri prima di modificare le impostazioni. I gruppi con nomi già presenti possono essere sostituiti oppure mantenuti; gli altri vengono importati. I nomi dei PC vengono confrontati con la selezione Veyon quando il gruppo viene caricato.

I gruppi non vengono sincronizzati automaticamente tra postazioni docente: per trasferirli usare Esporta gruppi sul primo PC e Importa gruppi sul secondo.

## Limiti e verifiche

- La compilazione CI e il packaging non sostituiscono i test runtime su PC docente e studente.
- Verificare su installazioni reali il comportamento delle richieste di aiuto dopo il riavvio del servizio Veyon Server e la riconnessione degli studenti.
- L'importazione/esportazione JSON richiede test pratici con file validi, corrotti, versioni non supportate, nomi duplicati e conflitti con gruppi esistenti.
- Le impostazioni e i gruppi sono locali al profilo Windows che esegue Veyon Master/Server; non esiste sincronizzazione automatica multi-docente.
- Il trasferimento file non fa parte di questa fase: la priorità resta completare e verificare la gestione amministrativa della chat.

## Build

Il target CMake è `classroomchat`, aggiunto dalla scansione delle sottocartelle in `plugins/CMakeLists.txt`. Il plugin deve essere compilato nello stesso ambiente/toolchain e contro le stesse sorgenti Veyon 4.11.7 dell'applicazione che lo caricherà.
