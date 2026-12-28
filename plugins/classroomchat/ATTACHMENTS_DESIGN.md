# Classroom Chat attachments — implementation design

This document defines the first attachment-transfer implementation for Classroom Chat.
It is intentionally separate from the standalone File Transfer feature: attachments must
work when the File Transfer plugin is not installed.

## User-visible behavior

- A paperclip action is available in both the teacher and student chat windows.
- Teacher to student: send to the currently selected student, or to the currently
  selected roster/group as independent per-student transfers. Never use a class-wide
  unauthenticated broadcast.
- Student to teacher: upload only to the teacher conversation that is already open.
- A transcript entry records the sender, safe display filename, size, and final result.
- Transfers have progress, cancel, success, and failure states. Receiving a file never
  launches it automatically.
- The existing Distribute and Collect actions remain independent and unchanged.
- Student-to-student transfers are not supported.

## Transport and routing

Use new commands under the existing ClassroomChat feature UID. The transport is carried
over the authenticated Veyon feature-message channel and bound to the existing
ConversationId. The service must route teacher-originated messages only to the worker
associated with the same authorized MessageContext. Worker-originated chunks and receipts
must return only to that conversation's authenticated Master context.

A transfer consists of:
1. Offer: transfer ID, conversation ID, sanitized display name, declared byte size,
   chunk size, and SHA-256 digest.
2. Accept or reject: receiver validates policy and available destination space.
3. Chunk: transfer ID, monotonically increasing chunk index, and bounded byte payload.
4. Finish: receiver verifies exact byte count and SHA-256 before atomically committing.
5. Receipt or cancel: final outcome is reflected in the chat transcript.

Do not place the entire file in one FeatureMessage. Use bounded chunks (initial target:
64 KiB) and allow only a small bounded number of outstanding chunks per transfer.

## Implemented safety limits

- Per-file maximum: 2 GiB (2,147,483,648 bytes). The limit is checked by the
  feature protocol, the sender and the receiver.
- Transfer chunk size: 64 KiB. File contents are never sent as one unbounded
  FeatureMessage.
- Reject empty names, path separators, dot segments, control characters, and invalid
  metadata. Store using a generated transfer ID and a sanitized basename, never a
  sender-supplied path.
- Write to a temporary file in the final destination directory and commit atomically
  only after size and SHA-256 validation.
- Never overwrite an existing file silently. Generate a collision-safe destination name
  or ask the receiving user before replacement.
- Bound active transfers, pending offers, chunk sizes, and idle lifetime. Clean up
  incomplete temporary files on cancel, timeout, disconnect, or plugin shutdown.
- Apply current chat policy: disabled/closed/suspended conversations and blocked
  student writing/replies must not be used to bypass administrative controls.
- A student upload is accepted only from the worker authenticated for that conversation.
  A teacher upload is accepted only from the Master connection that owns that context.
- Validate all IDs, direction, conversation ownership, sequence numbers, byte counts,
  and digest before accepting data.

The user-facing file selectors list common text/data formats, PDF and Office/OpenDocument
files, ZIP and other common archives, Adobe project/design formats, images, and common
audio/video formats. A separate "All files" selector remains available. The file extension
is not an acceptance allowlist: any extension may be sent when the filename and transfer
metadata pass validation and the file is within the 2 GiB size limit.

## Destination policy

Use a dedicated Classroom Chat attachments folder under the receiving Windows user's
Documents area (with a configurable destination added later). Separate incoming teacher
files from student submissions, and create per-student subfolders on the teacher PC.
Keep attachments outside the transcript database; persist only safe metadata and result
status. Do not retain authentication tokens or connection objects in persistent settings.

## Implementation stages

1. Add protocol enums, metadata validation, transfer state, and bounded chunk handling.
2. Add teacher and student attachment UI, file selection, progress, and cancellation.
3. Add authenticated server routing in both directions and durable receive/verification.
4. Add transcript entries, collision handling, cleanup, and operational diagnostics.
5. Build Windows x64, inspect packaging, then test on one teacher PC and one student PC
   before any classroom rollout.

A successful CI build is not a functional transfer test. Do not mark this feature complete
until both directions, cancellation, corrupted/incomplete transfer, disconnect cleanup,
and administrative blocking have been exercised on real Windows PCs.
