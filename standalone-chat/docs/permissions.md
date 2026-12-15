# LAN Chat authorization model

## Communication modes

- `free`: students may start private conversations with any active student.
- `controlled`: students may communicate only with explicitly authorized peers or groups.
- `blocked`: all student-to-student communication is denied.
- Teacher-to-student communication is governed by a separate teacher policy and remains available when student chat is blocked, unless the administrator explicitly disables it.

## Pair authorization

A pair is an unordered relationship: authorizing Student A ↔ Student B permits both A-to-B and B-to-A messages. The server stores stable user IDs, not display names or IP addresses.

The teacher can:
- authorize or revoke one pair;
- select several pairs in one operation;
- block a specific pair even in free mode (explicit deny takes precedence);
- suspend all student conversations temporarily;
- restore the previous mode and pair rules;
- disable group conversations independently;
- block a student account, preventing that account from sending and receiving student messages.

## Enforcement rules

Every send request is checked by the server:
1. sender is authenticated and active;
2. recipient is authenticated and active;
3. classroom membership permits the conversation;
4. global mode allows student chat;
5. neither endpoint nor the pair is blocked;
6. group policy permits the target group.

A denied message is not forwarded or queued for later delivery. The client receives a clear reason code. Existing sessions are re-evaluated immediately after a teacher changes a rule.

## Privacy and administration

Policy-change events are auditable. Message content retention is a separate setting from policy auditing. Access to message contents by teachers must be explicitly defined by the school and disclosed to users; it is not assumed by this authorization model.
