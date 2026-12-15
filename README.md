# Scout

Scout is a C++20/Qt 6 desktop Usenet reader inspired by Forté Agent and Pan.

On Debian/Ubuntu, install Ninja, Qt 6, and the Qt SQLite plugin before building Scout:

```sh
sudo apt install ninja-build qt6-base-dev libqt6sql6-sqlite
```

## Build

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build build
ctest --test-dir build --output-on-failure
./build/scout
```

The first working slice provides a Qt Widgets three-pane reader, SQLite persistence, newsgroup listing, XOVER header retrieval, on-demand ARTICLE retrieval, and a basic test suite. Configure a server from **Server → Configure…**.

## Themes

Scout themes are portable JSON files with the `.scout-theme.json` extension.
Install one from **View → Customize Theme → Install Theme…**. The included
`themes/Agent-95.scout-theme.json`, `themes/Agent-99.scout-theme.json`, `themes/Ember.scout-theme.json`, and
`themes/Tokyo-Night-Moon.scout-theme.json` are examples. A theme contains light
and dark palettes for body, headers, quotes, borders, selected text, and
alternating article rows, plus reading fonts and sizes.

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
