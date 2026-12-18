# Veyon Plus Plugin Pack — piano tecnico

Target: Veyon 4.11.7, Windows x64, Qt/C++ del medesimo build Veyon.

## Regola di compatibilità

Da Veyon 4.11.5 i plugin vengono caricati solo se compilati per la stessa versione completa di Veyon. Il pack viene quindi compilato contro il tag sorgente v4.11.7 e non distribuisce DLL compilate contro altre patch. Non si presume compatibilità ABI tra build diverse.

## Consegna

Sei plugin indipendenti, ciascuno con:
- progetto CMake come MODULE/DLL tramite `build_veyon_plugin`;
- identificatore plugin e feature UID univoci;
- codice C++/Qt e risorse proprie;
- installer Inno Setup separato che copia la DLL nella cartella plugins della specifica installazione Veyon;
- artefatto Windows x64 separato in GitHub Actions;
- test di caricamento e verifica versione prima della distribuzione.

## Plugin e requisiti funzionali

### 1. Classroom Chat
- Finestra persistente sul client studente, riducibile, ingrandibile e chiudibile.
- Lo studente può aprire la chat e inviare una richiesta di aiuto senza attendere il docente.
- Chat privata docente-studente e messaggio a tutta la classe.
- Stato consegna, timestamp, notifiche e storico limitato alla sessione.
- Messaggi testuali in prima fase; trasferimento file escluso dalla prima release.

### 2. Teacher Webcam
- Acquisizione webcam e microfono del PC docente con consenso/controllo esplicito.
- Ricezione sui PC studenti in riquadro o schermo intero.
- Obiettivo 1080p, audio attivabile/disattivabile, trasporto multicast UDP configurabile.
- Fallback unicast TCP/UDP da valutare per reti che non consentono multicast.
- Controlli di bitrate, frame rate e diagnostica; nessuna impostazione che disabiliti i limiti di sicurezza o saturi la LAN.
- Verificare codec, firewall, IGMP/switch e compatibilità Qt Multimedia prima di fissare i requisiti finali.

### 3. Classroom Quiz
- Creazione quiz dal docente, domande a scelta multipla e risposta breve.
- Timer, avvio/chiusura, invio risposta e riepilogo risultati.
- Modalità avanzata con ordine casuale e feedback configurabile.
- Esportazione risultati CSV; niente valutazione automatica di risposte aperte.

### 4. Application Control
- Elenco processi consentiti/bloccati gestito dal docente.
- Avvio/arresto della regola sui PC selezionati, stato e log essenziale.
- Protezioni contro blocco di processi di sistema, Veyon e strumenti di accessibilità.
- Configurazione centralizzata e applicazione limitata ai computer selezionati.

### 5. Monitoring Plus
- Intervallo di aggiornamento configurabile (predefinito 5 secondi).
- Esclusione selettiva dei computer dalla cattura.
- Sospensione globale e ripresa globale o selettiva.
- Riduzione del traffico: aggiornare solo gli endpoint selezionati e non duplicare la cattura già fornita dal core Veyon.
- Non sostituisce il percorso di cattura standard finché non è dimostrata la necessità tecnica.

### 6. File Distribution
- Distribuzione di file/cartelle ai computer selezionati.
- Raccolta elaborati dagli studenti verso cartelle separate per PC.
- Progressione, esito per computer, retry e gestione conflitti senza sovrascrivere file esistenti.
- Percorsi di destinazione configurabili e restrizioni contro path traversal/symlink.

## Struttura prevista

```
plugins/
  classroomchat/
  teacherwebcam/
  classroomquiz/
  applicationcontrol/
  monitoringplus/
  filedistribution/
packaging/
  installers/
    ClassroomChat.iss
    TeacherWebcam.iss
    ClassroomQuiz.iss
    ApplicationControl.iss
    MonitoringPlus.iss
    FileDistribution.iss
docs/
  PLUGIN_PACK_PLAN.md
```

Ogni directory plugin contiene CMakeLists.txt e sorgenti autonomi. La discovery CMake già presente in `plugins/CMakeLists.txt` aggiunge automaticamente le sottodirectory.

## Pipeline Windows x64

1. Checkout del repository sul tag v4.11.7 (questo fork è il sorgente Veyon, non un SDK binario indipendente).
2. Inizializzazione delle dipendenze/submodule e toolchain Windows già previste dal progetto.
3. Configurazione CMake x64 e compilazione.
4. Raccolta di ciascuna DLL in un artefatto nominato separatamente.
5. Compilazione del relativo installer Inno Setup con ISCC.
6. Pubblicazione degli installer come artefatti Actions; release solo dopo test di caricamento su installazione pulita di Veyon 4.11.7 x64.

## Criteri di accettazione

- Ogni DLL viene caricata da Veyon 4.11.7 x64 senza warning di versione/interfaccia.
- Ogni plugin ha UID distinti e non collide con UID del core o di altri plugin.
- Il relativo installer rileva/verifica il percorso reale di Veyon, non presume un percorso fisso e non modifica file di altri plugin.
- Disinstallazione rimuove solo la DLL del plugin installato.
- Test funzionali docente/studente su LAN Windows 11 prima della distribuzione in laboratorio.

## Stato di avanzamento

- Fase A: completata a livello di analisi delle interfacce Veyon 4.11.7 (PluginInterface, FeatureProviderInterface, FeatureMessage, MessageContext e FeatureWorkerManager).
- Fase B: Classroom Chat — prima implementazione sorgente inserita nel ramo. Include finestra docente non modale, apertura chat sul client, invio docente-studente, risposta studente-docente instradata tramite il contesto autenticato della connessione e installer Inno Setup separato.
- Fase B: compilazione e test runtime ancora da eseguire. Il flusso attuale apre la finestra studente quando il docente avvia la chat; la finestra sempre disponibile all'accesso e la richiesta di aiuto spontanea prima dell'apertura docente restano da implementare.
- La pipeline Windows x64 del solo Classroom Chat è stata aggiunta, ma non è ancora stata verificata con un'esecuzione completata.

## Fasi successive

- Fase B1: compilare e correggere Classroom Chat; testare chat privata con un PC e con più PC selezionati; completare richiesta di aiuto spontanea.
- Fase C: Quiz, Application Control e Monitoring Plus.
- Fase D: File Distribution con controlli di sicurezza, riutilizzando le API di trasferimento esistenti quando appropriato.
- Fase E: Teacher Webcam (acquisizione, trasporto, ricezione e test rete).
- Fase F: installer separati, test d'installazione/disinstallazione e release.

Nota: la creazione di una DLL e la sua copia in `plugins` non bastano da sole. I plugin devono implementare le interfacce Veyon e usare la stessa versione/build ABI del programma host.
