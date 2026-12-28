# Student Connect

Student Connect is a standalone Veyon feature plugin for teacher-authorized student-to-student messaging. It has its own plugin UID, feature UID and DLL (studentconnect.dll) and is deliberately independent of Classroom Chat.

All permissions are denied by default. The teacher has a global enable/disable switch for the whole classroom. Enabling globally activates Student Connect for all computers in the current Veyon roster; the teacher can then disable individual students. Disabling globally blocks all student messaging without deleting individual permissions, pair rules, or saved groups. The teacher can also grant or revoke directed student pairs, block individual directions, and save groups.

Saving a group uses the selected PCs in the teacher roster. Applying that group is an explicit authorization: every current group member is enabled individually, every pair of members is authorized in both directions, and any previous one-way block between those members is cleared. The global disable switch remains a separate classroom-wide stop; when it is off, the teacher must enable Student Connect globally before students can chat. The student window displays the authorized peer PC names using their original display names, retains the selection while the policy is refreshed, and enables the Send button and Enter default action only when at least one peer is authorized and selected.

Student messages are relayed through the authenticated Veyon Master connection; both the sending computer's service and the recipient computer's service enforce the current allowlists.

This initial implementation provides text messages of up to 2,000 characters and up to 27 recipients per send. Attachments are not part of Student Connect and remain separate from Classroom Chat and Veyon's native FileTransfer feature.
