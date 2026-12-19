# Classroom Chat (Veyon Plus)

Plugin indipendente per Veyon 4.11.7 x64.

## Funzioni implementate nel primo prototipo

- Finestra chat docente non modale.
- Finestra studente persistente avviata quando Veyon Master sincronizza il PC.
- Messaggi docente -> studenti selezionati.
- Cronologia separata per ogni PC nella finestra docente, consultabile cambiando lo studente selezionato.
- Limite di 500 messaggi conservati in memoria per PC nella sessione corrente del Master.
- Risposte studente -> docente instradate attraverso il contesto della connessione Veyon autenticata.
- Pulsante "Chiedi aiuto" e richieste spontanee dello studente.
- Accodamento delle richieste di aiuto quando il Master non è collegato; inoltro alla successiva sincronizzazione.
- Testo semplice, massimo 2000 caratteri, senza rendering HTML.

## Limiti da verificare

- Il worker studente viene avviato quando il Master si sincronizza con il PC. Non è ancora un servizio di chat avviato al logon indipendentemente da Veyon Master.
- Le richieste di aiuto accodate sono in memoria nel processo Veyon Server e non persistono al riavvio del servizio.
- La cronologia separata per PC è solo in memoria e viene persa quando si chiude la finestra/sessione del Master; non sono inclusi storico persistente, allegati o indicatori di lettura.
- La finestra docente mostra una conversazione alla volta: per passare da uno studente all'altro si usa il selettore.
- La compilazione e i test su installazioni Veyon 4.11.7 x64 pulite sono ancora necessari.

## Build

Il target CMake è `classroomchat`. Il target viene aggiunto automaticamente dalla scansione delle sottocartelle in `plugins/CMakeLists.txt`.

Il plugin deve essere compilato nello stesso ambiente/toolchain e contro le stesse sorgenti Veyon 4.11.7 dell'applicazione che lo caricherà. Veyon controlla la versione di build del plugin e non garantisce compatibilità ABI tra release diverse.

## Installer

`packaging/installers/ClassroomChat.iss` copia `ClassroomChat.dll` in `{autopf}\Veyon\plugins`. L'installer presuppone il percorso standard di Veyon x64; installazioni in directory personalizzate richiederanno una variante con rilevamento del percorso effettivo.
