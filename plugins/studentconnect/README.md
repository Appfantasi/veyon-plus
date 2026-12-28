# Student Connect

Student Connect is a standalone Veyon feature plugin for teacher-authorized student-to-student messaging. It has its own plugin UID, feature UID and DLL (studentconnect.dll) and is deliberately independent of Classroom Chat.

All permissions are denied by default. The teacher has a global enable/disable switch for the whole classroom. Enabling globally activates Student Connect for all computers in the current Veyon roster; the teacher can then disable individual students. Disabling globally blocks all student messaging without deleting individual permissions, pair rules, or saved groups. The teacher can also grant or revoke directed student pairs, block individual pairs, and save groups. Applying a group grants directed communication between enabled members. Student messages are relayed through the authenticated Veyon Master connection; both the sending computer's service and the recipient computer's service enforce the current allowlists.

This initial implementation provides text messages of up to 2,000 characters and up to 27 recipients per send. Attachments are not part of Student Connect and remain separate from Classroom Chat and Veyon's native FileTransfer feature.


