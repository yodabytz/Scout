# Scout 0.1.5

Scout 0.1.5 improves daily reading, profile editing, and the sidebar, and adds
Italian, Spanish, and German interface translations alongside English.

- Read cached articles immediately while Scout checks for new headers. First
  visits fetch the latest 300 headers; subsequent checks retrieve newer headers.
  Use **Load older articles…** separately when you want more history.
- Group rows stay visible during refresh. Header parsing, cache writes, and
  article rendering run in bounded batches to keep navigation responsive.
- **Connect** connects to the saved server. Configuration opens only when a
  server address is missing.
- Edit any saved profile using the profile selector in Settings, without
  changing the active connection. Signatures support multiple lines.
- Wider compose fields and up to five newsgroup suggestions drawn only from
  the current server’s subscriptions. Completing a crosspost destination
  preserves the other groups in the list.
- Wider settings forms, clearer group search and subscription filtering,
  and theme-aware sidebar borders improve the layout. Dial-Up 95 retains
  classic gray panels and white fields in light mode.
- Choose the interface language in Settings. Scout and Qt translations are
  bundled for offline use; changing the language takes effect after restart.
- Outgoing posts identify the actual version as `User-Agent: Scout/0.1.5`.
- Windows installer and executable metadata use the same CMake version.

## Downloads

[Windows installer](https://cerberix.org/extras/scout/downloads/Scout-0.1.5-Setup.exe)

[Windows ZIP](https://cerberix.org/extras/scout/downloads/Scout-0.1.5-windows-x64.zip)

[macOS Intel, Monterey or later](https://cerberix.org/extras/scout/downloads/Scout-0.1.5-macos-intel.zip)

[Linux amd64 DEB](https://cerberix.org/extras/scout/downloads/scout_0.1.5_amd64.deb)

[Arch Linux x86_64](https://cerberix.org/extras/scout/downloads/scout-0.1.5-1-x86_64.pkg.tar.zst)

[Source archive](https://cerberix.org/extras/scout/downloads/Scout-0.1.5-source.tar.gz)

[SHA-256 checksums](https://cerberix.org/extras/scout/downloads/Scout-0.1.5.sha256)

The Windows ZIP includes the runtime but still stores settings in the normal
Windows user profile; portable data storage is not implemented yet. The Mac
app is not notarized. Native Apple silicon and Catalina binaries remain
pending suitable build and verification hosts. Translations have automated
coverage and layout checks; independent native-speaker review remains welcome.
