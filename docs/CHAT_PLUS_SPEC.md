# Veyon Plus Advanced Classroom Chat

## Goal

Replace the one-way TextMessage dialog with a bidirectional classroom chat while preserving the existing behavior: a student's chat window is created/shown when the teacher starts a conversation or sends the first message.

## Required user-visible behavior

### Teacher
- Start a private conversation with one selected student.
- Start a group conversation with a selected set of students.
- See active conversations, participants, sender identity, timestamps and delivery/read state.
- Reply to any student in a private teacher-student conversation.
- Enable/disable student-to-student messaging globally.
- Allow or deny individual directed pairs (A -> B); support symmetric pair rules as an optional convenience.
- Create/manage student groups and revoke a participant immediately.
- Pause/resume student messaging globally or per conversation.
- Close a conversation and optionally clear its visible history.
- Receive messages from students even when student-to-student chat is disabled.

### Student
- The chat window opens on the first teacher message or when the teacher starts a chat for that student; it is not required to remain permanently open.
- Reply to the teacher in the same conversation.
- Start a private chat with another student only when policy permits it.
- Participate in teacher-created group conversations.
- See sender identity, timestamps and message status.
- Receive a clear denial/disabled notice when policy blocks a send.
- Reopen a closed window when a new authorized message arrives.

## Security and policy requirements

- The authoritative policy is enforced on the server/service side, never only in the Master UI.
- The teacher is always allowed to contact students and receive student-to-teacher messages.
- Student-to-student sends require: global student chat enabled, sender and recipient online/authenticated, conversation membership valid, and directed-pair/group policy allowing the send.
- Every message carries a conversation ID, message ID, authenticated sender identity, timestamp and message type.
- Do not trust a student-supplied display name; resolve identity from the authenticated Veyon connection/session.
- Validate message size and rate limits on the receiving side; render plain text only.
- Do not expose chat payloads or credentials in logs.
- Keep queues bounded; expire stale undelivered messages and report delivery failures.
- A disconnected client must not bypass a later policy revocation when it reconnects.

## Protocol operations

Implement versioned chat commands for:
- StartConversation / JoinConversation / LeaveConversation / CloseConversation
- SendMessage / MessageReceived / DeliveryReceipt / ReadReceipt
- SetGlobalPolicy / SetPairPolicy / SetGroupPolicy / RevokeMembership
- PauseConversation / ResumeConversation
- RequestConversationState / ConversationState
- Error / PolicyDenied

All commands must be validated and authorized by the server before forwarding to recipients. Include protocol version negotiation and reject unsupported versions safely.

## UI requirements

### Master
- Dedicated Chat panel with conversation list and message transcript.
- New private chat and group chat actions based on selected computers.
- Student permission matrix (sender rows, recipient columns) and global enable/disable switch.
- Per-conversation pause, close and participant management.
- Delivery/read indicators and clear offline/error states.

### Student
- Reusable non-modal chat window with transcript, input field and send action.
- Window is shown on authorized incoming conversation/message.
- A closed window is shown again on a subsequent authorized incoming message.
- No arbitrary file links or rich HTML; plain text only.

## Implementation constraints

- Integrate as a native Veyon plugin built against the exact Veyon Plus core version.
- Preserve the existing TextMessage feature UID/behavior for legacy one-way text notifications, or provide a compatibility path while migrating.
- Do not introduce a separate LAN chat executable or external cloud dependency.
- Keep Windows x64 as the required build target.
- Do not merge to main until unit/integration tests and the Windows x64 CI artifact pass.

## Acceptance tests

1. Teacher sends first message to a student: student chat window opens and can reply.
2. Student reply appears in the correct teacher conversation.
3. Teacher can initiate a private conversation with any selected student.
4. Student A can message B only when the server-side policy allows A -> B.
5. A denied pair remains blocked even if the student UI is manipulated or reconnects.
6. Teacher can revoke an active pair/group permission and subsequent sends are rejected.
7. Global pause blocks all student-to-student sends but preserves teacher-student communication.
8. Group messages reach only current group members.
9. Offline recipient produces a delivery failure or bounded queued state; no silent success.
10. Reconnected Master receives pending messages/receipts without duplicating messages.
11. Sender identity is derived from authenticated session, not client-supplied nickname.
12. Oversized, malformed, HTML/script and excessive-rate messages are rejected or safely rendered.
13. All 28 student clients can participate without cross-conversation message leakage.
