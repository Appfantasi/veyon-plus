# Official Veyon compatibility work

Target: official Veyon 4.11.7 (Windows x64).

This branch is an isolated compatibility track. It must not change existing Veyon Plus branches, tags, or published releases.

## Initial source audit

- The plugin build helper exports a build-version symbol. Veyon 4.11.5 and newer require plugins to match the installed Veyon version exactly. This is a version check, not proof that a plugin was built against the official source tree.
- The Veyon Plus tree changes `core/src/VeyonServerInterface.h` by adding the virtual method `isMessageContextAuthorized(const MessageContext&) const`.
- The official Veyon 4.11.7 interface does not contain that method.
- Classroom Chat, Student Connect, Internet Control, and USB Storage Control call this added method. Demo also uses the server interface and must be checked against the exact upstream interface layout.
- Because the added method is virtual, compiling these plugins against the fork and loading them into the official binary is unsafe: the interface ABI/vtable layout differs.
- Webcam does not call the added authorization method in the inspected implementation, but still requires a full dependency/API and runtime compatibility review.

## Required implementation work

1. Keep all work on this branch and base the compatibility target on the official Veyon 4.11.7 source/API.
2. Remove plugin dependencies on fork-only virtual methods without weakening authentication or access-control checks.
3. Review every plugin's CMake linkage, exported symbols, Qt/Veyon dependencies, worker protocol, and runtime file requirements.
4. Build against the exact official Veyon 4.11.7 toolchain and verify plugin loading on an unmodified official installation.
5. Test teacher/student communication and authorization boundaries before declaring any plugin compatible.

## Status

Audit/branch initialization only. No plugin has yet been certified or modified for official compatibility. No build or installer has been produced by this branch.
