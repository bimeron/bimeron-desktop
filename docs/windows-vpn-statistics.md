# Windows System VPN session statistics

Open Diagnostics on the Profiles screen and choose Statistics. Volume and counts cover the Core session, including reconnections that retain the session. Speed uses the difference between consecutive byte samples over elapsed monotonic time.

Acceptance criteria include matching the snapshot to the active session, falling back to legacy stats for older Core versions, showing unavailable fields explicitly, and refreshing the tray while the dialog is closed. A session change, counter decrease or unavailable sample clears the speed baseline. Proxy routes retain their proxy, direct and blocked labels.
