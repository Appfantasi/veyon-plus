# Veyon Plus chat source audit

Audited branch: `veyon_plus-development` at commit `22cbc590aec3ec35d73fb529775cab928d85ba8d`.

## What can be reused

- The teacher and student Qt dialog layouts and interaction patterns.
- Italian labels, message formatting and compact unread-message indicator.
- The concept of separate private conversation windows.

## What cannot be copied unchanged

`ChatPlugin` is a Veyon plugin. It uses Veyon feature UIDs, FeatureMessage commands, server/worker interfaces and computer-control interfaces. It must not be linked into the standalone program.

The current message commands are `OpenChat`, `MasterMessage`, `StudentMessage`, and `StudentStatus`. They represent the current teacher/student path; they do not implement general student-to-student routing, account management, groups or teacher-controlled pair permissions.

## Extraction approach

Refactor UI dialogs to depend on a small standalone chat-client interface (send message, receive message, presence, conversation list) rather than `ChatPlugin`. Build a separate server-side router and policy service. Keep the Veyon plugin unchanged while the standalone implementation is developed and tested.
