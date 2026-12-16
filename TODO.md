# Scout TODO

- [ ] Theme quality: every bundled and imported theme must define intentional light and dark palettes for panes, text, headers, selection, alternation, chrome, and borders; never reuse a dark surface as a light-mode fallback.
- [ ] Next theme-system increment: let theme packages include optional image assets and custom menu/toolbar icons, with validated paths, light/dark variants, high-DPI support, and built-in icon fallbacks when an asset is missing.
- [ ] 0.1.3 theme chrome separation: keep pane colors independent from toolbar, menu, status-bar, splitter, article-header, and column-header colors; expose these optional chrome colors in theme import/export and the editor.
- [x] 0.1.3: After the server confirms a post was successfully sent, show `Sent` as the final status in the status bar. Do not show `Sent` for failed or canceled posts.
- [ ] 0.1.3: Give each posting profile its own signature and a larger multiline editor. Allow users to type or paste longer signatures and preserve line breaks and blank lines when saving and reopening them. When composing a post, insert only the selected profile's signature; a profile with no signature should not inherit another profile's.
- [ ] Composer/editor UX: add offline/local spell checking with no subscription or hosted service requirement. Follow the Mintaro pattern of a focused editor with a compact, discoverable toolbar rather than a crowded button row. Add an emoji button that opens a searchable, categorized picker and inserts Unicode at the cursor while preserving the selection and undo history. Keep plain-text NNTP output, drafts, quoting, signatures, and line wrapping intact.
- [x] Follow-ups: strip the quoted original post's signature before inserting quoted text, while preserving the follow-up author's own signature handling.
- [x] Refresh behavior: do not re-display or re-download already-read articles; refresh should retrieve only new/unread headers and bodies according to the group's high-water/read state.
- [x] Add an explicit separate command for intentionally re-fetching/re-sampling older or already-read articles, with a clear scope/count prompt so it cannot be confused with normal Refresh.
- [x] Newsgroup discovery for every configured NNTP server: keep the manual **Server → Get Newsgroup Directory** command, and also check each server's group directory at application startup. Detect newly created groups and show them in that server's group list with a trailing `*`, placed at the bottom until the user subscribes.
- [x] Initial header retrieval: show the server's total available article count in the retrieval prompt and cap the default/requested count at that total. For example, a group with 30 available articles should default to 30 rather than 100.
- [x] Fix Windows dark-theme menu text contrast so every menu item remains readable.
- [ ] Fix Windows RootBadger article loading and capture the failing NNTP response in the log.
- [ ] Build and natively verify the Apple Silicon macOS package.
- [ ] Build and verify the Catalina Intel package with a Catalina-compatible Qt toolchain.
- [ ] Windows installer branding: rebuild the wizard logo assets with contain-fit scaling and safe padding so the complete Scout logo is visible on both sides; verify the Inno Setup wizard at its supported DPI/scaling modes before the next installer release.
- [ ] Cross-platform Help/About parity: macOS, Windows, and Linux must expose the same searchable Help Center, update link, About dialog, and live application version. Derive the displayed version and package metadata from one project version source, and verify each packaged build.
- [ ] Security hardening audit: bound NNTP line and multiline-response sizes, move passwords out of plaintext settings into platform credential stores, validate every generated outgoing header against CR/LF/NUL injection, cap image decoding before decompression, harden binary decoders, limit scoring-regex work, and restrict article link schemes.
