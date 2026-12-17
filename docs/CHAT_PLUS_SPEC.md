# Veyon Plus Advanced Classroom Chat

## Goal

Replace the one-way TextMessage dialog with a bidirectional, always-available classroom communication system. Preserve compatibility with the existing TextMessage feature while introducing independent conversations, student-initiated help requests, groups and teacher-controlled permissions.

## Student window lifecycle and UX

The student chat window is persistent and available without waiting for a teacher message.

- Start the chat client automatically in the logged-on student's interactive Windows session when the Veyon session worker starts.
- Show a normal resizable Windows top-level window with standard minimize, maximize/restore and close controls.
- Minimize keeps the chat client connected and the window available from the taskbar.
- Close hides the window to the notification area; it does not terminate the communication component. A tray/menu command reopens it.
- A new incoming message or teacher call can restore/show the window and notify the student.
- The student can always initiate a private help request to the teacher, subject to teacher policy. This is separate from student-to-student permissions.
- Provide a visible "Chiedi aiuto al docente" / "Scrivi al docente" action and an unread-message indicator.
- The window must not be forced always-on-top. Notifications should not steal keyboard focus while the student is typing in another application.
- On logoff, close the session UI and discard session-bound credentials. On next logon, recreate the client and restore only authorized pending conversation state.
- If the chat backend is temporarily disconnected, show offline/reconnecting state and queue only a small bounded number of messages; never claim a message was delivered before acknowledgement.

## Teacher

- Start a private conversation with one selected student.
- Start a group conversation with a selected set of students.
- See active conversations, participants, sender identity, timestamps and delivery/read state.
- Reply to any student in a private teacher-student conversation.
- Receive student-initiated help requests in a prioritized inbox, with the originating PC/user and time.
- Enable/disable student-to-student messaging globally.
- Allow or deny individual directed pairs (A -> B); support symmetric pair rules as an optional convenience.
- Create/manage student groups and revoke a participant immediately.
- Pause/resume student messaging globally or per conversation.
- Close a conversation and optionally clear its visible history.
- Receive messages from students even when student-to-student chat is disabled.
- Configure whether students may initiate help requests, and optionally pause new requests during tests/lessons while preserving teacher emergency announcements.

## Student

- Chat window is available from logon, even before the teacher sends anything.
- Start a private help conversation with the teacher at any time when enabled.
- Reply to the teacher in the same conversation.
- Start a private chat with another student only when policy permits it.
- Participate in teacher-created group conversations.
- See sender identity, timestamps and message status.
- Receive a clear denial/disabled notice when policy blocks a send.
- A hidden/closed window is restored on a subsequent authorized incoming message.
- Minimize/maximize/restore/close behave like ordinary Windows windows; closing hides to tray rather than stopping the chat session.

## Security and policy requirements

- The authoritative policy is enforced on the server/service side, never only in the Master UI.
- The teacher is always allowed to contact students and receive student-to-teacher messages, unless the administrator explicitly disables student help requests.
- Student-to-student sends require: global student chat enabled, sender and recipient online/authenticated, conversation membership valid, and directed-pair/group policy allowing the send.
- Every message carries a conversation ID, message ID, authenticated sender identity, timestamp and message type.
- Do not trust a student-supplied display name; resolve identity from the authenticated Veyon connection/session.
- Validate message size and rate limits on the receiving side; render plain text only.
- Do not expose chat payloads or credentials in logs.
- Keep queues bounded; expire stale undelivered messages and report delivery failures.
- A disconnected client must not bypass a later policy revocation when it reconnects.
- Closing or hiding the UI must not disable server-side policy enforcement or message delivery.

## Protocol operations

Implement versioned chat commands for:
- RegisterSession / UnregisterSession / PresenceUpdate
- StartConversation / JoinConversation / LeaveConversation / CloseConversation
- SendMessage / MessageReceived / DeliveryReceipt / ReadReceipt
- CreateHelpRequest / AcknowledgeHelpRequest / ResolveHelpRequest
- SetGlobalPolicy / SetPairPolicy / SetGroupPolicy / RevokeMembership
- PauseConversation / ResumeConversation
- RequestConversationState / ConversationState
- Error / PolicyDenied

All commands must be validated and authorized by the server before forwarding to recipients. Include protocol version negotiation and reject unsupported versions safely.

## UI requirements

### Master

- Dedicated Chat panel with conversation list, help-request inbox and message transcript.
- New private chat and group chat actions based on selected computers.
- Student permission matrix (sender rows, recipient columns) and global enable/disable switch.
- Per-conversation pause, close and participant management.
- Delivery/read indicators, presence and clear offline/error states.
- Teacher can answer a help request directly from its notification/inbox item.

### Student

- Persistent non-modal window in the logged-on interactive session.
- Standard Windows minimize, maximize/restore and close controls; close hides to tray.
- Conversation list, transcript, text input and send action.
- Prominent help-request/private-teacher conversation entry.
- New authorized incoming messages show a notification and may restore the window without stealing focus unnecessarily.
- No arbitrary file links or rich HTML; plain text only.

## Implementation constraints

- Integrate as a native Veyon plugin built against the exact Veyon Plus core version.
- Use the existing Veyon Service/Server/Worker session architecture; UI must run in the interactive student session, not in Session 0.
- Keep communication and policy logic alive independently of whether the student window is visible.
- Preserve the existing TextMessage feature UID/behavior for legacy one-way text notifications, or provide a compatibility path while migrating.
- Do not introduce a separate LAN chat executable or external cloud dependency.
- Keep Windows x64 as the required build target.
- Do not merge to main until unit/integration tests and the Windows x64 CI artifact pass.

## Acceptance tests

1. At student logon the chat client becomes available without a teacher message.
2. Student can minimize and restore the window; connection remains active.
3. Closing the window hides it to tray; a new authorized message restores/notifies it.
4. Student can initiate a help request and teacher receives it with correct authenticated identity and PC.
5. Teacher replies and student receives it in the same conversation.
6. Teacher sends first message to a student: the chat window/notification appears and student can reply.
7. Teacher can initiate a private conversation with any selected student.
8. Student A can message B only when the server-side policy allows A -> B.
9. A denied pair remains blocked even if the student UI is manipulated or reconnects.
10. Teacher can revoke an active pair/group permission and subsequent sends are rejected.
11. Global pause blocks all student-to-student sends but preserves teacher-student communication.
12. Group messages reach only current group members.
13. Offline recipient produces a delivery failure or bounded queued state; no silent success.
14. Reconnected Master receives pending messages/receipts without duplicating messages.
15. Sender identity is derived from authenticated session, not client-supplied nickname.
16. Oversized, malformed, HTML/script and excessive-rate messages are rejected or safely rendered.
17. On student logoff, session UI and credentials are cleaned up.
18. All 28 student clients can participate without cross-conversation message leakage.


## Architecture investigation — confirmed repository APIs (17 December 2026)

The following facts were verified in the current branch source; they are the starting point for implementation, not a claim that chat has been implemented.

### Worker-to-server path

1. The session worker sends a `FeatureMessage` through `FeatureWorkerManagerConnection::sendMessage()` over its authenticated local TCP connection.
2. `FeatureWorkerManager::processConnection()` accepts only messages belonging to a registered worker whose authentication token was validated. Non-negative command messages are passed to `FeatureManager::handleFeatureMessageFromWorker()`.
3. `FeatureManager` dispatches the message to each plugin's `handleFeatureMessageFromWorker(VeyonServerInterface&, const FeatureMessage&)`.
4. The plugin can therefore receive student-side UI actions on the Server side through a supported extension point.

Relevant verified files:
- `worker/src/FeatureWorkerManagerConnection.cpp`
- `core/src/FeatureWorkerManager.cpp`
- `core/src/FeatureManager.cpp`
- `core/src/FeatureProviderInterface.h`

### Server-to-worker path

- A server plugin can use `server.featureWorkerManager().sendMessageToUnmanagedSessionWorker(message)` to start/forward to the worker in the logged-on interactive session.
- The worker receives the command through `FeatureWorkerManagerConnection::receiveMessage()`, which dispatches it to `FeatureManager::handleFeatureMessage(VeyonWorkerInterface&, ...)`.
- `VeyonWorkerInterface` also exposes `sendFeatureMessageReply(const FeatureMessage&)`, the worker-side response API.

### Master/server response path — design constraint

- `VeyonServerInterface` exposes `sendFeatureMessageReply(const MessageContext&, const FeatureMessage&)`; the reply is associated with a client request context.
- `FeatureProviderInterface::sendAsyncFeatureMessages(server, messageContext)` is an explicit hook for asynchronous/state updates on a client request.
- A message arriving from a session worker does **not** itself provide the original Master `MessageContext`. Therefore the chat implementation must not assume it can directly reply to the Master from `handleFeatureMessageFromWorker()` using a nonexistent context.
- Before implementing delivery to the teacher, inspect the Server's client request/poll lifecycle and determine how an authenticated Master connection can receive queued asynchronous chat events. A robust first design is likely server-side per-client/per-session queues drained through the existing asynchronous feature-message reply hook, but this must be validated against the actual Server implementation and connection lifecycle before coding.
- Preserve sender identity from the authenticated worker/session and bind queued messages to the correct Master connection; do not accept a student-supplied identity field as authoritative.

### Implementation decision for the next coding step

Do not start by building the student UI. First trace the Server's request dispatch and the exact `MessageContext` lifetime, then write a small protocol-path test or minimal proof-of-concept that demonstrates:
1. Master → Server → session Worker;
2. session Worker → Server plugin handler;
3. Server queued event → the correct authenticated Master connection;
4. acknowledgement/receipt without duplicate delivery.

Only after all four paths are confirmed should the chat message model, server-side authorization store and persistent student window be implemented.


## Architecture investigation — Master delivery path confirmed

Further inspection of `server/src/ComputerControlServer.cpp`, `server/src/ComputerControlServer.h`, `core/src/VeyonServerInterface.h` and `core/src/MessageContext.h` confirms the asynchronous return path:

1. The Master sends an RFB feature message. `ComputerControlServer::handleFeatureMessage()` constructs `MessageContext{socket, client}` and dispatches the request to `FeatureManager`.
2. The Server can reply to that request with `sendFeatureMessageReply(context, reply)`. The context holds guarded pointers (`QPointer`) to the I/O device and connection; it must not be retained as a long-lived raw request context.
3. Independently, `ComputerControlServer` connects `VncProxyServer::connectionSynchronized` to `sendAsyncFeatureMessages()`. That callback constructs `MessageContext{connection->proxyClientSocket()}` and invokes `FeatureManager::sendAsyncFeatureMessages()`.
4. The plugin API explicitly provides `sendAsyncFeatureMessages(server, messageContext)`. Thus the Master-side delivery mechanism for queued chat events exists: a plugin can select queued events for the current client socket and call `server.sendFeatureMessageReply(messageContext, event)`.
5. On the student machine, `VeyonWorkerInterface::sendFeatureMessageReply(reply)` is the worker-side response API. The Server's `FeatureWorkerManager::processConnection()` dispatches worker-originated messages to `handleFeatureMessageFromWorker(server, message)`.

### Required implementation safeguards

- Use the `MessageContext` supplied to each callback only for that callback; do not save it for later.
- Key pending teacher-side events by the current authenticated Master connection/socket, and remove that connection's queue/state when the connection closes. Verify the exact close lifecycle and socket identity before implementing the queue.
- Do not broadcast a student-originated private message to every Master connection. Route it only to the teacher session/connection that owns the classroom conversation.
- The worker's local TCP connection is authenticated by the per-worker token, but the chat plugin must still obtain the student's Windows session identity from trusted Server/session APIs rather than from message arguments.
- The current evidence confirms the message plumbing, not the complete student identity mapping, classroom membership model, queue lifecycle, or end-to-end reliability. Those remain explicit implementation tasks.

### Updated next coding step

Implement a narrow protocol proof in the chat plugin before building the full UI:
- Master request starts/registers the chat session and reaches the student session Worker.
- Worker sends a test event with `sendFeatureMessageReply()`.
- Server receives it in `handleFeatureMessageFromWorker()`, validates the active session and queues it for the intended Master connection.
- `sendAsyncFeatureMessages()` drains that queue through the callback's `MessageContext`.
- Disconnect clears the associated queue; reconnect requires a fresh authenticated registration.

This replaces the earlier open question about whether an asynchronous Master return path exists: **the callback and reply API are present; the remaining work is correct routing, identity, queue lifecycle and tests.**


## Identity and connection-lifecycle audit — additional constraints

The following source details were checked after the asynchronous Master path was confirmed:

- `VeyonCore::initSession()` assigns the default session ID to the Service component. For non-Service components, a session ID is read from `VEYON_SESSION_ID` or the platform's current session only when multi-session mode is enabled; otherwise it is also the default ID.
- `FeatureWorkerManager::startUnmanagedSessionWorker()` obtains the current login name through `PlatformUserFunctions::queryCurrentUserProperty(LoginName)` and launches the worker in the active desktop. That login name is used to launch the process, but it is not automatically attached to worker-originated `FeatureMessage` objects.
- The worker's local TCP token authenticates the worker process to the local Service. It does not, by itself, prove a display name or a classroom identity supplied inside a chat payload.
- `FeatureWorkerManager` indexes workers by `Feature::Uid`, not by a chat-specific student ID. The chat plugin must not assume that this map is already a per-student registry.

### Connection cleanup limitation

- `VncProxyServer` emits `connectionClosed(VncProxyConnection*)`, and `ComputerControlServer` currently connects that signal only to its tray-tooltip update.
- The generic plugin API does not expose that close signal. `MessageContext` uses `QPointer` for its socket and connection, so a plugin may use guarded socket references and prune expired queue entries when callbacks run, but it must not retain a raw `MessageContext` or raw socket pointer as a durable identity.
- Before a persistent queue is added, expose a narrow, supported server-side connection lifecycle/identity API (or implement an equally safe guarded-reference strategy). The API must identify the authenticated Master principal and the specific client connection; IP address alone is not a sufficient ownership key.

### Consequence for the first C++ change

The first implementation change should be a small core/server API addition that exposes authenticated Master connection identity and close lifecycle to feature plugins. Then the chat plugin can maintain per-connection bounded queues and discard them on disconnect. The student Worker registration must bind to a trusted session/login identity established by the Service, not a student-provided argument. Until this contract exists, implementing the UI or a message broadcast would create a routing/security defect.
