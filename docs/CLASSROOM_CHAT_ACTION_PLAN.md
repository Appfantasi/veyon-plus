# Piano di sviluppo — Classroom Chat per Veyon Plus

**Target:** Veyon 4.11.7, Windows 11 x64  
**Branch:** `feature/veyon-plus-plugin-pack`  
**Ambiente di prova:** 1 PC docente + 28 PC studenti, rete LAN  
**Stato iniziale:** la DLL e l'installer standalone Classroom Chat compilano; le funzioni non sono ancora validate in un laboratorio reale.

## Obiettivo

Realizzare una messaggistica integrata con Veyon che consenta al docente di comunicare con singoli studenti o con la classe e, solo quando autorizzato, agli studenti di comunicare tra loro. Le autorizzazioni devono essere applicate lato server, non soltanto nascoste nell'interfaccia.

## Requisiti concordati

1. Chat privata docente–singolo studente, sempre consentita.
2. Messaggio broadcast del docente alla classe o a un insieme selezionato di PC.
3. Richiesta di aiuto dallo studente al docente, disponibile in qualsiasi momento.
4. Chat studente–studente disabilitata per impostazione predefinita.
5. Abilitazione/disabilitazione globale delle chat tra studenti da parte del docente.
6. Autorizzazioni granulari: blocco di singoli studenti, coppie e gruppi.
7. Creazione e gestione dei gruppi sotto il controllo del docente.
8. Sospensione, riattivazione e chiusura delle conversazioni.
9. Identità dei partecipanti ricavata dal contesto autenticato della connessione Veyon; non fidarsi di mittente o permessi dichiarati dal client.
10. Messaggi solo testo, massimo 2.000 caratteri, code limitate, rate limiting, gestione disconnessione/logoff e nessuna registrazione del contenuto dei messaggi nei log.
11. Finestra studente persistente: riduzione nell'area di notifica, riapertura su nuova comunicazione e possibilità di chiedere aiuto.
12. Interfaccia docente con elenco conversazioni, identificazione PC/utente e indicazione delle richieste di aiuto.

## Piano di lavoro

### Fase 1 — Verifica dell'architettura e del protocollo
- Mappare tutti i comandi e gli argomenti del plugin già presenti.
- Individuare i punti server-side che ricevono messaggi dai worker e li inoltrano ai client.
- Definire un modello esplicito di conversazione, partecipanti, ruoli e permessi.
- Verificare come il server Veyon identifica in modo affidabile ogni sessione/PC.
- Non attivare il peer-to-peer finché l'autorizzazione server-side non è completa.

**Criterio di uscita:** diagramma dei flussi e matrice comandi/ruoli; nessun client può auto-attribuirsi il ruolo docente o scegliere liberamente un destinatario.

### Fase 2 — Autorizzazione e instradamento server-side
- Introdurre impostazione globale `studentChatEnabled`, inizialmente `false`.
- Gestire richieste di apertura, invio, sospensione, ripresa e chiusura conversazione.
- Verificare mittente, destinatario, appartenenza al gruppo e permessi ad ogni messaggio.
- Rifiutare invii verso destinatari non autorizzati.
- Limitare frequenza e dimensione dei messaggi e il numero di conversazioni/code.
- Pulire lo stato quando un client si disconnette o termina la sessione.

**Criterio di uscita:** test automatici negativi dimostrano che uno studente non può aggirare i permessi modificando il client o inviando comandi non autorizzati.

### Fase 3 — Interfaccia docente
- Pannello per attivare/disattivare la chat tra studenti.
- Elenco PC/utenti e conversazioni attive.
- Apertura chat privata, invio alla classe e gestione gruppi.
- Comandi di blocco globale, individuale e per coppia.
- Sospensione, riattivazione e chiusura delle conversazioni.
- Inbox delle richieste di aiuto con PC e ora di ricezione.

**Criterio di uscita:** il docente gestisce i permessi senza intervenire sui singoli PC.

### Fase 4 — Interfaccia studente
- Chat privata col docente e richiesta di aiuto sempre disponibili.
- Elenco dei soli destinatari/gruppi autorizzati, se la chat tra studenti è attiva.
- Finestra ridimensionabile, minimizzazione nell'area di notifica e riapertura su messaggio.
- Stato chiaro quando la chat tra studenti è disabilitata o una conversazione è sospesa.

**Criterio di uscita:** l'interfaccia non offre destinazioni non autorizzate e il server continua comunque a verificarle.

### Fase 5 — Test, pacchetto e distribuzione
- Test unitari del protocollo e delle regole di autorizzazione.
- Build Windows x64 contro Veyon 4.11.7.
- Test iniziale su un PC docente e due PC studenti.
- Test esteso su 28 PC nella LAN: broadcast, chat privata, richieste di aiuto, blocchi, disconnessione e riconnessione.
- Verifica installazione/rimozione e caricamento DLL.
- Pubblicazione di DLL e installer solo dopo esito positivo dei test.

## Matrice iniziale dei permessi

| Operazione | Docente | Studente |
|---|---:|---:|
| Chat privata col docente | Sì | Sì |
| Richiesta di aiuto | Riceve | Sì |
| Broadcast alla classe | Sì | No |
| Aprire chat con altro studente | Autorizza/gestisce | Solo se abilitato |
| Modificare permessi globali | Sì | No |
| Bloccare/sbloccare partecipanti | Sì | No |
| Creare/gestire gruppi | Sì | No |
| Sospendere/chiudere conversazioni | Sì | Solo uscita/chiusura locale consentita |

## Regole di sicurezza e qualità

- Default sicuro: chat tra studenti disattivata dopo ogni installazione/configurazione iniziale.
- Il server è l'autorità finale per identità, destinatari e permessi.
- Nessun messaggio viene inoltrato se il controllo autorizzativo fallisce.
- Non memorizzare il testo dei messaggi nei log.
- Gestire correttamente logoff, crash, disconnessioni e riavvio del servizio.
- Compatibilità richiesta: Veyon 4.11.7 x64 su Windows 11.
- Non effettuare merge su `main` senza approvazione esplicita.

## Stato e prossime attività

- [x] Confermata la compilazione Windows x64 della DLL e dell'installer standalone Classroom Chat (run GitHub Actions 50389935898, commit `df814bca7c636423ef67130906ce66a880405633`).
- [x] Salvato questo piano nel repository.
- [x] Prima ricognizione del plugin esistente: sono presenti i comandi Initialize, OpenConversation, TeacherText, StudentText, StudentHelpRequest e CloseConversation.
- [x] Implementata la dichiarazione di `Argument::Text` come dato sensibile per Classroom Chat: il contenuto dei messaggi viene oscurato (`<redacted>`) nei log di debug di FeatureMessage.
- [x] Aggiunto un caso al test `FeatureMessageRedactionTest` per verificare la registrazione della chiave sensibile `text` per ClassroomChat.
- [x] Verificato che il server associa gli ID delle conversazioni ai MessageContext e inoltra le risposte dello studente al contesto che ha aperto la conversazione.
- [x] Individuato il contesto di connessione autenticato: `ComputerControlServer` costruisce `MessageContext{socket, client}`; il client VNC espone username, host e stati di autenticazione/accesso.
- [ ] Completare l'audit del ciclo di vita delle connessioni e definire il broker lato Master per il routing studente-studente.

### Risultato della prima ricognizione tecnica

Il codice attuale implementa uno scheletro di chat docente–studente e richieste di aiuto. Il testo dei messaggi è ora registrato come argomento sensibile e quindi redatto nei log di debug. Non esistono ancora comandi o stato per autorizzare chat tra studenti, coppie, gruppi, sospensioni o blocchi. La ricezione dei messaggi dal worker non espone direttamente un identificatore di destinatario: prima di aggiungere il routing peer-to-peer occorre verificare come Veyon lega ogni worker/sessione al computer autenticato, così da non fidarsi di un nome o ID dichiarato dal client. Per questo motivo la chat tra studenti resterà disattivata finché il controllo server-side non sarà implementato e testato.
- [ ] Implementare modello conversazioni e autorizzazioni lato server.
- [ ] Implementare UI docente e gestione permessi.
- [ ] Implementare UI studente persistente e chat tra studenti autorizzata.
- [ ] Aggiungere test automatici e test di laboratorio.
- [ ] Pubblicare una nuova build solo dopo la validazione.

**Nota:** la build già riuscita dimostra che il codice attuale compila e che l'installer viene generato; non dimostra che tutte le funzioni descritte siano già implementate o collaudate.


## Avanzamento codice — 18 dicembre 2026

- Commit `9e79474944ec3ffb3f754c8a4c64c6fda85cf75c`: dichiarazione dell'argomento sensibile nel plugin.
- Commit `8673f0a1aa3afba64da6b26ff34b85c8aeba5205`: implementazione della redazione del testo nei log.
- Commit `a790558c74e17fcd5f7735541872073d933d9df4`: test di registrazione della redazione per ClassroomChat.
- La pipeline Actions non risulta ancora associata all'ultimo commit al momento dell'aggiornamento; compilazione e test sono quindi da considerare non verificati.


## Avanzamento tecnico — 19 dicembre 2026

### Stato delle build
- [x] Run dedicata Classroom Chat `50477930111` sul commit `08b2fab068d68313c8c127a22e006b66ae4efe0c`: DLL e installer standalone Windows x64 generati.
- [ ] La CI completa `50477930110` sullo stesso commit ha avuto esito negativo nel job `build-windows-x64`. La configurazione CMake inseriva per errore `file(GLOB ...)` e `if()` dentro `add_custom_target()`, facendoli diventare argomenti della shell. Il blocco è stato spostato nella fase di configurazione; la correzione deve ancora essere verificata da una nuova build.

### Audit completato del ciclo di vita
- [x] I messaggi dal Master arrivano a `ComputerControlServer::handleFeatureMessage` con `MessageContext{socket, client}`. Il contesto porta quindi il socket e l'oggetto `ComputerControlClient` associato alla sessione VNC.
- [x] Il client VNC espone gli stati `AuthState` e `AccessControlState`, oltre a username e host. L'autorizzazione Classroom Chat ora richiede autenticazione riuscita, accesso autorizzato e corrispondenza tra socket e connessione.
- [x] I messaggi dal worker passano solo dopo il controllo del token per-feature effettuato da `FeatureWorkerManager`. La chiusura del socket rimuove il worker autenticato.
- [x] Il contesto usato per le notifiche asincrone ora conserva anche l'oggetto connessione, così il plugin può applicare lo stesso controllo di autorizzazione.
- [x] Ogni `OpenConversation` associa l'UUID alla connessione Master che l'ha aperta. `TeacherText` e `CloseConversation` sono accettati solo da quella stessa connessione; `StudentText` viene inoltrato solo attraverso il contesto associato.
- [x] Disabilitato il percorso generico `controlFeature` per Classroom Chat: non può più riutilizzare un singolo UUID e distribuire lo stesso messaggio a più computer.
- [x] Aggiunti limiti preliminari: 2.000 caratteri, 20 messaggi per conversazione ogni 10 secondi, 5 richieste di aiuto per minuto, 128 conversazioni attive, 32 contesti Master e coda aiuto massima di 64 richieste.
- [x] Lo stato delle conversazioni e i contesti Master vengono ripuliti quando la connessione viene distrutta o risulta non più autorizzata.

### Lavoro ancora aperto
- [ ] Test automatici negativi per messaggi da connessioni non autorizzate, UUID di un'altra connessione, dimensioni e rate limit.
- [ ] Introduzione dell'impostazione globale `studentChatEnabled` con default `false` e del modello di autorizzazione studente-studente. Il peer-to-peer resta disabilitato.
- [ ] Pannello docente, broadcast alla classe/sottoinsieme, gruppi e controlli di blocco/sospensione/riattivazione.
- [ ] Finestra studente persistente nell'area di notifica e stato visibile delle conversazioni sospese.
- [ ] Build completa Windows x64, test installazione e prova su un docente + due studenti; successivamente test LAN sui 28 PC.
- [ ] Pubblicazione/distribuzione solo dopo i test di laboratorio. Nessun merge su `main`.

Queste modifiche rafforzano il canale docente–studente e completano l'audit dell'identità della connessione; non implementano ancora la chat tra studenti né costituiscono una validazione funzionale in laboratorio.


## Correzione packaging Windows — 19 dicembre 2026

- La run `50479028576` ha confermato che la configurazione CMake e la compilazione dei target arrivano al packaging; il job `build-windows-x64` falliva perché la ricerca degli eseguibili includeva anche la directory di staging appena creata e tentava di copiare i file su se stessi.
- La stessa run interrompeva il packaging per un percorso hard-coded `/bin/libpng16-16.dll` assente nell'immagine MinGW. La pipeline ha rilevato `libpng.dll.a` nel sysroot ma non quel runtime DLL al percorso atteso.
- Correzione applicata: `find` esclude con `-prune` la cartella di staging; il runtime PNG viene cercato tramite glob `libpng*.dll` e copiato solo quando disponibile, senza assumere un nome ABI o un file che l'immagine potrebbe non fornire.
- La correzione deve ancora essere confermata da una nuova CI Windows x64; non dichiarare completato l'installer Veyon Plus finché il job di packaging e l'upload dell'artefatto non risultano riusciti.


### Verifica CI e correzione dello scope CMake — 19 dicembre 2026

- La run dedicata Classroom Chat `50479704627` sul commit `31a223d4b5c6204aecd6cafcaef87001889c9414` è riuscita: DLL e installer standalone Windows x64 sono stati generati e caricati nell'artefatto `17307155354`.
- La CI completa `50479704664` sullo stesso commit ha superato Fedora 44 e RHEL 8, ma il job Windows è fallito nel packaging. Il log mostra che `file(GLOB ...)`, `set(...)` e `if(...)` erano stati inseriti dentro `add_custom_target(windows-binaries)`; CMake li aveva quindi trasformati in argomenti del comando shell, che terminava con `syntax error near unexpected token '('`.
- Correzione: spostare la ricerca delle DLL PNG e la costruzione della lista `PNG_INSTALL_COMMANDS` a livello di configurazione CMake, prima di `add_custom_target()`. Nel target deve rimanere soltanto l'espansione della lista di comandi risultante.
- La nuova CI completa deve ancora confermare il packaging Windows e il caricamento dell'installer Veyon Plus. Il successo della pipeline standalone Classroom Chat non equivale al successo dell'installer completo.


### Correzione nomi runtime OpenSSL — 19 dicembre 2026

- La run CI completa `50480149821` ha superato la compilazione di tutti i 359 task, poi il packaging è fallito perché il target tentava di copiare esclusivamente `libcrypto-3*.dll` e `libssl-3*.dll`.
- Il pacchetto MSYS2 MinGW64 corrente elenca invece `libcrypto-4-x64.dll` e `libssl-4-x64.dll`. Il pattern precedente non copriva il nuovo ABI OpenSSL. Riferimento: https://packages.msys2.org/packages/mingw-w64-x86_64-openssl
- Correzione: ricerca separata delle DLL `libcrypto-*.dll` e `libssl-*.dll` nella directory MinGW durante la configurazione; il target copia l'elenco già risolto. Se uno dei gruppi manca, CMake interrompe la configurazione con un messaggio diagnostico invece di generare un pacchetto incompleto.
- La nuova CI deve confermare il completamento del packaging Windows x64, la generazione dell'installer NSIS e l'upload dell'artefatto.


### Inizializzazione toolchain MinGW e runtime OpenSSL — 19 dicembre 2026

- La run `50480682079` ha evidenziato che `MINGW_TARGET` era vuoto: lo script `.ci/windows/build.sh` invocava `qt-cmake` senza specificare `Win64Toolchain.cmake`. Di conseguenza `MINGW_PREFIX` diventava `/`, `DLLDIR` diventava `/bin` e la directory GCC veniva generata come `/usr/lib/gcc//...`.
- Correzione nello script: selezionare il toolchain file Veyon corrispondente a `x86_64` o `i686` e passarlo esplicitamente come `CMAKE_TOOLCHAIN_FILE`.
- Correzione workflow: installare nel sysroot MinGW il pacchetto OpenSSL 4.1.1-2 ufficiale con SHA-256 verificato. Il pacchetto contiene `bin/libcrypto-4-x64.dll` e `bin/libssl-4-x64.dll`; i file vengono verificati prima di proseguire.
- Con il toolchain caricato, `MINGW_PREFIX` deve risolversi in `/usr/x86_64-w64-mingw32/`, quindi il packaging cerca librerie e runtime nel sysroot corretto, non in `/bin` e `/lib` dell'immagine host.
- La nuova CI deve verificare l'intera sequenza: configurazione con toolchain, compilazione, staging delle DLL, creazione NSIS e upload dell'installer.


### Correzione finale comando Qt CMake — 19 dicembre 2026

- L'analisi del log della run `50481103984` ha evidenziato che le continuazioni del comando nel precedente aggiornamento di `.ci/windows/build.sh` contenevano due backslash letterali. La shell interrompeva quindi il comando Qt CMake prima di passargli il file toolchain e i flag opzionali.
- Il risultato era coerente con il fallimento in `plugins/ldap/kldap/CMakeLists.txt`: il parametro `WITH_LDAP=OFF` non arrivava alla configurazione effettiva.
- Correzione: sostituire le continuazioni multi-riga con un array Bash `CMAKE_ARGS`, aggiungere il toolchain file e i flag obbligatori, incorporare gli eventuali parametri extra di `CMAKE_FLAGS`, e applicare alla fine `WITH_LDAP=OFF` e `WITH_WEBAPI=OFF`.
- La stampa degli argomenti effettivi permette di verificare nel log che la configurazione riceva il toolchain Win64 e le opzioni corrette.
- La nuova CI deve dimostrare il superamento della configurazione e del packaging completo; non è ancora disponibile un installer completo validato.


## Gestione gruppi docente — 19 dicembre 2026

- Aggiunta nell'interfaccia Classroom Chat la gestione dei gruppi nominativi di PC.
- Il docente può salvare la selezione corrente del roster come gruppo, richiamare un gruppo per riselezionare i relativi PC e cancellare un gruppo.
- I gruppi sono salvati nelle impostazioni locali dell'account docente tramite QSettings; non vengono inviati agli studenti né condivisi automaticamente tra postazioni docente.
- Quando si richiama un gruppo, vengono selezionati soltanto i PC appartenenti alla selezione Veyon corrente. I PC assenti vengono ignorati e segnalati se non rimane alcun destinatario.
- L'invio usa il percorso già esistente per i PC evidenziati: un messaggio separato per ogni conversazione, con esclusione delle chat sospese o chiuse e conferma del numero di destinatari.
- Questa funzione organizza i destinatari per il docente; non abilita la chat studente-studente e non introduce gruppi o permessi lato server.
- La build Windows x64 e i test di interazione devono ancora essere verificati dopo questa modifica.
