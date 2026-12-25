# Scout plugin API 1

Open **Settings → Plugins → Manage Plugins…**. Use ⌘, on macOS or Ctrl+, on Linux and Windows. Choose **Install or Update** for a local `.scout-plugin` file. Review its identifier, actions, access and service endpoint before confirming. Enable, disable, reinstall the same identifier to update, or remove it while Scout is running. Updating a disabled plugin preserves that choice. Disabling or removing an active plugin cancels its task and closes its panel.

## Package

A package is one UTF-8 JSON file, up to 256 KiB. A package declares numeric `api: 1`, a stable lowercase `id`, display `name`, string `version`, a `commands` array and a JavaScript `script` string defining `function run(input)`. Plugin IDs and command IDs may contain lowercase ASCII letters, digits, dots and hyphens, and must start with a letter.

Each command declares `id`, `label`, `input` and `output`. Commands appear in the Article menu and the article context menu. Selection commands appear in the composer's Plugins menu. Set `toolbar: true` on a reading command to add a toolbar action.

| Input | Fields Scout provides |
| --- | --- |
| `none` | Invocation metadata only |
| `article` | `context.group`, `context.selectedId`, and one entry in `context.articles` |
| `thread` | The same fields, with cached group articles in thread order |
| `selection` | `selection`, the current selection in the composer. An empty string indicates an insertion point |

Article entries contain `id`, `subject`, `author`, ISO `date`, tree `depth`, `cached` and plain `text`. The input also includes `api`, `command` (the command ID) and `event` (empty for manual invocation). Return an object containing a string `text`. The command's declared output determines what Scout does with it.

| Output | Result |
| --- | --- |
| `panel` | Show plain text in the plugin's dockable panel |
| `export` | Ask the user where to save the UTF-8 text |
| `replace` | For selection commands, ask the user to approve insertion or replacement. The edit supports Undo. A changed or closed draft cancels the edit |

Panel commands may declare an optional `event` of `articleOpened`, `articleSelected`, or `draftOpened`. The draft event requires selection input. Reading events accept reading inputs. The script can call `progress(0..100)` during computation. Scout displays progress and a Cancel button in Task Manager. Each plugin has at most one active invocation. New events can supersede an earlier automatic invocation.

## Optional HTTPS service

A plugin can declare one fixed HTTPS URL in the manifest's `endpoint` field. A manually invoked command can return `{request: "…"}` containing a JSON request body. Scout shows the destination, byte count and exact payload for approval. On approval it POSTs to the declared endpoint and invokes `run` again in a fresh process with the original input plus a string `response`. The plugin then returns its text result. Each command invocation permits one request. Redirects are not followed. Provider authentication and streaming are outside API 1.

## Execution and limits

Each invocation runs in a separate helper. macOS uses JavaScriptCore. Linux and Windows run the JavaScript interpreter in a memory-limited WebAssembly instance with a 15-second deadline. Plugins receive JSON and the progress function. File export, draft edits and network requests go through Scout. Plugin files contain source code, so do not embed passwords or API keys in them.

The input envelope is limited to 8 MiB, results and service responses to 4 MiB, and thread selections to 2,000 articles. A computation has a 30-second host timeout and a 15-second CPU limit. Network requests time out after 60 seconds. Waiting for a human decision pauses the host timeout. Cancelling a task terminates the helper or aborts its service request.

Plugin installations are local to the user account on each computer. The manager lists the installed versions and lets you reinstall from the original package. API 1 does not load native plugin libraries.

## GhostPost

Install `GhostPost.scout-plugin` through Manage Plugins. In a text draft, choose **Send via GhostPost…**. Enter a separate posting alias or address, select the connection, review the outgoing article, and click **Send as**. GhostPost 0.1.2 fills the alias field with Nomen Nescio <nobody@invalid.invalid> on first use. If you previously saved a custom alias, select **Use Nomen Nescio** to restore the default. A short alias uses the non-deliverable domain invalid.invalid. Direct connections reveal the source IP to Mixmin. SOCKS5 and HTTP CONNECT accept a host and port for a proxy that does not require credentials. **Use current server’s proxy** uses its proxy settings without using its NNTP login.

GhostPost submits to news.mixmin.net over TLS. It constructs a new article from the destination, subject and edited body. It omits the regular profile’s headers, signature and keys, reader identification, and reply references. A reply therefore posts without explicit thread linkage. Mixmin assigns the Message-ID and can add tracing or delivery headers. Names in quoted text and distinctive wording can still identify a poster. The Task Manager records server acceptance. Interrupted or unconfirmed deliveries retain the draft and require a decision before resending.

The optional declarative package kind `usenet-post` contains api, id, name, version and one nntps:// server URL. A route can provide a defaultFrom named mailbox and an iconPng containing a base64-encoded PNG up to 256 by 256 pixels. Scout displays the icon in the review header. Scout provides the review interface and network transport. These packages use neither scripts nor automatic events. Disabling or removing the route removes its compose action.

## Followup Scout

Install FollowupScout.scout-plugin through Settings → Plugins → Manage Plugins. On a public follow-up to a crosspost or a redirected thread, the composer displays the original groups, the author's Followup-To when present, and the public destinations as you edit them. “Direct future replies to” sets the Followup-To header on your regular Scout post. Choose one target group to keep later discussion there while sending your own reply to all the groups in the Newsgroup field. Preview source shows both headers. The existing private-email option for Followup-To: poster remains available before composing. GhostPost uses its own independently reviewed outgoing headers.

The followup-review package kind uses the standard package metadata and optional iconPng. The host supplies the review panel. GhostPost 0.1.3 includes the updated artwork.
