# Profile list labels

Each profile row shows its name followed by the upstream connection protocol, a right arrow, and the local interface mode. `SSConf` is identified by `⟳` beside Shadowsocks and a dynamic-profile tooltip. A legacy `Key` uses its URI scheme; both `hysteria2://` and `hy2://` display as Hysteria2. `File` shows only the interface while disconnected; its protocol may be shown only while connected, using the key file read for that connection (including a UTF-8 BOM). Unknown sources show “Unknown protocol” in red without the arrow or interface. The interface is “System VPN” by default and “Local SOCKS5” for `Mode = proxy`.

Unknown profiles cannot start from the list, button, tray, or automatic connection. Their visual editor allows changing the key source and value. Recognized sources lock the source selector. A valid VLESS URI exposes its settings in a read-only VLESS tab, and saving retains the URI.

Acceptance: imported and edited profiles show the appropriate labels; file sources hide uncertain protocol details after disconnect; invalid sources cannot start and can be repaired in the visual editor; a VLESS URI's details, including gRPC `mode=multi`, are viewable without converting it to explicit settings. Hysteria2 URI sources retain their original spelling and hide the password by default in the editor.

## Profile row layout

Profile and subscription rows use the same text layout across selection and
focus changes. The two text baselines are centered as a block and spaced by
the row font's line spacing. A skipped subscription entry with a single line
is centered vertically. Flags stay next to their corresponding labels, and
the item style draws the selection, keyboard focus and status icon.

To verify, select a profile with a long name, then move focus into and out of
the list and its action buttons. Repeat with a subscription source showing
multiple actions and flags. Check that both baselines, the left edge of each
label and the flag positions stay fixed. At narrow widths, each label elides
before the first visible action and expands when the actions are hidden.
Check that an unknown protocol draws one red warning and that the name,
warning and focus indicator remain readable in light and dark themes.
Close the window with a subscription row focused to check focus handling
during teardown.

The selected row uses a green background only when it represents the active
connected profile. It uses #E4F5EB in light mode and #28463A in dark mode.
Selecting another row, connecting or disconnecting restores the normal
selection color. Core's profile ID identifies ordinary profiles. For Xray
starts that Desktop observes, the staged record ID also identifies the
originating source and entry in the main and nested list. Identical clone
names and payloads do not transfer the highlight. A Desktop restart loses
that in-memory Xray association, so the selection uses its normal color
until Desktop initiates another identifiable Xray session.

# Add profile dialog sizing

The Add profile dialog fits its visible controls and cannot be resized by dragging. On Windows, its frame uses the default pointer at every edge instead of a resize pointer. A valid key in the clipboard shows the paste button; removing it hides the button and restores the shorter height. A valid key in the input shows the profile name controls; clearing or invalidating it hides them and restores the height for the current clipboard state. These transitions work in either order without leaving blank space.

See [Protocol URI import](../protocol-uri-import.md) for stage 5 URI coverage, Raw editing and target Core requirements.

The unified Add profile dialog also accepts file paths. Those keep the name row
hidden. The Browse button stays on the right of the input, and Create in editor
is available without entering a link or path. See [profile creation](../profile-creation.md).
