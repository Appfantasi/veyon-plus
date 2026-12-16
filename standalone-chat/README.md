# LAN Chat (standalone)

Applicazione di messaggistica LAN autonoma, separata dalla chat integrata in Veyon Plus. Il codice in questa cartella non dipende da header, librerie, plugin o servizi Veyon.

## Obiettivi

- Un server e account docente/studenti per il laboratorio.
- Chat privata studente-studente, docente-studente e gruppi.
- Regole di comunicazione applicate dal server, non dai client.
- Windows x64; dopo l'installazione il traffico chat resta nella LAN e non richiede Internet.
- TLS obbligatorio: nessun fallback in chiaro e nessuna disattivazione della verifica del certificato sul client.

## Componenti attuali

- `lan-chat-client`: interfaccia desktop per collegarsi al server.
- `lan-chat-server`: processo server autonomo, in ascolto su IPv4, porta predefinita TCP/TLS 38473.
- `ChatAccountStore`: account SQLite con password memorizzate come derivati PBKDF2-HMAC-SHA-256 (salt casuale individuale, 310.000 iterazioni); le password non sono salvate in chiaro.
- `ChatGroupStore`: gruppi, membri e inviti persistiti in SQLite.
- `ChatPolicyStore`: modalità libera/controllata/bloccata, autorizzazioni e divieti tra coppie, blocchi utenti e abilitazione gruppi persistiti in SQLite. Le modifiche amministrative vengono salvate in modo transazionale.
- `ChatPolicy` e `ChatRouter`: autorizzazione lato server, routing privato e modalità free/controlled/blocked.
- Test automatici per policy, persistenza policy, routing, gruppi e account.

## Preparazione account sul PC server

Aprire un terminale nella cartella che contiene `lan-chat-server.exe`.

Creare l'account docente:

```powershell
.\lan-chat-server.exe --add-account docente --role teacher
```

Creare gli account studenti (ripetere per ogni studente):

```powershell
.\lan-chat-server.exe --add-account studente01 --role student
```

La password viene richiesta due volte senza mostrarla a schermo e deve avere almeno 12 caratteri. Gli account vengono conservati nel database locale dell'applicazione. La creazione account è un'operazione locale sul PC server: non esiste un comando remoto per auto-promuoversi docente.

## Generazione della CA e dei certificati TLS (Windows 11)

Nel pacchetto è incluso `New-LanChatCertificates.ps1`. La procedura usa OpenSSL 1.1.1 o successivo e crea una CA locale, un certificato server con SAN DNS/IP e la chiave RSA del server.

Aprire PowerShell sul PC docente e lanciare:

```powershell
.\New-LanChatCertificates.ps1 -OutputDirectory "C:\LANChat\certificates"
```

Se il PC è nel dominio `info2012.local`, lo script aggiunge automaticamente sia il nome del computer sia il nome DNS completo. Per un PC non appartenente al dominio, è possibile specificarli manualmente:

```powershell
.\New-LanChatCertificates.ps1 -DnsName "PC-DOCENTE","PC-DOCENTE.info2012.local" -OutputDirectory "C:\LANChat\certificates"
```

Usare il nome DNS del PC docente nei client, non un IP DHCP che può cambiare. L'opzione `-IpAddress` è facoltativa e va usata soltanto per indirizzi IPv4 stabili. Per rigenerare il solo certificato e la chiave server mantenendo la stessa CA, specificare `-Force`.

La chiave privata della CA è protetta da passphrase e resta in `privateca`. La chiave privata del server resta in `privateserver` ed è senza passphrase per consentire l'avvio non interattivo; lo script limita i permessi NTFS a utente corrente, amministratori e SYSTEM. Se il server viene eseguito con un account Windows diverso, concedere a quell'account l'accesso in lettura alla chiave server.

**Sui PC studenti copiare soltanto** `lan-chat-ca.crt` e selezionarlo nel campo del certificato CA del client. Non distribuire mai la cartella `private` né la chiave privata CA/server.

## Avvio server TLS

Dopo la generazione dei certificati, avviare il server con:

```powershell
.\lan-chat-server.exe --certificate "C:\LANChat\certificates\lan-chat-server.crt" --private-key "C:\LANChat\certificates\private\server\lan-chat-server.key.pem" --port 38473
```

Consentire la porta soltanto nel profilo di rete scolastico appropriato, ad esempio:

```powershell
New-NetFirewallRule -DisplayName "LAN Chat TLS 38473" -Direction Inbound -Protocol TCP -LocalPort 38473 -Action Allow -Profile Domain,Private
```

Verificare che il nome DNS inserito nel client risolva verso l'indirizzo LAN corrente del PC docente.


Il server richiede un certificato PEM e la relativa chiave privata RSA PEM:

```powershell
.\lan-chat-server.exe --certificate C:\LANChat\server.crt --private-key C:\LANChat\server.key --port 38473
```

Il certificato deve essere emesso da una CA attendibile dai client e contenere nel SAN il nome DNS o l'indirizzo IP usato dai PC per collegarsi. Distribuire ai client soltanto il certificato CA pubblico da usare come autorità fidata; non copiare mai la chiave privata del server sui PC studenti. Proteggere la cartella che contiene la chiave privata con permessi Windows riservati all'amministratore del PC server.

Il server si lega a tutte le interfacce IPv4. L'indirizzo da inserire nei client è l'IP LAN o il nome DNS del PC che ospita il server; non viene fissato nel programma perché può cambiare con DHCP. Consentire TCP 38473 nel firewall Windows soltanto sulla rete privata scolastica.

## Dati e limiti della versione corrente

I database vengono creati nella cartella dati applicativa Windows dell'account che esegue il server. Account, gruppi e policy sono conservati in database SQLite distinti. Le password sono protette con PBKDF2. Se il database della policy è corrotto o non accessibile, il server non si avvia: non sovrascrive automaticamente le regole esistenti con valori predefiniti. La procedura PowerShell di generazione della CA e dei certificati è inclusa; restano da validare la risoluzione DNS, la distribuzione della CA e il collegamento TLS reale fra PC Windows.

La CI compila client e server, esegue i test unitari e prepara un pacchetto di anteprima Windows x64. Il superamento della CI non equivale a una prova in rete con più PC: prima dell'uso in laboratorio occorre completare la configurazione dei certificati e validare login, chat, gruppi e autorizzazioni su più macchine.

## Sicurezza

- Autenticare ogni client; non considerare il nome visualizzato del PC come identità.
- Applicare i permessi sul server sia all'invio sia alla consegna.
- Usare TLS con verifica del certificato; non ignorare gli errori TLS.
- Non distribuire mai la chiave privata del server ai client.
- Rendere esplicite le regole scolastiche su conservazione e accesso ai messaggi.
