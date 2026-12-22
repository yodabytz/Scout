# Scout TODO

## Reader roadmap (one verified feature at a time)

1. Folder organization
   - [x] Create persistent folders and subfolders, including empty folders; file and open articles by full folder path.
   - [ ] Rename and drag folders to reorganize the tree, keeping their contents.
   - [ ] Track saved-article read state and roll unread counts up to collapsed parents.
2. [ ] Read a saved folder in the main article list and lower reading pane.
3. Moving and routing articles
   - [x] Move or copy a saved article to another folder.
   - [x] Route full-article downloads to folders by subject, author, or source group.
   - [ ] Import articles from external archives.
4. [x] Sample headers by actual posting date.
5. [x] Filter downloaded messages by date range.
6. [x] Open independent reader tabs.
7. [x] Restore open tabs and reading positions on restart.
8. [ ] Offer a preference for single-key reader shortcuts.

## 0.1.7

- [x] Root read styling (2026-12-19): marking a root read clears its bold styling immediately; persisted read state is retained through refresh/restart and reconstructed with the active theme.
- [x] Cross-post read state (2026-12-19): valid Message-IDs update every cached group membership and all visible subscribed-group unread counts, including groups not currently open.
- [x] Cached group-directory loading (2026-12-19): cached server directory names appear before connection; directory refreshes persist names and update only changed/new directory rows while header refresh updates counts.
- [x] Theme-controlled icon sizing (2026-12-19): themes can set a bounded 12–48 logical-pixel toolbar/menu size, with an 18-pixel fallback, live switching, and Qt high-DPI scaling.
- [x] Self-contained theme ZIP export (2026-12-19): export writes a manifest, README, and available referenced image/icon assets into an installable `.scout-theme.zip`; import validates names/paths, bounds icon size, and falls back safely for missing assets.
