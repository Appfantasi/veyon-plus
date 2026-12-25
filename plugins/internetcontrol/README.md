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
- Agent applies the request in its privileged service context; the server rejects unauthenticated senders and malformed request IDs/subnet counts.
- The worker sends an applied/failed reply after the WFP transaction; the server records the last acknowledged state in system-scope settings (HKLM on Windows) and forwards the reply to the originating Master session. The Master shows per-computer status and changes a request to **Nessuna risposta** after 30 seconds without an acknowledgement. Pending server contexts are also expired after 30 seconds.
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

The teacher confirmation dialog now includes a **Calcola subnet** action. The IPv4 calculator accepts either a dotted-decimal subnet mask or a CIDR prefix (for example `255.255.255.0` or `/24`) and displays the canonical network/prefix, broadcast, first/last host, total addresses and usable hosts. It rejects non-contiguous masks and invalid IPv4 input.

## Network profile editor milestone

The teacher action dialog includes a named laboratory profile editor. It supports manually entered IPv4/IPv6 CIDR ranges, validation, saving and deleting profiles, plus discovery of active interface prefixes using Qt Network. Detected networks are presented for review and are not trusted automatically because VPNs or unrelated interfaces may appear. Profiles are stored in the teacher user's QSettings profile. When the teacher confirms a block action, the edited CIDR list is sent with the feature message to each selected student worker. The worker installs additional provider-owned WFP permit filters for those ranges (maximum 32 custom ranges per command; catch-all `/0` ranges are rejected), alongside the standard private/link-local allow rules.

## Current milestone

Initial Windows WFP policy engine, service-worker command path, subnet calculator, local network discovery and named profile editor are present. The WFP policy allows loopback, RFC1918 IPv4, IPv4 link-local, IPv6 loopback, IPv6 unique-local, IPv6 link-local and up to 32 explicitly configured CIDR ranges. Worker acknowledgements are recorded by the server and forwarded to the originating Master; the Master displays each computer's result and reports **Nessuna risposta** after 30 seconds. Late replies for superseded requests are ignored, and server-side pending contexts expire after 30 seconds. **Do not deploy or enable this prototype yet**: Worker startup now attempts to reconcile the persisted policy, but this path has not been validated through an actual service restart. Recovery tooling, compile/build, Defender scan and real lab tests remain pending. The detected interface list must be reviewed manually before use; it can include VPN or unrelated networks.
