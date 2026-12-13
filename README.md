# Scout

Scout is a C++20/Qt 6 desktop Usenet reader inspired by Forté Agent and Pan.

On Debian/Ubuntu, install the Qt SQLite plugin before running Scout:

```sh
sudo apt install qt6-base-dev libqt6sql6-sqlite
```

## Build

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build build
ctest --test-dir build --output-on-failure
./build/scout
```

The first working slice provides a Qt Widgets three-pane reader, SQLite persistence, newsgroup listing, XOVER header retrieval, on-demand ARTICLE retrieval, and a basic test suite. Configure a server from **Server → Configure…**.

## macOS Apple Silicon and Intel builds

Scout has no architecture-specific application code. The macOS presets select the
architecture while keeping the shared Qt/C++ sources identical. The deployment
target is macOS 12.0, so a Qt build that supports macOS 12 or newer is required.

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

The group directory, subscriptions, high-water marks and cached group state are
scoped by profile and NNTP endpoint (host, port, TLS mode and username). This
prevents one provider’s groups from appearing under another provider.
