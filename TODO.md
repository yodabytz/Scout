# Scout TODO

- [ ] Composer/editor UX: add offline/local spell checking with no subscription or hosted service requirement. Follow the Mintaro pattern of a focused editor with a compact, discoverable toolbar rather than a crowded button row. Add an emoji button that opens a searchable, categorized picker and inserts Unicode at the cursor while preserving the selection and undo history. Keep plain-text NNTP output, drafts, quoting, signatures, and line wrapping intact.
- [ ] Optional Grammarly integration: allow users to connect an existing Grammarly account only if Grammarly provides an approved desktop/API integration. Keep it strictly opt-in, isolate it behind a provider adapter, disclose that draft text may leave Scout, never require it for composing, and provide a clear disconnect/disable action. Do not automate a website login, scrape Grammarly, or store Grammarly credentials in Scout.
- [x] Follow-ups: strip the quoted original post's signature before inserting quoted text, while preserving the follow-up author's own signature handling.
- [x] Refresh behavior: do not re-display or re-download already-read articles; refresh should retrieve only new/unread headers and bodies according to the group's high-water/read state.
- [x] Add an explicit separate command for intentionally re-fetching/re-sampling older or already-read articles, with a clear scope/count prompt so it cannot be confused with normal Refresh.
- [x] Newsgroup discovery for every configured NNTP server: keep the manual **Server → Get Newsgroup Directory** command, and also check each server's group directory at application startup. Detect newly created groups and show them in that server's group list with a trailing `*`, placed at the bottom until the user subscribes.
- [x] Initial header retrieval: show the server's total available article count in the retrieval prompt and cap the default/requested count at that total. For example, a group with 30 available articles should default to 30 rather than 100.
- [x] Fix Windows dark-theme menu text contrast so every menu item remains readable.
- [ ] Fix Windows RootBadger article loading and capture the failing NNTP response in the log.
- [ ] Build and natively verify the Apple Silicon macOS package.
- [ ] Build and verify the Catalina Intel package with a Catalina-compatible Qt toolchain.
