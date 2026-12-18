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
