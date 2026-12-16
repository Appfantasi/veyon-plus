# LAN Chat - Guida completa per Windows 11

**Versione:** anteprima Windows x64 0.2.0  
**Scenario previsto:** un PC docente e fino a 28 PC studenti nella stessa rete locale.  
**Componente separato:** LAN Chat non è la chat integrata in Veyon Plus.

## 1. Che cosa installare

Il programma è composto da due parti:

- **Client:** finestra usata da docente e studenti per accedere e scambiarsi messaggi.
- **Server:** processo centrale che autentica gli account, gestisce la presenza e applica le autorizzazioni. Va installato soltanto sul PC docente.

Il traffico della chat passa sulla rete locale attraverso TCP/TLS, porta predefinita **38473**. Dopo aver copiato il software e i certificati, non serve una connessione Internet per scambiare messaggi: serve che tutti i PC raggiungano il server sulla LAN.

## 2. Requisiti prima dell'installazione

- Windows 11 Pro x64 sui computer.
- PC docente e PC studenti collegati alla rete scolastica.
- Accesso amministrativo al PC docente per installare il server e creare la regola firewall.
- Nome DNS del PC docente risolvibile dai PC studenti.
- Una copia del pacchetto di installazione generato dalla pipeline LAN Chat.

Nel dominio scolastico `info2012.local`, usa il nome completo del PC docente, per esempio `PC-DOCENTE.info2012.local`. Sostituisci sempre `PC-DOCENTE` con il nome effettivo del computer.

**Indirizzo dinamico DHCP:** non impostare nel programma un indirizzo IP fisso. Il client può usare il nome DNS del computer docente; così non è necessario cambiare l'indirizzo in tutti i client quando cambia l'IP.

## 3. Installare il programma

Avvia `LANChat-Setup-x64.exe` con un account autorizzato a installare programmi.

Nella pagina dei componenti scegli il tipo di PC:

| Tipo di installazione | Selezione | Dove usarla |
|---|---|---|
| PC studente - solo client | Client | Su ogni PC studente |
| PC docente - server e client | Client + Server | Sul PC docente |

Il componente Client viene installato in entrambe le modalità. Il componente Server aggiunge il server, gli strumenti di configurazione e la regola firewall TCP 38473 limitata ai profili Windows Domain e Private.

Il percorso predefinito è `C:\Program Files\LAN Chat`. Nel menu Start compare il gruppo **LAN Chat**. Sul desktop viene creato il collegamento al client.

L'installazione non crea ancora account, non avvia automaticamente il server e non genera certificati: questi passaggi sono guidati nelle sezioni seguenti.

## 4. Configurare il PC docente: certificati TLS

Sul PC docente, dal menu Start apri **LAN Chat > Genera certificati LAN Chat**. In alternativa esegui PowerShell:

```powershell
& "$env:ProgramFiles\LAN Chat\Server\tools\New-LanChatCertificates.ps1"
```

Lo script utilizza l'OpenSSL incluso nell'installazione, senza richiedere un'installazione separata. Il percorso predefinito dei certificati è:

```text
C:\ProgramData\VeyonPlus\LANChat\certificates
```

Alla prima generazione viene creata una CA locale. OpenSSL chiederà una passphrase per proteggere la chiave privata della CA: scegli una passphrase robusta e conservala in modo sicuro. La passphrase viene richiesta di nuovo quando occorre firmare un nuovo certificato server.

Lo script rileva automaticamente:
- il nome del PC docente;
- il nome DNS completo del dominio Windows, quando il PC è membro di un dominio.

I nomi rilevati vengono inseriti nel certificato server. I client devono connettersi usando uno di questi nomi: se il nome inserito nel client non corrisponde a un nome del certificato, la verifica TLS fallisce.

Al termine sono creati:
- `lan-chat-ca.crt`: certificato pubblico della CA, da copiare sui PC client;
- `lan-chat-server.crt`: certificato pubblico del server;
- `private\server\lan-chat-server.key.pem`: chiave privata del server;
- `private\ca\lan-chat-ca.key.pem`: chiave privata della CA, protetta da passphrase.

**Regola di sicurezza:** copia sui PC studenti soltanto `lan-chat-ca.crt`. Non distribuire mai la cartella `private`, la chiave privata della CA o la chiave privata del server. Non inviare la chiave privata tramite cartelle condivise o e-mail.

Se i certificati esistono già, lo script evita di sovrascriverli. Non cancellare o rigenerare la CA senza pianificare la ridistribuzione del nuovo `lan-chat-ca.crt` a tutti i client. Per rigenerare il solo certificato e la chiave server mantenendo la stessa CA, avvia PowerShell con il parametro `-Force`:

```powershell
& "$env:ProgramFiles\LAN Chat\Server\tools\New-LanChatCertificates.ps1" -Force
```

## 5. Creare gli account

Gli account LAN Chat sono separati dagli account Windows e dagli account del dominio. Ogni utente accede con nome utente e password LAN Chat.

Sul PC docente apri **LAN Chat > Crea account LAN Chat**. Inserisci il nome, scegli il ruolo e imposta la password quando viene richiesta.

Ruoli disponibili:
- `teacher`: account docente con scheda di amministrazione;
- `student`: account studente.

Esempi di nomi semplici: `docente`, `studente01`, `studente02`, fino a `studente28`. I nomi non devono contenere spazi. La password deve avere almeno 12 caratteri, viene richiesta due volte e non viene visualizzata durante la digitazione.

Per creare gli account da PowerShell:

```powershell
& "$env:ProgramFiles\LAN Chat\Server\tools\Add-LanChatAccount.ps1"
```

Crea prima l'account docente e poi uno per ciascuno studente. L'account docente va creato una sola volta. La creazione account è un'operazione locale sul PC server: uno studente non può auto-promuoversi a docente.

**Importante:** crea gli account e avvia il server usando lo stesso account Windows. I database sono conservati nel profilo Windows dell'utente che esegue il server; usare un altro account Windows può far apparire un archivio account diverso.

## 6. Avviare il server

Sul PC docente apri **LAN Chat > Avvia server LAN Chat** dal menu Start.

Il collegamento avvia il server con:
- certificato in `C:\ProgramData\VeyonPlus\LANChat\certificates\lan-chat-server.crt`;
- chiave in `C:\ProgramData\VeyonPlus\LANChat\certificates\private\server\lan-chat-server.key.pem`;
- porta TCP/TLS 38473.

Lascia aperta la finestra PowerShell del server per tutta la durata dell'attività. Se la chiudi o premi `Ctrl+C`, il server si ferma e i client non possono più scambiarsi messaggi. In questa versione il server non viene installato come servizio Windows e non si avvia automaticamente al login.

Per un avvio manuale da PowerShell:

```powershell
& "$env:ProgramFiles\LAN Chat\Server\tools\Start-LanChatServer.ps1"
```

## 7. Verificare rete e firewall

Il programma di installazione del componente Server prova a creare la regola firewall `LANChat-TLS-38473` sul PC docente, limitata ai profili Domain e Private.

Dal PC studente, apri PowerShell e controlla che il nome DNS risolva:

```powershell
Resolve-DnsName PC-DOCENTE.info2012.local
```

Poi, con il server già avviato, controlla la porta:

```powershell
Test-NetConnection PC-DOCENTE.info2012.local -Port 38473
```

Sostituisci il nome di esempio con il nome DNS reale. Il risultato atteso è `TcpTestSucceeded : True`.

Se la regola firewall non è stata creata, sul PC docente apri PowerShell come amministratore ed esegui:

```powershell
New-NetFirewallRule -DisplayName "LAN Chat TLS 38473" -Direction Inbound -Protocol TCP -LocalPort 38473 -Action Allow -Profile Domain,Private
```

Non aprire la porta sul router verso Internet. La regola serve soltanto alla comunicazione nella rete interna e nei profili Windows indicati.

## 8. Installare il client sugli studenti

Esegui lo stesso installer su ciascun PC studente, scegliendo **PC studente - solo client**. Non selezionare Server.

Copia su ogni PC, in una cartella locale ad accesso in lettura per l'utente, il solo file:

```text
lan-chat-ca.crt
```

Puoi metterlo, per esempio, in `C:\ProgramData\VeyonPlus\LANChat\lan-chat-ca.crt`. Non copiare le chiavi private del PC docente.

Avvia **LAN Chat** dal collegamento sul desktop o dal menu Start. Compila la finestra di accesso:

| Campo | Valore |
|---|---|
| Indirizzo server | Nome DNS completo del PC docente, ad esempio `PC-DOCENTE.info2012.local` |
| Porta | `38473` |
| Certificato CA | Percorso locale del file `lan-chat-ca.crt` |
| Utente | Account LAN Chat assegnato, ad esempio `studente01` |
| Password | Password LAN Chat dello studente |

Se il certificato è valido e il server è raggiungibile, il client stabilisce una connessione TLS e autentica l'utente.

## 9. Uso della chat

### Chat privata
Nella sezione **Chat privata**, seleziona un utente online dall'elenco, scrivi il messaggio e premi **Invia**. È possibile premere Invio nel campo del messaggio. Il destinatario deve essere collegato al server in quel momento.

### Chat di gruppo
Nella sezione **Chat di gruppo**:
1. scrivi il nome del gruppo e premi **Crea gruppo**;
2. seleziona il gruppo;
3. scegli uno studente online e premi **Invita studente**;
4. il destinatario riceve una richiesta e può accettare o rifiutare;
5. seleziona il gruppo, scrivi il messaggio e premi **Invia al gruppo**.

Un membro può usare **Esci dal gruppo**. Il proprietario può eliminare il gruppo. Il docente può moderare i gruppi dalla scheda di amministrazione.

### Amministrazione docente

Quando accede un account con ruolo docente, compare la scheda **Amministrazione docente**.

| Impostazione | Effetto |
|---|---|
| Libera | Gli studenti possono iniziare chat private tra loro |
| Controllata | Sono ammesse soltanto le coppie autorizzate |
| Bloccata | Le chat tra studenti sono sospese |
| Autorizza coppia | Consente la comunicazione in entrambe le direzioni tra due ID studente |
| Revoca autorizzazione | Rimuove l'autorizzazione specifica |
| Nega questa coppia | Blocca specificamente la coppia; il divieto prevale sulla modalità libera |
| Blocca / Sblocca | Blocca o riabilita le chat di un account studente |
| Chat di gruppo | Abilita o disabilita la funzione gruppi |
| Moderazione gruppi | Aggiorna i gruppi, rimuove un membro o elimina un gruppo |

Per autorizzare una coppia inserisci gli ID account esatti, ad esempio `studente01` e `studente02`. Le autorizzazioni sono simmetriche: autorizzare A e B consente sia A verso B sia B verso A.

La modalità e le autorizzazioni vengono applicate dal server e salvate su disco. Le modifiche sono applicate anche alle sessioni già collegate. La chat tra docente e studente è distinta dalle regole che limitano la comunicazione tra studenti.

## 10. Dati, backup e disinstallazione

I database vengono creati nella cartella dati dell'account Windows che esegue il server, normalmente:

```text
%APPDATA%\Appfantasi\LANChatServer
```

Contengono database separati per account, gruppi e policy. Le password non sono conservate in chiaro: viene memorizzato un derivato PBKDF2-HMAC-SHA-256 con salt individuale.

Per fare un backup:
1. ferma il server;
2. copia l'intera cartella `%APPDATA%\Appfantasi\LANChatServer`;
3. conserva separatamente la cartella certificati in `%ProgramData%\VeyonPlus\LANChat\certificates`, proteggendo la cartella `private`.

Per disinstallare, usa **Impostazioni > App > App installate > LAN Chat > Disinstalla**. La disinstallazione rimuove programma, collegamenti e, se presente il componente Server, la regola firewall. Per sicurezza non cancella automaticamente database e certificati: eliminali manualmente soltanto quando sei certo di non doverli più recuperare.

## 11. Risoluzione dei problemi

**Il client segnala errore TLS o certificato non attendibile**
- verifica che il percorso del file CA sia corretto;
- assicurati che sui client sia stato copiato `lan-chat-ca.crt` della stessa CA che ha firmato il certificato server;
- nel client usa esattamente il nome DNS incluso nel certificato;
- non disattivare la verifica TLS e non sostituire la CA con un certificato casuale.

**Il client non raggiunge il server**
- verifica che la finestra PowerShell del server sia ancora aperta;
- esegui `Resolve-DnsName` sul nome del PC docente;
- esegui `Test-NetConnection nome-dns -Port 38473`;
- controlla la regola firewall sul PC docente e il profilo di rete Windows.

**Accesso non riuscito**
- controlla maiuscole/minuscole e nome assegnato;
- verifica la password;
- verifica che l'account sia stato creato sul PC docente usando lo stesso profilo Windows che avvia il server;
- un account può avere una sola sessione collegata contemporaneamente.

**La chat privata o di gruppo è rifiutata**
- controlla la modalità impostata dal docente;
- in modalità controllata, verifica che la coppia sia autorizzata;
- verifica che nessuno dei due account sia bloccato;
- verifica che le chat di gruppo siano abilitate.

## 12. Limiti della versione di anteprima

- È necessario lasciare in esecuzione il processo server; non è ancora installato come servizio Windows.
- Ogni account può avere una sola sessione attiva.
- La consegna è in tempo reale: il destinatario deve essere online; non è una casella di messaggi offline.
- La cronologia dei messaggi non viene salvata in un archivio persistente.
- Non è ancora presente una funzione dedicata di invio broadcast a tutta la classe con un singolo comando.
- La CI compila il client e il server e verifica i test automatici, ma non sostituisce un collaudo con PC Windows reali nella rete della scuola.

Per l'uso in classe, completare prima una prova con il PC docente e due PC studenti: connessione TLS, accesso, chat privata in entrambe le direzioni, modalità controllata, blocco e chat di gruppo.
