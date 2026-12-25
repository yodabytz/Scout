# Scout 0.1.8

- Watch threads or individual branches and return to the first unread reply. Reading settings let you remember collapsed branches or switch to a flat article list sorted by date.
- Make a thread or unread articles available offline. Rename and move saved folders, import messages and track unread totals across subfolders.
- Choose spelling suggestions, learn a word or ignore it for the current draft. Personal words are included in profile backups.
- Inspect outgoing articles in Outbox and Sent. Sign text posts with GnuPG and choose whether to include your public key for each posting profile.
- Set a theme per profile and see X-Face images beside article titles.
- Install and manage plugins from Settings on Windows, macOS and Linux. GhostPost 0.1.3 provides a separate Mixmin posting identity and optional proxy. Followup Scout 0.1.0 previews public reply destinations and can direct future replies to one group.

# Scout 0.1.7

Scout 0.1.7 adds saved folders, routing, reader tabs, portable profiles, binary posting and downloads, and theme controls.

- Set a shared text size for newsgroups and saved folders in Customize Theme. Each theme can also specify its own sidebar font and size.

- Hover over a link in an article, saved article, Help or Markdown preview to see its destination in that window’s status bar.
- Unsubscribing removes the group immediately from Subscriptions only. Double-click a saved server name in Settings → Servers to rename it while keeping its subscriptions, articles and posting profile.
- All articles and the subject/author search field now match the themed server switcher. A slim line marks each toolbar’s drag handle.
- The reader displays emoji embedded as UTF-8 MIME encoded words in article text, including repeated emoji used as quote markers.
- The reader displays UTF-8 emoji and accented text in single-part articles sent with Base64 or quoted-printable encoding, including articles already in the cache.
- Refresh Subscribed Headers keeps the open article in place and previously read replies out of the Unread list. If a group has cached headers but no saved retrieval position, Scout resumes after the last cached article.

- The reading toolbar’s server switcher uses the current theme and shows the assigned posting profile under each server. A checkmark identifies the active server.
- Open Help → Keyboard Shortcuts for the reading, menu, editing and picker commands. The guide reads bindings from the running app and covers the current composer, emoji and binary attachment workflows.
- The reader recognizes yEnc and uuencoded attachments by their encoding headers and data. Ordinary sentences containing “begin” and quoted encoding examples remain readable.
- Scout now uses the Fedora logo for the macOS and Windows apps, Linux desktop launcher and Windows installer.
- Browse or search all 3,972 Unicode Emoji 18.0 entries in a horizontal grid. Insert with one click or Enter, and revisit your most recent choices. The picker includes offline artwork for every entry.
- Binary downloads recognize multipart posts that give the part count only in the article subject, including zero-padded counters such as (09/16).
- Attach a file to a newsgroup post. Scout posts numbered yEnc parts and can retrieve and reassemble them through Article → Save Decoded Binary. Binary decoding now preserves escaped bytes and rejects incomplete multipart files.
- Posting reconnects with the saved server settings and waits for authentication. Scout keeps the draft until acceptance and avoids resending when the connection drops after the body was transmitted.
- The status bar shows how many articles are listed, how many killfile rules hide and how many other filters hide. Header refresh details in Task Manager retain the counts, including when no new headers arrive.
- Toggle the current theme between light and dark with ⌘⇧L on macOS or Ctrl+Shift+L on Linux and Windows.
- Remove installed themes from Customize Theme. Removing the active theme switches Scout to Default.
- The Headers button uses a disclosure arrow and keeps its width when toggled. Themes control its colors and corner radius.
- The article title and Headers button share a full-width bottom line in the active theme’s border color.
- Click the Date column heading to alternate between oldest first and newest first. Scout retains the selected order when headers refresh and when the app reopens.
- Save profile and server edits in the background. Editing a signature keeps the current reading workspace open.
- Linux packages install Noto Color Emoji so article text can display emoji on systems without an emoji font.
- Show cached subscriptions before network replies, refresh subscribed headers concurrently, and keep live spell checking out of the composer’s UI thread.
- Assign a posting identity to each server. Create and delete identities independently of saved connections, and delete an active or last server.
- Export and restore the complete settings and article library in a passphrase-protected transfer file, including portable theme artwork and custom dictionaries.
- Toolbar icons ease into and out of theme-defined hover growth over 150 ms for 1–2 px of growth, increasing to 325 ms for 10 px. Moving the pointer away mid-animation reverses the motion in place.
- Open multiple reader tabs. On restart, Scout restores the active tab, downloaded articles and reading positions for the current profile and server.
- Sample server headers by posting date or filter the downloaded article list by an inclusive local date range. The date filter searches the selected group’s cache, including previously read posts. Date filtering rebuilds threads from matching posts and reports the match count.
- Saved folders support moving and copying articles. Per-folder rules can file new full-article downloads by subject, author, or source group.
- Read root rows immediately lose unread/bold styling, and read state survives refresh, restart, and theme changes.
- Cross-posted Message-IDs synchronize read state and unread counts across cached group memberships.
- Cached server directories populate the group list immediately while live directory and article counts refresh in the background.
- Themes control toolbar/menu icon size from 12–48 logical pixels with a safe fallback and live application.
- Theme export creates self-contained `.scout-theme.zip` packages with a manifest, README, and available image/icon assets; import validates package paths and falls back to built-in assets.
- CMake, macOS bundle metadata, About, and outgoing `User-Agent` use version `0.1.7`.
- Outgoing posts explicitly declare UTF-8 plain text with MIME and 8-bit transfer headers.

The Intel macOS package is not notarized.

## Scout 0.1.5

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
