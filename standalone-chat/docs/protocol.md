# LAN Chat protocol outline

## Transport

- TCP with TLS for authenticated, encrypted transport.
- The server listens on a configurable LAN interface and port.
- The client validates the server certificate using a provisioned trust anchor or an explicitly approved certificate fingerprint.
- No silent fallback to plaintext.

## Framing

UTF-8 JSON, one bounded JSON object per line. Each frame includes:
- `v`: protocol version;
- `id`: request/message identifier;
- `type`: message type;
- `payload`: type-specific data.

The implementation must cap frame size, validate all required fields and reject unknown mandatory protocol versions.

## Implemented message types

- `login`, `login_result`
- `presence_snapshot`: sent after successful login with the current online user IDs.
- `presence_changed`: broadcast when an authenticated user connects or disconnects.
- `student_message`, `message_result`
- `admin_policy_set`, `admin_pair_allow`, `admin_pair_revoke`, `admin_pair_deny`
- `admin_user_block`, `admin_user_unblock`, `admin_groups_set`
- `admin_result`

## Planned message types

- `group.create`, `group.update`, `group.invite`
- `admin.audit.query`
- `session.ping`, `session.close`

## Routing

All student messages are routed through the server. Clients never open peer-to-peer sockets. Presence is derived from authenticated live sessions, not from user-supplied IP addresses or display names. The roster is informational; the server remains authoritative for authorization and message delivery.
