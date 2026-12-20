# Bimeron Desktop 0.5.0

Desktop 0.5.0 bundles Bimeron Core `v0.6.0`.

## Changes since 0.4.1

- Import Xray JSON profiles and edit subscription URLs. Desktop coordinates refreshes and asks for consent before following subscription redirects.
- Check VPN endpoint latency with ICMP. An endpoint that blocks ICMP can still accept VPN connections.
- Edit DNS settings and configure the reserved bytes for WireGuard profiles.
- On Windows, select a Wintun mode, inspect VPN diagnostics and use emergency network recovery after a failed connection.
- Configure credentials for the local SOCKS proxy and review external connectivity probes.

## Installation

Choose the MSI for Windows or the DEB for Debian and Ubuntu. Both formats support x64 (amd64) and ARM64. To upgrade from Desktop 0.4.1, install the matching package over the existing installation.
