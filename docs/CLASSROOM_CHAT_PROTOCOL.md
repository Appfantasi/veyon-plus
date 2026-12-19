# Classroom Chat — protocol and component design

Status: design notes for planned protocol extensions. The Classroom Chat prototype now builds as a standalone Windows x64 plugin, but it has not yet been validated in a clean Veyon installation or a physical lab.
Target: Veyon 4.11.7 / Windows x64.

## Why this is not a Master-only DLL

Veyon loads a feature plugin into its relevant application components. The same plugin module must therefore provide component-specific behavior:
- Master: teacher window, private conversation and class broadcast.
- Server: authorize and route messages between authenticated connected computers.
- Worker: show the student's persistent chat window and handle messages in the logged-in interactive session.

The existing `FeatureProviderInterface` supports Master/Server/Worker message handling. The worker interface currently exposes `sendFeatureMessageReply()` for replies to an incoming feature message; it does not expose a general unsolicited send API. Therefore student-initiated help cannot be implemented by pretending that a Worker reply is a new independent message. The transport path for student-originated messages must be designed against the existing Veyon server/session APIs or a separately authenticated channel, and verified before implementation.

## Functional requirements

### Teacher side
- Conversation list keyed by authenticated computer identity.
- Private message to one selected student.
- Broadcast to selected students or the whole class.
- Delivery status: queued, delivered, failed; do not claim read status unless the student client explicitly acknowledges it.
- Bounded in-memory history per session.

### Student side
- Persistent, non-modal window in the interactive user session.
- Student can initiate a help request without first receiving a teacher message.
- Minimize, maximize/restore and close controls.
- Reopen via a visible tray/taskbar entry or Veyon client action; closing the window must not silently disable the student's ability to ask for help.
- Clear teacher identity and connection status.

## Message envelope

Every message must carry:
- protocol version;
- random session identifier;
- unique message UUID;
- sender and recipient computer identifiers derived from authenticated Veyon context (not trusted from arbitrary UI text);
- message kind (text, help-request, acknowledgement);
- UTC timestamp;
- UTF-8 body with a strict maximum length;
- optional acknowledgement reference.

Reject malformed, oversized, stale-session and unauthorized messages. Never log message bodies, authentication tokens or secrets by default.

## Delivery and security rules

1. Reuse Veyon's authenticated control connection where its API supports the required direction.
2. Do not expose an unauthenticated UDP/TCP chat listener on student PCs.
3. Do not trust a sender identity supplied only in the message payload.
4. Rate-limit help requests and broadcasts.
5. Bound queues and history to avoid memory exhaustion.
6. Treat broadcast as an explicit teacher action and show the target count before sending.
7. Do not include file transfer in the first chat release.

## Implementation gates

- Gate 1: document a supported student-to-server message path from Veyon 4.11.7 source.
- Gate 2: implement and test the protocol codec and authorization checks.
- Gate 3: implement Master UI and Worker persistent window.
- Gate 4: end-to-end test one teacher and one student, then one teacher and the 28-PC lab.
- Gate 5: package the plugin only after the DLL loads in each required Veyon component.

## Known API facts

- `PluginInterface` requires plugin UID, plugin version, name, description, vendor and copyright.
- `FeatureProviderInterface` requires a feature list and `controlFeature()`.
- Feature messages use `FeatureMessage` and Veyon's existing feature routing.
- `VeyonWorkerInterface` currently exposes `sendFeatureMessageReply()`; it is a reply API, not an arbitrary outbound message API.
- PluginManager verifies the exported `veyonPluginBuildVersion()` against the host's exact Veyon major/minor/patch build.

This document intentionally records the transport limitation instead of introducing an unverified backchannel.


## Current prototype checkpoint

The current plugin implements private teacher/student conversations with a distinct conversation UUID per selected computer. The Master UI keeps a separate, bounded in-memory transcript (up to 500 displayed entries) for each computer and switches the visible transcript through the student selector. This is a local UI/history improvement; it does not add multi-recipient broadcast, student groups, or student-to-student routing.

The worker-originated help and student reply path still requires end-to-end verification against a clean Veyon 4.11.7 installation. A successful DLL/installer build is not proof of message delivery or session-lifecycle correctness.
