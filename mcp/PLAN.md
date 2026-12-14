# Plan: control Kdenlive from an AI agent

**Goal:** a user installs this fork, adds one entry to their agent's MCP settings, and the agent can edit in the open Kdenlive window and check its own work.

**First real job:** find the pauses in a voice recording, cut them, close the gaps, and confirm the result.

Status: steps 1 to 6 are done, and step 7 waits for the owner's review. An agent can list the window's parts and the timeline, look at the window and the video, click, type and answer dialogs. It can cut a range, undo it, find the pauses in a recording, watch a range of the result as a picture, and read the words spoken in it.

## Room to adjust

This plan sets the direction, not every detail. Whoever does the work may change the order, the design or the tools when the code shows a better way, and writes the reason here.

Three things stay fixed: the goal, the owner's check at the end of each step, and the licence files (`COPYING`, `LICENSES/`, `AUTHORS`).

## Layers

```
Agent (Claude Code, ...)
   |  MCP, over stdin/stdout
kdenlive_mcp          mcp/        new program, built and installed with Kdenlive
   |  JSON-RPC, over a local socket
Helper                src/agent/  new code inside Kdenlive
   |  function calls
Kdenlive              timeline, monitors, messages, undo
```

| Layer | Its one job | Must not do |
|---|---|---|
| `kdenlive_mcp` | Translate MCP calls, and listen to audio files | Edit the project file |
| Helper | List the parts, act on one, report what changed | Know anything about MCP |
| Kdenlive | Edit, undo, draw | Change for the agent's sake, except for small hooks |

### Why this shape

- **A helper inside, like Playwright.** Playwright controls a web page through a small helper inside the page. Only code inside Kdenlive can read the timeline, because from outside it is a drawing.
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

## Tools

[`ACTIONS.md`](ACTIONS.md) holds the contract: each tool, its answer and its errors. It follows Playwright MCP: list the parts, act on one by its number, read what changed.

## Steps

Each step ends with a check. CI comes first: each tool gets an expect in `cicd/check-mcp.py` before it is built, and GitHub runs that check on every push.

1. **Build the fork unchanged**, from v26.12.0, with the `kdenlive-build` skill. *Done on 2026-12-12.*
   Check: it opens a copy of a real project, and the installed Kdenlive still works.
2. **Write the contract:** [`ACTIONS.md`](ACTIONS.md).
   Check: the owner approves it.
3. **One thin line through all layers:** `snapshot`, with the project line and the buttons only.
   Check: Claude Code starts `kdenlive_mcp`, names the open project and lists the toolbar. *Passed on 2026-12-12, with Kdenlive hidden.*
4. **Look and act on the window:** the timeline in `snapshot`, `take_screenshot`, `click`, `type`, `handle_dialog`.
   Check: the agent reports a refused action and an open dialog correctly, and selects a clip by its number. *Passed on 2026-12-13:* a fresh Claude Code session did it with the local build (`cicd/check-agent.sh`), through `claude mcp add --scope user kdenlive -- ~/kdenlive-local/prefix/bin/kdenlive_mcp`.
5. **Edit:** `cut_range` and `undo`.
   Check: the owner watches a cut and an undo happen in the window, and a cut on a locked track is refused with a clear message.
6. **Listen:** `find_pauses`.
   Check: compare with the 51 sections the owner cut by hand from the October 2026 recordings. *Done on 2026-12-13:* it finds 50 of them, see [`ACTIONS.md`](ACTIONS.md).
7. **The whole job:** the agent puts an uncut recording in a new project and removes its pauses.
   Check: the owner reviews the result in Kdenlive. *Ready for review on 2026-12-13:* a fresh Claude Code session took 89 pauses out of an eleven-minute recording in six minutes, with the MCP tools only. Each cut matched the list, the saved file has no gap, and it opens again without a dialog. `cicd/check-mcp.py` does the same job with a small recording on every push.
   *Several recordings:* the owner records one clip per screen, and a pause can run from one clip into the next. On 2026-12-13 a fresh session joined three of them (2:19), cut the quiet parts (1:57 left), and checked each join with `watch`. No black frame was left of a clip that starts black, and picture and sound stay together.
8. **Make the fork stand on its own:** see "Files that only serve KDE" below.
   Check: GitHub builds and tests the fork, and no document or button sends this fork's users to KDE by mistake.
9. **Release:** setup guide, a package other people can install, and a second look at every document.
   Check: it works for a fresh user account by following the guide only.

**Changed on 2026-12-12:** "Make the fork stand on its own" moved from step 2 to step 8, because no step before the release depends on it. GitHub Actions already builds each push to `agent-control`, in a clean container on the owner's PC (`cicd/`). It runs no unit tests. Instead it starts Kdenlive on a private desktop and expects what a user must see (`cicd/check-launch.py`): the project opens with its clips, no dialog is open, the window matches a reference picture, and two clips can be added and selected. Step 1 uses a direct build instead of a Flatpak, because the owner wants to know that the code builds before choosing a package.

**Changed on 2026-12-13:** The owner asked for the check before the feature. `cicd/check-mcp.py` calls each tool through `kdenlive_mcp`, as an agent does, and dogtail reads the result from outside. On the owner's word, the steps now follow each other without a stop, and each tool is pushed when its check passes.

## Files that only serve KDE

Looked at on 2026-12-12, at v26.12.0. These are recommendations. `DOCS-MAP.md` holds the purpose of each document.

| File | Recommend | Why |
|---|---|---|
| `.gitlab-ci.yml`, `.kde-ci.yml`, `.craft.ini` | Replace with GitHub Actions, then delete | Every job comes from KDE's own GitLab projects, so none runs on GitHub. Carry over the build, the tests and `validate-xml-files.py` |
| `.gitlab/issue_templates/` | Delete | One sends people to KDE's bug tracker, the other is KDE's release checklist |
| `.well-known/` | Delete, with its entry in `REUSE.toml` | Points to KDE's funding page |
| `packaging/snap/`, `snapcraft.yaml` | Delete, with the entry in `REUSE.toml` | KDE switched its own Snap build off because it fails |
| `packaging/kdenlive-lnx-withalldeps.sh`, `packaging/kdenlive-msys2.sh` | Delete | Last real update in 2019, for Qt 5. Nothing uses them |
| `.flatpak-manifest.json`, `packaging/flatpak/` | Keep and update | One way to package the fork for other people. It needs the fork's app ID |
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

- That two Flatpak processes of the same app can share the socket. Step 9 tests this, if the package is a Flatpak.
- That Kdenlive's app ID can be changed without side effects. Step 8 tests this.
- That pauses can be found reliably in these recordings. Step 6 tests this.
- Why `titlertest` fails in the build on Rocky Linux 9. The other 40 tests pass.
- Why Kdenlive crashed once, in about 55 starts, while it opened the test project on 2026-12-13. The playback thread (`consumer_read_ahead_thread` in MLT) used a colour clip that was already freed. The agent's code was not involved, so CI can fail once in a while on this bug of 26.12.0.
- Why Kdenlive stopped once more at the same step, in a GitHub run on 2026-12-13, with `Fatal glibc error: tpp.c:84`. The next attempt passed, and 270 starts under a debugger did not repeat it.

[`ACTIONS.md`](ACTIONS.md) lists what is not proven about the tools.

## Not in the first version

Effects, titles, transitions, zoom, subtitles, rendering, Windows and macOS.
