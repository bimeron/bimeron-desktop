# Bimeron Desktop 0.5.0

Desktop 0.5.0 bundles Bimeron Core `v0.6.0`.

## Changes since 0.4.1

- Import Xray JSON profiles and edit subscription URLs. Desktop coordinates refreshes and asks for consent before following subscription redirects.
- Check VPN endpoint latency with ICMP. An endpoint that blocks ICMP can still accept VPN connections.
- Edit DNS settings and configure the reserved bytes for WireGuard profiles.
- On Windows, select a Wintun mode, inspect VPN diagnostics and use emergency network recovery after a failed connection.
- Configure credentials for the local SOCKS proxy and review external connectivity probes.

## Installation

Choose the MSI for Windows or the DEB for Debian and Ubuntu. Both formats support x64 (amd64) and ARM64.

### Upgrading from Desktop 0.4.1 on Windows

If you use the installed Core service, update it before running the MSI.

1. Disconnect the VPN and keep the Core service running.
2. In Desktop 0.4.1, open **About** and select **Check for core update**. If the update is already downloaded, select **Install Core 0.6.0**. In **Core update ready**, confirm version 0.6.0 with **Yes** and approve the Windows elevation prompt.
3. Wait for **About** to show **Core: 0.6.0**. The separate **validation CLI: 0.4.0** entry is expected until you upgrade Desktop.
4. Choose **Quit Bimeron** from the system tray, then run the matching Desktop 0.5.0 MSI.

If the MSI reports `upgrade_deferred` because it cannot verify that the installed Core matches the package, it stops before changing the existing installation or profiles. Leave them in place, complete the Core update and quit Desktop before retrying. If the signed update is unavailable, wait until it is offered.
