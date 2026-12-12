# Plan: control Kdenlive from an AI agent

**Goal:** a user installs this fork, adds one entry to their agent's MCP settings, and the agent can edit in the open Kdenlive window and check its own work.

**First real job:** find the pauses in a voice recording, cut them, close the gaps, and confirm the result.

Status: draft. Nothing here is built yet.

## Room to adjust

This plan sets the direction, not every detail. Whoever does the work may change the order, the design or the tools when the code shows a better way, and writes the reason here.

Three things stay fixed: the goal, the owner's check at the end of each step, and the licence files (`COPYING`, `LICENSES/`, `AUTHORS`).

## Layers

```
Agent (Claude Code, ...)
   |  MCP, over stdin/stdout
kdenlive_mcp          mcp/        new program, built and installed with Kdenlive
   |  JSON-RPC, over a local socket
Agent service         src/agent/  new code inside Kdenlive
   |  function calls
Kdenlive              timeline, monitors, messages, undo
```

| Layer | Its one job | Must not do |
|---|---|---|
| `kdenlive_mcp` | Translate MCP calls, and listen to audio files | Edit the project file |
| Agent service | Run an action, then report what happened | Know anything about MCP |
| Kdenlive | Edit, undo, draw | Change for the agent's sake, except for small hooks |

### Why this shape

- **Separate program, same repo.** `renderer/` already works this way: `kdenlive_render` is built with Kdenlive, installed next to it, and sends JSON over a local socket that only the same user can open (`src/render/renderserver.cpp`).
- **Local socket, not D-Bus.** One connection can carry structured results, errors and change notices. This replaces the earlier D-Bus idea.
- **MCP stays outside Kdenlive.** When MCP changes, only `mcp/` changes.

## References

| Part | Follow |
|---|---|
| Agent to `kdenlive_mcp` | [MCP 2026-07-28](https://modelcontextprotocol.io/specification/2026-07-28), plus the older handshake for agents that still use it |
| `kdenlive_mcp` to Kdenlive | [JSON-RPC 2.0](https://www.jsonrpc.org/specification), the message format MCP uses |
| Shape of an action's report | [schema.org Action](https://schema.org/Action): `object`, `actionStatus`, `result`, `error` |
| Shape of the timeline | [OpenTimelineIO](https://opentimelineio.readthedocs.io/en/latest/tutorials/otio-serialized-schema.html): tracks, clips, gaps, markers |
| What every reply contains | [Playwright MCP](https://playwright.dev/mcp/snapshots): result, error, open dialog, fresh snapshot |
| Edit code to reuse | [D-Ogi/kdenlive](https://github.com/D-Ogi/kdenlive) `src/scripting/` (GPL-3.0-or-later, keep the credit) |

## First actions

| Action | Does | Kdenlive code it uses |
|---|---|---|
| `get_status` | Project, playhead, unsaved changes, running jobs, open dialog, last message | `Core::displayMessage` and others |
| `get_timeline` | Tracks, clips, gaps, markers, revision number | `TimelineItemModel` |
| `see` | Picture of the window or of one video frame | Monitor, window |
| `find_pauses` | Silent parts of a clip, in timeline time | None: reads the recording with the bundled ffmpeg |
| `cut_range` | Remove a time range and close the gap, as one undo step | `TimelineFunctions::extractZone` |
| `undo` | Undo the last step | Undo stack |

**Every reply says:** did it work, what changed, the new revision, and any message or dialog Kdenlive showed.

**Every edit names the revision it was based on.** If the user changed the timeline in between, the edit is refused and the agent reads the timeline again.

## Steps

Each step ends with a check. The next one starts after the owner agrees.

1. **Build the fork unchanged**, from v26.12.0, as a Flatpak.
   Check: it opens a copy of a real project, and the installed Kdenlive still works.
2. **Make the fork stand on its own:** see "Files that only serve KDE" below.
   Check: GitHub builds and tests the fork, and no document or button sends this fork's users to KDE by mistake.
3. **Write the contract:** `mcp/ACTIONS.md`, with the input, reply and errors of each action above.
   Check: the owner approves it.
4. **One thin line through all layers:** only `get_status`.
   Check: Claude Code starts `kdenlive_mcp` and reports the name of the open project.
5. **See:** `get_timeline`, `see`, messages and dialogs.
   Check: the agent reports a refused action and an open dialog correctly.
6. **Act:** `cut_range` and `undo`.
   Check: automated tests in `tests/`, and the owner watches a cut and an undo happen in the window.
7. **Listen:** `find_pauses`.
   Check: compare with the 51 sections the owner cut by hand from the October 2026 recordings.
8. **The whole job:** the agent removes the pauses from a copy of the October project.
   Check: the owner reviews the result in Kdenlive.
9. **Release:** setup guide, a Flatpak other people can install, and a second look at every document.
   Check: it works for a fresh user account by following the guide only.

## Files that only serve KDE

Looked at on 2026-12-12, at v26.12.0. These are recommendations. `DOCS-MAP.md` holds the purpose of each document.

| File | Recommend | Why |
|---|---|---|
| `.gitlab-ci.yml`, `.kde-ci.yml`, `.craft.ini` | Replace with GitHub Actions, then delete | Every job comes from KDE's own GitLab projects, so none runs on GitHub. Carry over the build, the tests and `validate-xml-files.py` |
| `.gitlab/issue_templates/` | Delete | One sends people to KDE's bug tracker, the other is KDE's release checklist |
| `.well-known/` | Delete, with its entry in `REUSE.toml` | Points to KDE's funding page |
| `packaging/snap/`, `snapcraft.yaml` | Delete, with the entry in `REUSE.toml` | KDE switched its own Snap build off because it fails |
| `packaging/kdenlive-lnx-withalldeps.sh`, `packaging/kdenlive-msys2.sh` | Delete | Last real update in 2019, for Qt 5. Nothing uses them |
| `.flatpak-manifest.json`, `packaging/flatpak/` | Keep and update | This is how the fork is built. It needs the fork's app ID |
| `README.md` | Rewrite | Describes KDE's project and sends contributors there |
| `dev-docs/contributing.md` | Rewrite | Describes merge requests and releases on KDE's GitLab |
| `dev-docs/packaging.md` | Delete | Lists KDE's package locations and a retired PPA. No file links to it |
| `dev-docs/architecture.md` | Rewrite | Last changed in 2020. Says nothing about the timeline, the monitors or the agent |
| `dev-docs/build.md` | Update | Clones from KDE, and its Docker example uses a system too old for this version |
| `dev-docs/coding.md`, `data/effects/README.md` | Fix small errors | One broken link each, Qt 5 links, and a file that was renamed |
| `src/main.cpp` | Update | "Report bugs" opens KDE's bug tracker |
| `tests/`, `appiumtests/`, `fuzzer/`, `benchmark/`, `validate-xml-files.py`, code style files | Keep | They build, run or test the code |
| `dev-docs/fileformat.md`, `dev-docs/mlt-intro.md`, `benchmark/README.md`, `data/resourceproviders/README.md`, `src/lib/external/kiss_fft/README.md` | Keep | Still true for the fork |
| `testingArea/`, `tidy.sh`, `.tarignore` | Decide during the work | Nothing in the repo uses them, and they do no harm |

A deleted file that KDE still edits causes a small conflict at each merge from upstream. `.gitlab-ci.yml` and `.kde-ci.yml` each changed 8 times in the last year.

## How a user starts it

Flatpak (`APP_ID` is decided below):

```json
{ "mcpServers": { "kdenlive": {
  "command": "flatpak",
  "args": ["run", "--command=kdenlive_mcp", "APP_ID"] } } }
```

Normal install: `"command": "kdenlive_mcp"`.

If Kdenlive isn't open, every action answers "Kdenlive is not running" instead of failing silently.

## Decisions

| Question | Proposal |
|---|---|
| Which version to start from? | v26.12.0, the newest release. Its Flatpak runtime is 6.11 |
| Language of `kdenlive_mcp`? | C++ with Qt, like `kdenlive_render`, so it ships with Kdenlive and needs no extra install. The cost: we write the small MCP message part ourselves |
| App ID? | Its own ID, so it installs beside the official Kdenlive with separate settings |
| Who may connect? | Only the same user, and only while a switch in Kdenlive's settings is on |

## Not proven yet

- That the fork builds on Rocky Linux 9. Only the Flatpak route is realistic there.
- That two Flatpak processes of the same app can share the socket. Step 4 tests this.
- That Kdenlive's app ID can be changed without side effects. Step 1 tests this.
- That pauses can be found reliably in these recordings. Step 7 tests this.

## Not in the first version

Effects, titles, transitions, zoom, subtitles, rendering, speech to text, Windows and macOS.
