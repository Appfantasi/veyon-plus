# LAN Chat (standalone)

Standalone Windows x64 LAN messaging application extracted conceptually from the Veyon Plus chat feature.

This directory is intentionally independent of Veyon: it must build without Veyon headers, libraries, plugins, services, or runtime.

## Product goals

- One teacher account and at least 28 student accounts in the initial classroom profile.
- Student-to-student private conversations (for example PC 2 ↔ PC 3).
- Teacher-to-student and teacher-to-class conversations.
- Optional student group conversations.
- Teacher-controlled communication policy enforced by the server.
- One server implementation that can run either on the teacher PC or on a dedicated PC.
- Windows x64 client and server; no Internet connection required after installation.

## Server deployment modes

1. **Teacher-hosted:** the teacher application starts the server locally. The server is available while that PC and application are running.
2. **Dedicated server:** the same server executable runs on a separate always-on PC. Teacher and student applications connect as clients.

The protocol and database are identical in both modes. Moving the server must not require changing client code.

## Initial build direction

- C++ and Qt 6 Widgets / Network / SQL.
- TCP transport with TLS; certificate provisioning and trust must be part of setup, not silently bypassed.
- SQLite for classroom configuration, accounts, policy and optional message history.
- JSON messages with explicit protocol version and bounded message sizes.
- Server-authoritative authorization: clients cannot grant themselves permissions.

## Source extraction map

The current Veyon Plus implementation is in `plugins/chat/`:

- `ChatMasterDialog.*`: teacher conversation window and compact unread indicator.
- `ChatStudentDialog.*`: student conversation window and compact unread indicator.
- `ChatPlugin.*`: current Veyon FeatureMessage transport and UI lifecycle.

The two dialog implementations are useful UI references, but `ChatPlugin` is coupled to Veyon's `FeatureProviderInterface`, `FeatureMessage`, `VeyonWorkerInterface`, and `ComputerControlInterface`. Those dependencies must be replaced with standalone client/server services. The existing transport currently handles teacher↔student messaging; student↔student routing and the teacher policy engine are new work.

## Implemented foundation

- `ChatPolicy`: free, controlled and blocked student-chat modes; symmetric pair authorization; explicit pair denial; individual blocks.
- `ChatMessage`: versioned JSON message representation with required fields and a 4096-character body limit.
- `ChatRouter`: in-memory online-session registry and private-message delivery. It uses the authenticated session identity supplied by the server, not a sender ID supplied by the client, and checks the policy before delivery.
- `ChatNetworkServer`: initial TLS listener, bounded JSON framing, authenticated sessions, private-message routing and server-enforced teacher-only policy commands. Account verification is supplied through an authenticator callback; persistent accounts and server provisioning are not yet included.
- `lan-chat-client`: first Windows desktop client with TLS CA-certificate validation, login, private-message composer and a teacher tab for free/controlled/blocked mode, pair authorization/revocation and individual blocking. The client is an initial interface and is not yet a deployable classroom package.
- Automated tests cover policy decisions, authorized delivery, denied delivery, offline recipients, invalid messages and session removal.

The standalone code depends only on Qt 6 and has no Veyon dependency. The current CI compiles the client and server core and runs policy/router unit tests; it does not yet verify a live multi-PC TLS session.

## Development stages

1. **Completed foundation:** standalone policy, message model and in-process routing core with unit tests.
2. **Initial TLS server implemented:** add persistent account provisioning, password hashing/verification, certificate setup and client connection tests.
3. **Initial desktop client and teacher policy panel implemented:** TLS-verified client, private-message composer and server-authorized policy commands.
4. Add server launcher, certificate generation/trust provisioning, persistent account database and secure password hashing.
5. Complete presence/roster, teacher-student chat, group-chat controls, audit log and reconnect handling.
6. Add TCP/TLS integration tests, package Windows x64 installers and validate with multiple Windows clients before classroom deployment.

## Security and privacy

- Authenticate every client; do not trust a displayed computer name as identity.
- Enforce every permission on the server for both message send and delivery.
- Keep an auditable record of administrative policy changes.
- Make message-history retention and any teacher access to message contents explicit, configurable school policies.
- Never describe HMAC alone as encryption. Use TLS for transport confidentiality and integrity.
- Do not expose password credentials over an unencrypted connection. TLS and certificate trust must be implemented before real account login is enabled.
