# Internet Control (Veyon Plus)

## Scope

Standalone Windows x64 Veyon feature plugin: `internetcontrol.dll`.
This plugin is developed only on `feature/internet-control` and must not modify
Classroom Chat, Student Connect, Webcam, Demo, or Veyon's native file-transfer plugin.

## Required behavior

- Teacher can block/unblock all selected student computers or individual computers.
- The teacher/master computer is never a target by default.
- Preserve local-network communication required by Veyon, Classroom Chat and Student Connect.
- Preserve access to explicitly configured school LAN networks and shared folders.
- Persist the policy on the student PC and re-apply it after service/worker restart.
- Default state is **Internet allowed**; no network changes on install or plugin load.
- Show per-computer state and report failures; do not display success unless the agent confirms.
- Provide a reliable emergency recovery path and automatic rollback if policy application fails.

## Network policy design

Do not implement this as a blanket outbound firewall block or by disabling the network
adapter, DNS client, default gateway, or TCP/IP. Those approaches can break LAN access
and remote management.

The implementation must use a narrowly scoped Windows Filtering Platform (WFP)
policy, or another Windows-supported filtering mechanism proven to distinguish
Internet destinations from trusted LAN destinations. Trusted networks must be
configurable as IPv4/IPv6 CIDRs; loopback, link-local, configured school subnets,
and Veyon control traffic must remain reachable.

Before enabling the feature, inspect the existing Windows Firewall/WFP configuration.
Use uniquely named provider/filter identifiers, never delete or rewrite unrelated
rules, and remove only rules owned by this plugin when unblocking/uninstalling.
Policy changes must be transactional and reversible. If the filter cannot be applied
or its state cannot be verified, leave networking unchanged and report an error.

## Protocol and UI

- Separate plugin UID and feature UID (do not reuse any existing UID).
- Teacher panel: global and per-computer allow/block controls, trusted subnet settings,
  current state, last operation result.
- Agent applies the request in its privileged service context; validate sender and
  message arguments and acknowledge the effective state.
- Default deny is not appropriate here: initial policy must remain Internet allowed.
- Reconnect/restart must re-send the teacher's current desired state to connected agents.

## Acceptance tests

1. Block public IPv4 and IPv6 destinations while retaining configured LAN, shares,
   Veyon, Classroom Chat and Student Connect.
2. Unblock restores Internet without changing unrelated firewall policy.
3. Test selected computers, all computers, offline/reconnecting agents and service restart.
4. Verify rollback/recovery after simulated WFP/API failure.
5. Verify the teacher PC is never blocked accidentally.
6. Verify existing firewall rules and native Veyon functionality are unchanged.

## Subnet calculator milestone

The teacher confirmation dialog now includes a **Calcola subnet** action. The IPv4 calculator accepts either a dotted-decimal subnet mask or a CIDR prefix (for example `255.255.255.0` or `/24`) and displays the canonical network/prefix, broadcast, first/last host, total addresses and usable hosts. It rejects non-contiguous masks and invalid IPv4 input. This is a calculation utility only: it does not yet save trusted networks or change WFP filters.

## Network profile editor milestone

The teacher action dialog includes a named laboratory profile editor. It supports manually entered IPv4/IPv6 CIDR ranges, validation, saving and deleting profiles, plus discovery of active interface prefixes using Qt Network. Detected networks are presented for review and are not trusted automatically because VPNs or unrelated interfaces may appear. Profiles are stored in the teacher user's QSettings profile. **This UI milestone does not yet transmit profiles to student agents or apply custom ranges to WFP filters.**

## Current milestone

Initial Windows WFP policy engine and service-worker command path are present. The current allow-list is loopback, RFC1918 IPv4, IPv4 link-local, IPv6 loopback, IPv6 unique-local and IPv6 link-local. **Do not deploy or enable this prototype on networks using routed/non-RFC1918 LAN subnets** until configurable school CIDR ranges and recovery tooling are implemented. Windows x64 build, Defender scan and lab tests remain pending.
