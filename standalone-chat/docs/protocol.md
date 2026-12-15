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

## Core message types

- `auth.hello`, `auth.challenge`, `auth.result`
- `presence.snapshot`, `presence.changed`
- `chat.send`, `chat.deliver`, `chat.ack`, `chat.denied`
- `group.create`, `group.update`, `group.invite`
- `admin.policy.get`, `admin.policy.set`
- `admin.pair.allow`, `admin.pair.revoke`, `admin.user.block`
- `admin.audit.query`
- `session.ping`, `session.close`

## Routing

All student messages are routed through the server. Clients never open peer-to-peer sockets. This enables central authorization, presence, reliable delivery, audit events and both deployment modes using the same client configuration.
