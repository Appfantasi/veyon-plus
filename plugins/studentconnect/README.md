# Student Connect

Student Connect is a standalone Veyon feature plugin for teacher-authorized student messaging. It has its own plugin UID, feature UID and DLL (studentconnect.dll) and is deliberately independent of Classroom Chat.

All permissions are denied by default. The teacher has a global enable/disable switch for the whole classroom. Enabling globally activates Student Connect for all computers in the current Veyon roster; the teacher can then disable individual students. Disabling globally blocks all student messaging without deleting individual permissions, pair rules, or saved groups. The teacher can also grant or revoke directed student pairs, block individual directions, and save groups.

Applying a group is an explicit authorization: every current group member is enabled individually, every pair of members is authorized in both directions, and any previous one-way block between those members is cleared.

The student roster distinguishes visibility from messaging permissions. It lists the teacher (a virtual contact over the authenticated Veyon Master connection) and all other individually enabled PCs. Contacts whose pair has not been authorized are shown as not authorized and cannot be selected. The teacher is always a permitted contact while the student's Student Connect policy is enabled; messages sent to the teacher are shown in the teacher's Student Connect event transcript and retained for later viewing. Student-to-student messages remain restricted by the directed pair/group allowlists.

Student policies deliver three separate lists to each client: visible peers, permitted recipients, and permitted senders. The client UI uses the visible list for display and the recipient list for send authorization; the service enforces the same recipient allowlist before relaying messages through the authenticated Veyon Master connection.

This implementation provides text messages of up to 2,000 characters and up to 28 recipients per send, covering a teacher plus the other 27 PCs in a 28-student workstation setup. Attachments are not part of Student Connect and remain separate from Classroom Chat and Veyon's native FileTransfer feature.
