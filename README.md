# Scout

Scout is a C++20/Qt 6 desktop Usenet reader inspired by Forté Agent and Pan.

**Current release: 0.1.8.** [Release notes](RELEASE-NOTES.md) ·
[Downloads for Windows, macOS Intel, and Linux](https://cerberix.org/extras/scout/).

On Debian/Ubuntu, install Ninja, Qt 6, and the Qt SQLite plugin before building Scout:

```sh
sudo apt install ninja-build qt6-base-dev libqt6sql6-sqlite libarchive-dev libhunspell-dev golang-go cmake g++
```

## Plugins

Download GhostPost or Followup Scout from the [Scout plugin section](https://cerberix.org/extras/scout/#plugins). Choose **Settings → Plugins → Manage Plugins → Install or Update**. See the [plugin guide](plugins/README.md) for the available actions and package format.

## Keyboard reference

Open **Help → Keyboard Shortcuts…** to see the reading keys and the menu and editing shortcuts for your platform. With focus in the group or article list, **G** retrieves new headers, **C** marks the selected group read, **N** opens the next unread article and **Space** pages down. The Help Center search finds a term as you type. Press Enter for the next match.

## Emoji in the composer

Choose **Emoji** in a new post or reply. Browse a category or search the full catalog by name or English keyword. Click an emoji to insert it at the cursor, or use the arrow keys and Enter. Escape closes the picker. **Recently used** keeps the last 32 choices.

Scout bundles Unicode Emoji 18.0 data and picker artwork. The picker works offline. The message contains the Unicode sequence, so its appearance in the article follows the reader’s available fonts. Unicode and Twemoji attribution and licenses are in `assets/emoji/`.

## Posting and saving files

Open the destination newsgroup, compose a post, choose **Attach File…**, select one file and send the post. Scout uses yEnc and splits files larger than 256 KiB into numbered articles. Keep the source file in place until posting finishes.

To download, open an article containing the attachment and choose **Article → Save Decoded Binary…**. For a multipart yEnc file, retrieve the group's headers for all the parts first. Scout fetches the remaining bodies, checks the part sequence, sizes and available checksums, then asks where to save the assembled file. Single-article uuencoded attachments can also be saved.

## Build

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build build
ctest --test-dir build --output-on-failure
./build/scout
```

The first working slice provides a Qt Widgets three-pane reader, SQLite persistence, newsgroup listing, XOVER header retrieval, on-demand ARTICLE retrieval, and a basic test suite. Configure a server from **Server → Configure…**.

## Windows installer builds

Install Qt 6.8.3 for MinGW, the matching MinGW toolchain, CMake, Ninja, and
Inno Setup 6, Go 1.22 or later, and the MSYS2 mingw64 libarchive and Hunspell packages, then run from PowerShell:

```powershell
.\packaging\build-windows.ps1
```

Use the script's `-QtRoot`, `-CompilerRoot`, `-ArchiveRoot`, and `-InnoCompiler` parameters
for different installation paths. The script builds Release, runs the tests
with the native Windows platform plugin, bundles Qt and its SQLite/TLS plugins,
and writes `build-windows\installer-output\Scout-<version>-Setup.exe`.
The application and installer versions come from CMake. Building does not
install or publish the result. This is a standard per-user installer, not
a portable-data release.

## Themes

Press **⌘⇧L** on macOS or **Ctrl+Shift+L** on Linux and Windows to toggle **View → Dark Mode** for the current theme.

Scout themes are portable JSON files with the `.scout-theme.json` extension.

In **View → Customize Theme → General**, **Default group list size** sets the point size for newsgroups and saved folders across themes. A theme can override the size or font family independently. In its JSON manifest, set the optional top-level fields `groupFontSize` (1–72 points) and `groupFontFamily` (an installed font name). Omit the size to inherit the shared default.


The article’s **Headers** button inherits the theme’s chrome colors. To style
just the button, set any of `headerButtonBackground`, `headerButtonText`,
`headerButtonBorder`, `headerButtonAccent`, and `headerButtonSelectedText` in
`modes.light` or `modes.dark`. The accent colors the hover outline and the
expanded button. Scout adjusts low-contrast label colors for readability.
Set `"headerButtonRadius": 5` at the top level for rounded corners. The range
is 0–12 logical pixels, with 0 for square corners. You can also set this
under **View → Customize Theme → General**.

Install one from **View → Customize Theme → Install Theme…**. The included
`themes/Agent-95.scout-theme.json`, `themes/Agent-99.scout-theme.json`, `themes/Ember.scout-theme.json`, and
`themes/Tokyo-Night-Moon.scout-theme.json` are examples. A theme contains light
and dark palettes for body, headers, quotes, borders, selected text, and
alternating article rows, plus reading fonts and sizes.

To uninstall a theme, open **View → Customize Theme → General**, select the
theme and click **Remove Theme…**. Confirm to remove it immediately. Scout
moves its installed artwork folder to the Trash and keeps the original theme
package. Removing the active theme switches the reader to **Default**.

To create a theme, open **View → Customize Theme → New Theme…**, give it a
name, edit the colors, and type hexadecimal values such as `#30241e` directly
into the color editor. Export it with **Export Theme…** to share the JSON file.

## macOS Apple Silicon and Intel builds

Scout has no architecture-specific application code. The macOS presets select the
architecture while keeping the shared Qt/C++ sources identical. The deployment
target is macOS 12.0, so a Qt build that supports macOS 12 or newer is required.
For older Intel Macs running macOS Catalina, use the separate
`macos-catalina-x86_64-release` preset with a Qt 6.5.x build configured for a
10.15 deployment target. That bundle is x86_64-only and is kept separate from
the current Monterey-or-newer Intel bundle.

On an Apple Silicon Mac with an arm64 Qt 6 installation:

```sh
cmake --preset macos-arm64-release
cmake --build --preset macos-arm64-release
ctest --preset macos-arm64-release
```

On an Intel Mac, use `macos-x86_64-release`. A universal app requires a universal
Qt installation (both arm64 and x86_64); then use `macos-universal-release`.
Scout’s current development host is Intel, so the arm64 and universal presets are
provided but must be verified on a Silicon build host.

When more than one Qt installation is present, configure the release with one
coherent Qt tree. For example, the verified Intel Monterey build used Homebrew
Qt 6.9.3:

```sh
cmake -S . -B build-macos-intel -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_PREFIX_PATH=/usr/local/opt/qtbase \
  -DQt6_DIR=/usr/local/opt/qtbase/lib/cmake/Qt6 \
  -DCMAKE_OSX_ARCHITECTURES=x86_64 \
  -DCMAKE_OSX_DEPLOYMENT_TARGET=12.0
cmake --build build-macos-intel
ctest --test-dir build-macos-intel --output-on-failure
```

Do not mix Qt frameworks or plugins from different Qt versions. The release
bundle must use the same Qt tree for Core, Gui, Widgets, Network, SQL, DBus,
platform plugins, and image plugins.

### Creating a distributable macOS app

Do not distribute the raw executable from `build-*/scout.app`. That development
bundle can contain absolute paths to the Qt installation on the build machine.
The install step runs `macdeployqt`, copies Qt and the required plugins into the
app, and rewrites the executable to use paths relative to the bundle:

```sh
cmake --preset macos-x86_64-release
cmake --build --preset macos-x86_64-release
ctest --preset macos-x86_64-release
rm -rf /tmp/Scout.app
cmake --install build-macos-x86_64 --prefix /tmp
mv /tmp/scout.app /tmp/Scout.app
```

Before publishing, verify that `otool -L /tmp/Scout.app/Contents/MacOS/scout`
contains no `/usr/local/opt/qt` or other build-machine paths. Production
distribution should additionally use the project’s Apple Developer signing and
notarization credentials.

The group directory, subscriptions, high-water marks and cached group state are
scoped by profile and NNTP endpoint (host, port, TLS mode and username). This
prevents one provider’s groups from appearing under another provider.

Saved subscriptions appear from the local workspace at startup. On connection, Scout refreshes subscribed headers independently of the directory listing using up to two background NNTP connections. If a provider limits connections, remaining groups use the existing connection. Article bodies are fetched when opened.

## Servers and posting profiles

In **Server → Configure → Profiles**, choose **New profile** to create a posting identity. In **Servers**, select a saved server and choose its **Posting profile**. Save with **OK**. Switching servers in the reading toolbar also switches the identity used for posts and follow-ups. Multiple servers can share one identity while keeping separate logins and reading histories.

To delete a posting identity, use **Profiles → Delete profile…**. If any servers use it, select their replacement. Keep at least one posting identity. To delete a saved connection, select it in **Servers** and choose **Delete…**. Deleting a connection removes its login and keeps the posting profiles and downloaded articles. Deleting the last server leaves Scout disconnected. **Cancel** discards pending changes.

## Interface languages

Scout includes English, Italian, Spanish and German. Open **Server → Configure → Language**, choose a language (or the system language), save, and restart Scout. Interface translation is offline and built into the app. Posts, profile names and spelling dictionaries are not changed. Missing translations fall back to English.

See [translations/README.md](translations/README.md) to contribute translations or add a language. Language catalogs, placeholder/HTML checks and UI regression tests are included in the source tree.

### Moving and routing saved articles

Open **Saved Folders** from the Newsgroups heading. Open a folder, select an
article, then choose **Move to Folder…** or **Copy to Folder…**. Create the
destination first. If it already holds the same Message-ID, Scout keeps both
existing copies intact.

To file articles automatically, right-click a destination in **Saved Folders**
and choose **Routing Rules…**. Select **Subject**, **Author**, or **Source group**,
enter text, and click **Add rule**. Matching ignores capitalization. When Scout
downloads a full article for reading, including by Message-ID, it saves one copy
in each matching folder for that server. Header refreshes and previously cached
articles are outside the rule's scope. Remove a rule to stop future filing.

### Sampling and filtering by posting date

Select a newsgroup, then choose **Server → Retrieve Headers…**. Choose **Headers
from the last** for a calendar-day window including today, or **Posting date
range** for specific start and end dates. Scout scans the server's available
overview in batches and retains matching headers. Very large groups can take
time to scan. Articles with missing or invalid dates cannot match.

Use **View → Filter by Posting Date…** to search downloaded headers for the selected
newsgroup without contacting the server. Applying the range switches to All
articles so that read posts can match even if the Unread view is empty. Clearing
the range restores the prior view for that group. Both dates are inclusive and use your Mac's
local time zone. This filter works alongside subject, author and view filters.
Only posts inside the range appear. A matching reply whose parent is outside
the range appears as a thread root. The status bar reports how many dates matched.
Choose **Clear date filter** in the same dialog to restore the list.

### Reader tabs and session restore

Choose **View → New Reader Tab** (⌘T on Mac, Ctrl+T on Windows and Linux)
to start another reader. Right-click a newsgroup or an article to open it
directly in a new tab. Click a tab to return to it. The tab strip appears
when two or more tabs are open. Use the tab’s close button or **View →
Close Reader Tab** to close it.

On normal quit, Scout saves the open tabs and active tab for the current
profile and server. On launch it restores the article from the local cache,
along with the article selection, expanded threads, filters and scroll
positions. An article must have been downloaded to resume reading it offline.

### Toolbar hover size

For 40 px icons that grow to 50 px, set `"iconSize": 40` and
`"iconHoverGrow": 10` in the theme manifest. The General tab in Customize
Theme exposes the same values. Hover growth accepts 0–10 logical pixels.


### Transfer settings and the library to another computer

1. In Scout, choose **Server → Export Settings and Library…**. Choose a
   `.scout-backup` file and enter a passphrase. Keep the passphrase to open
   the backup later.
2. Copy the backup to the destination computer and install a Scout build
   with **Restore Settings and Library**. If that installation has a workspace
   you want to keep, export it first.
3. Choose **Server → Restore Settings and Library…**, enter the passphrase,
   and confirm **Restore and Close**. Reopen Scout to load the restored
   workspace. Restoring replaces the destination preferences and active
   library.

The backup includes every application preference, saved profile credentials,
subscriptions, scoring rules, drafts, themes and artwork, the configured spelling
dictionary, tab sessions, and window layout. The complete SQLite snapshot
includes folders, routing rules, read state, cached headers, and downloaded
article bodies. Theme files and dictionaries are restored at local paths.
Font selections travel by name and use the fonts installed on the destination.
If an explicitly configured asset is missing, Scout identifies the setting
so you can fix it before exporting. The backup excludes application logs.

Developers building on macOS need libarchive headers (Homebrew libarchive);
the application uses the macOS system libarchive runtime. Windows installer
builds accept the MinGW libarchive installation prefix via `-ArchiveRoot`.
