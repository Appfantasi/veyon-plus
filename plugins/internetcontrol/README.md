# Internet Control - Veyon Plus 4.11.7 (Windows x64)

Plugin C++/Qt 6 per Windows x64, con le azioni **Blocca Internet** e **Ripristina Internet**.

- Blocca: elimina esclusivamente la regola `VeyonBloccoInternet`, poi la ricrea in Windows Defender Firewall come regola in uscita, azione Block, profilo Any, usando gli intervalli remoti richiesti.
- Ripristina: elimina esclusivamente la regola `VeyonBloccoInternet`; non modifica le altre regole firewall e non modifica i profili.
- Il server inoltra il messaggio al Managed System Worker con `sendMessageToManagedSystemWorker()`; il Worker opera con privilegi SYSTEM.
- `netsh.exe` viene avviato tramite `CreateProcessW`, usando il percorso assoluto ottenuto da `GetSystemDirectoryW`, senza shell e senza finestra visibile.
- `INetFwPolicy2` verifica i profili Domain, Standard/Private e Public. Il plugin non li attiva: per confermare il blocco devono risultare tutti attivi.

## Compilazione

Prerequisiti: Veyon Plus basato su Veyon 4.11.7, Qt 6 e toolchain MSYS2 UCRT64 x64.

Da MSYS2 UCRT64, dalla radice del repository:

```bash
cmake -S . -B build -G Ninja \
  -DCMAKE_BUILD_TYPE=RelWithDebInfo \
  -DCMAKE_SYSTEM_PROCESSOR=x86_64 \
  -DWITH_QT6=ON

cmake --build build --target internetcontrol
```

La DLL attesa è `build/plugins/internetcontrol/internetcontrol.dll`. Il workflow Windows x64 del branch `feature/internet-control` genera il pacchetto completo, esegue Microsoft Defender e produce il manifest SHA-256.

## Installazione e collaudo

1. Prova prima su un solo PC Windows 11 x64 e tieni disponibile un accesso di gestione indipendente.
2. Verifica che il firewall sia attivo nei profili Domain, Private/Standard e Public.
3. Copia `internetcontrol.dll` nella cartella plugin della stessa versione Veyon su Master e Worker (normalmente `C:\\Program Files\\Veyon\\plugins`).
4. Riavvia il servizio Veyon sui PC studenti e riapri Veyon Master.
5. Seleziona un PC e attiva **Blocca Internet**.
6. Verifica la regola:
   ```cmd
   netsh advfirewall firewall show rule name=VeyonBloccoInternet
   ```
7. Prova un sito Internet e controlla che Veyon Master continui a comunicare con il PC sulla LAN.
8. Attiva **Ripristina Internet** e verifica che la regola sia stata rimossa con lo stesso comando `show rule`.

## Intervalli remoti bloccati

```text
1.0.0.0-9.255.255.255,
11.0.0.0-126.255.255.255,
128.0.0.0-169.253.255.255,
169.255.0.0-172.15.255.255,
172.32.0.0-192.167.255.255,
192.169.0.0-223.255.255.255,
2000::/3
```

## Limiti della soluzione

- **Proxy su un altro PC LAN**: il browser può raggiungere il proxy usando un indirizzo locale non incluso negli intervalli bloccati; il proxy inoltra il traffico a Internet dal proprio PC e può quindi aggirare il blocco client.
- **Proxy sullo stesso PC**: la connessione browser-proxy su loopback resta consentita, ma le connessioni Internet pubbliche avviate dal processo proxy sono soggette alla stessa regola.
- **VPN**: una VPN con endpoint pubblico compreso negli intervalli bloccati normalmente non può stabilire/mantenere il tunnel. Una VPN collegata a un gateway privato/LAN che inoltra il traffico per conto del client può aggirare il blocco.
- **Studenti amministratori locali**: possono eliminare la regola, disabilitare il firewall o modificare le policy. Il Worker SYSTEM non rende la regola resistente a un amministratore locale.
- **IPv6**: è bloccato il prefisso `2000::/3`; indirizzi di traduzione/NAT64 o altri prefissi instradabili fuori da tale intervallo non sono coperti.
- **LAN con IP pubblici**: la lista esclude gli intervalli privati e speciali indicati. Se la LAN usa indirizzi pubblici inclusi negli intervalli bloccati, anche Veyon verso quegli indirizzi può essere bloccato.
- **DNS**: un resolver DNS pubblico cade negli intervalli bloccati; un resolver raggiunto tramite IP privato LAN resta raggiungibile.
- **GPO**: Microsoft specifica che `INetFwPolicy2::get_FirewallEnabled` restituisce lo stato locale e che il risultato effettivo può differire a causa delle Group Policy. La GPO può anche impedire la fusione delle regole locali.
- **Filtri di terze parti**: firewall, VPN e filtri di sicurezza esterni possono modificare il risultato effettivo.

La conferma del Worker significa che netsh ha creato/rimosso la regola e i tre profili sono stati verificati; non certifica ogni possibile percorso di rete. Il collaudo va svolto su PC reali del laboratorio.
