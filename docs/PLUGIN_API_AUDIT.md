# Veyon 4.11.7 plugin API audit

Date: 2026-12-18
Branch: feature/veyon-plus-plugin-pack
Target: Windows x64, Veyon 4.11.7

## Verified build contract

The repository's `cmake/modules/BuildVeyonPlugin.cmake` defines `build_veyon_plugin(TARGET SOURCES ...)`:

- creates a MODULE library (or SHARED in test builds);
- links the plugin to `veyon-core`;
- adds the generated `veyonPluginBuildVersion()` source;
- installs the module into `${VEYON_INSTALL_PLUGIN_DIR}`;
- uses the Veyon build's own compiler, Qt and compile definitions.

The generated build-version symbol is checked by PluginManager. The source comment explicitly states that there is no ABI compatibility between Veyon releases and plugins built for another full version are refused. Therefore the plugin DLLs must be built in the same Veyon 4.11.7 source/build environment; a standalone generic Qt DLL project is not a valid substitute.

## Required interfaces

`core/src/PluginInterface.h` requires:
- `uid()`
- `version()`
- `name()`
- `description()`
- `vendor()`
- `copyright()`

The plugin QObject must advertise the exact interface IID:
`io.veyon.Veyon.Plugins.PluginInterface`.

Feature plugins additionally implement `FeatureProviderInterface` from
`core/src/FeatureProviderInterface.h`, whose required methods include:
- `featureList()`
- `controlFeature(...)`

Optional extension points include Master-side `startFeature/stopFeature`,
message handlers for Server and Worker, and asynchronous feature messages.
Feature messages travel through Veyon's existing ComputerControlInterface and
FeatureMessage mechanism; the six components must not invent a parallel
unsecured control channel.

The repository's `plugins/demo` is the closest in-tree reference:
- `plugins/demo/CMakeLists.txt` calls `build_veyon_plugin(demo ...)`;
- `DemoFeaturePlugin.h` declares `Q_PLUGIN_METADATA` and
  `Q_INTERFACES(PluginInterface FeatureProviderInterface ...)`;
- `DemoFeaturePlugin.cpp` demonstrates feature UIDs, Master/Server/Worker
  message handling and configuration integration.

## Implementation decisions

1. Keep each plugin in its own directory below `plugins/`; the existing
   `plugins/CMakeLists.txt` automatically adds each subdirectory.
2. Use globally unique UUIDs for plugin and feature identities.
3. Build each DLL from the Veyon 4.11.7 source tree and package it separately.
4. Keep installer scripts separate. The installer must discover the actual
   Veyon install location and copy only its own DLL; uninstall must remove only
   that DLL.
5. Do not mark a component production-ready until Master, Server, Worker and
   student-session behavior has been tested on Windows 11 x64.

## Classroom Chat implementation sequence

1. Define message schema (session ID, message ID, sender identity, recipient,
   timestamp, type and bounded UTF-8 body).
2. Implement reliable transport using Veyon feature messages, with explicit
   authorization and size limits.
3. Implement teacher-side private and class broadcast UI.
4. Implement a persistent student-side chat window, including student-initiated
   help requests and minimize/maximize/close controls.
5. Add delivery/error state, bounded session history and tests.
6. Build and verify both Master and student-side components; a Master-only DLL
   cannot provide a working student chat by itself.

## Status

This audit documents the real 4.11.7 plugin contract. It is not a claim that
any of the six DLLs has been implemented or compiled yet.
