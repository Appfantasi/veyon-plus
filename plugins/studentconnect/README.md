# Student Connect

Student Connect is a standalone Veyon feature plugin for teacher-authorized student-to-student messaging. It has its own plugin UID, feature UID and DLL (studentconnect.dll) and is deliberately independent of Classroom Chat.

All permissions are denied by default. The teacher enables student clients, grants or revokes directed student pairs, blocks individual pairs, and can save groups. Applying a group grants directed communication between enabled members. Student messages are relayed through the authenticated Veyon Master connection; both the sending computer's service and the recipient computer's service enforce the current allowlists.

This initial implementation provides text messages of up to 2,000 characters and up to 27 recipients per send. Attachments are not part of Student Connect and remain separate from Classroom Chat and Veyon's native FileTransfer feature.


## Modalità test locale

Nel pannello docente è disponibile **Apri finestra studente di prova (solo locale)**.
La finestra simula lo studente A sul PC docente e due destinatari fittizi (B e C). Seleziona
uno o entrambi i destinatari, scrivi un messaggio e premi **Invia**: il transcript mostra
l'invio e una risposta simulata per ciascun destinatario.

Questa modalità serve esclusivamente a verificare la finestra, la selezione multipla,
l'abilitazione del pulsante e il transcript. Non apre connessioni, non usa le autorizzazioni
reali, non invia pacchetti di rete e non simula un test end-to-end tra due agenti. È disattivata
per impostazione predefinita, resta attiva solo finché non si preme **Esci dalla modalità test locale**
e non modifica le policy salvate. Per il collaudo reale restano necessari almeno due PC studente
distinti, collegati al Master e autorizzati dal docente.
