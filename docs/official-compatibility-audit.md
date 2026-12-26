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

## Implemented: ABI-safe message authorization

- Restored `core/src/VeyonServerInterface.h` to the exact official Veyon 4.11.7 header, removing the fork-only virtual method.
- Moved the authorization predicate into a private, non-virtual `ComputerControlServer` helper. This does not add a slot to the public `VeyonServerInterface` vtable.
- The server now checks the exact client/socket pair and requires protocol state `Running`, successful authentication, and successful access control before dispatching a feature message.
- Replies, asynchronous feature notifications, and framebuffer update interval changes are revalidated in the server. Invalid feature channels are closed fail-closed.
- Classroom Chat and Student Connect no longer call the fork-only virtual method. Their stored contexts are checked for object lifetime; the server remains the authority for whether a socket may be used.
- This branch's current baseline contains Classroom Chat, Student Connect, Demo, Webcam, and native FileTransfer. Internet Control and USB Storage Control are developed on separate branches and still need to be ported/reviewed independently.


### Public API comparison already completed

The following plugin-facing headers were compared byte-for-byte with official Veyon tag `v4.11.7` and were identical after restoring `VeyonServerInterface.h`: `FeatureProviderInterface.h`, `FeatureMessage.h`, `FeatureWorkerManager.h`, `MessageContext.h`, `VeyonWorkerInterface.h`, `VeyonMasterInterface.h`, `ComputerControlInterface.h`, `PluginInterface.h`, `VeyonCore.h`, `VeyonConfiguration.h`, `Feature.h`, `PluginManager.h`, `VncServerClient.h`, `AccessControlProvider.h`, `CryptoCore.h`, and `PlatformPluginInterface.h`. The upstream `BuildVeyonPlugin.cmake`, `core/CMakeLists.txt`, `plugins/CMakeLists.txt`, and `server/CMakeLists.txt` also match byte-for-byte.

The Webcam and Demo-audio plugin CMake files now explicitly request Qt 6 Multimedia when those Windows x64 add-ons are enabled, so the plugin targets do not depend on a fork-only top-level Qt component declaration.

## Remaining implementation and verification

1. Compare all plugin-facing Veyon headers and symbols with official tag `v4.11.7`, not only `VeyonServerInterface`.
2. Review every included plugin's CMake linkage, exported symbols, Qt/Veyon dependencies, worker protocol, and runtime file requirements.
3. Build against the exact official Veyon 4.11.7 toolchain and verify plugin loading on an unmodified official installation.
4. Test teacher/student communication, revocation of access, stale connection handling, asynchronous replies, and authorization boundaries.
5. Port Internet Control and USB Storage Control on their own branches after the shared server-side design is validated.

## Status

Phase 1 (ABI-safe authorization refactor) is committed. The initial CI attempts exposed and fixed a Windows Qt translation command-length issue; the latest attempt passed translation generation but stopped on a strict GCC warning in upstream UltraVNC. No official compatibility installer or runtime validation has succeeded yet. No plugin is certified as compatible.

## Isolated official-source build

A manual-only workflow, `.github/workflows/official-compatibility.yml`, checks out the official `veyon/veyon` tag `v4.11.7`, overlays only the add-on source directories, and builds the DLLs against that upstream source tree. It runs Microsoft Defender signature updates and scans the installer plus all four add-on DLLs before creating a ZIP with a SHA-256 manifest. It does not publish a GitHub Release or create a tag. The workflow runs automatically on pushes to this branch and can also be started manually. Builds against the official source tree are still in validation; no plugin is certified compatible until a full package build and runtime testing succeed.

## File-transfer requirements checked

The Classroom Chat attachment implementation in this branch declares a 2 GiB maximum in both sender and receiver and exposes Adobe-related file filters (including PSD/PSB, AI/AIT/EPS, INDD/INDT/IDML, PRPROJ/AEP/AEPX and PDF). The official-source compatibility package includes this Classroom Chat plugin. The native `plugins/filetransfer` directory has the same file set as official Veyon 4.11.7; the principal transfer/controller/worker sources checked against upstream were identical. The package does not replace the native FileTransfer plugin.


## Windows translation generation fix (2026-12-26)

The first two official-source build attempts failed while generating upstream
`translations/*.ts`, even though the MSYS2 `lupdate` and `lrelease` preflight
checks passed. Inspection of upstream `translations/CMakeLists.txt` and
`cmake/modules/CreateTranslations.cmake` showed that the upstream helper puts
all 558 C++/header/UI/QML source paths into a single `lupdate` command. The
expanded command is approximately 88,000 characters, which exceeds the Windows
`cmd.exe` command-line limit when Ninja invokes the generated batch file.

The compatibility workflow now overlays a build-only copy of
`CreateTranslations.cmake` which writes the same source paths to a line-based
list file and invokes Qt `lupdate` with its documented `@list-file` syntax.
The translation-generation targets and `lrelease` steps remain enabled; this
does not alter Veyon's runtime source code or disable translations. This fix
must be validated by a new Windows build before compatibility can be claimed.


## Windows compiler warning isolated (2026-12-26)

After the translation list-file workaround succeeded, the official-source build
reached the C++ compilation stage and stopped in the unmodified upstream
UltraVNC source `3rdparty/ultravnc/winvnc/winvnc/vnckeymap.cpp:1078`.
The current MSYS2 GCC reports `childCount` as set but unused
(`-Wunused-but-set-variable`); upstream Veyon enables `-Werror`, so this
single warning became fatal. The compatibility build now passes the narrowly
scoped compiler option `-Wno-error=unused-but-set-variable`. This downgrades
only that warning while retaining `-Werror` for all other diagnostics and
does not edit the official Veyon or UltraVNC source. The next Windows build
must validate this adjustment; Defender scanning and packaging remain
mandatory and have not yet run for the compatibility build.


## Second upstream UltraVNC compiler warning isolated (2026-12-26)

The subsequent build passed the previous C++ warning but then failed compiling
upstream `3rdparty/ultravnc/common/d3des.c`. GCC 16 reports its historical
K&R-style function definitions as `-Werror=old-style-definition`. The
compatibility build now passes `-Wno-error=old-style-definition` through
`CMAKE_C_FLAGS`, separately from the prior C++ option. This downgrades only
that C warning; the build retains `-Werror` for all other diagnostics and
does not edit upstream UltraVNC source. The next complete build must validate
the change. Defender scanning and packaging remain mandatory.


## Windows packaging shell correction (2026-12-26)

Official compatibility run #8 completed all 394 compile/link steps, including the
four add-on DLLs and translations. The C and C++ UltraVNC diagnostics were warnings
after the narrowly-scoped `-Wno-error` options took effect. The failure occurred
after compilation: upstream `cmake/modules/WindowsInstaller.cmake` defines
`windows-binaries` as many Unix shell commands (`rm`, `mkdir -p`, `cp`,
`find -exec`, `mv`, `todos`) chained into one custom command. Under the
Windows Ninja generator this command was dispatched through `cmd.exe`, which
ended with `The syntax of the command is incorrect.`

The compatibility build no longer calls that upstream custom target. It builds
the normal Ninja default targets, then invokes a dedicated MSYS2 Bash packaging
helper (`.ci/windows/package-official-veyon.sh`) which stages the same upstream
Windows runtime layout and invokes the generated NSIS script with `makensis`.
The original upstream Veyon source tree is not edited apart from the existing
build-only translation-helper overlay. The next run must prove that DLL staging,
NSIS installer creation, Defender scanning and ZIP/manifest packaging all pass.
No installer or package is considered produced until that run succeeds.
