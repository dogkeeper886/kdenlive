# What an agent can ask Kdenlive

The contract between an AI agent and Kdenlive: each tool, its answer and its errors. It follows Playwright MCP: the agent lists the parts of the window, acts on one by its number, and reads what changed.

Status: every tool is built, and `cicd/check-mcp.py` checks them on every push. `cicd/check-agent.sh` lets a fresh Claude Code session use them. That check does not cut yet. "Tried" means a test probe did it inside an unchanged 26.12.0 on 2026-12-12, hidden and with a copy of a real project (12:38 long, 120 clips).

## How Kdenlive answers

Playwright puts a small helper inside the web page. This fork puts a helper inside Kdenlive, because only code inside Kdenlive can read the timeline: from outside it is a drawing.

```
Agent          click e34
  |  MCP
kdenlive_mcp   passes it on
  |  JSON-RPC, local socket
Helper         inside Kdenlive: finds part e34, checks it, acts, waits, compares
  |
Answer         result or error, dialog, messages, what changed
```

## The list of parts

`snapshot` returns text like this:

```
project: october.kdenlive, unsaved changes, 60 fps, revision 7, playhead 21325
- window "october.kdenlive"
  - toolbar "Main Toolbar"
    - button "Save" [ref=e34]
    - button "Undo" [disabled] [ref=e35]
- timeline
  - track "V1" video [ref=e43]
    - clip "13-04-57.avi" start=829 length=2573 [selected] [ref=e44]
    - gap start=3402 length=120
  - track "A1" audio [locked] [ref=e60]
```

| Part of the window | Where the helper reads it | Tried |
|---|---|---|
| Menus, buttons, tabs, fields, dialogs | Qt's accessibility data (`QAccessible`), read from inside | Yes: 279 parts visible, 130 with a name |
| Timeline: tracks, clips and gaps. Markers, subtitles and compositions are not listed yet | `TimelineItemModel` | Yes: all 120 clips of a real project |
| Project line at the top | Project, monitor, undo history | Yes |

- **A number belongs to one part.** It stays the same while the part, its role and its name stay the same, as in Playwright. A number that is no longer valid gives an error, never a guess. When Kdenlive rebuilds a list, such as the Project Bin after a new folder, its items get new numbers, and the answer shows them.
- **A name comes from Kdenlive**, as in Playwright, or else from the tooltip. Kdenlive left 28 of the 186 visible parts without one, so this fork adds them in Kdenlive's source, where screen readers find them too. `cicd/check-mcp.py` opens each tab of the window and expects a name on every button and field.
- **A panel holds its parts.** Both monitors have a button "Rewind", and the panel around it says which monitor it belongs to. Each track in the mixer and in the timeline is a group of its own.
- **All times are frames.** The project line gives the frames per second.
- **The revision** goes up with each edit, undo and redo, whoever made it.

## What every answer holds

| Section | Holds | Like |
|---|---|---|
| `status` | `completed` or `failed` | schema.org `actionStatus` |
| `error` | Why it failed, in one sentence | schema.org `error`, MCP `isError` |
| `dialog` | The open dialog: its text and its buttons with numbers. Left out when none is open | Playwright "Modal state" |
| `messages` | Messages Kdenlive showed **since this call started** | Playwright "Events" |
| `changed` | The lines removed and added in the list. Clips that only moved are counted in one line, such as `~ 118 clips moved by -60 frames, the first one to 4200` | Playwright snapshot changes |
| `revision` | The revision after the call | |

A refused call holds only `status` and `error`, and changes nothing.

Three rules the tests showed to be needed:

1. **Report what changed, not only "done".** A click on a clip missed, moved the playhead instead, and gave no error. Only the list showed it.
2. **Give only new messages.** After a successful cut, the message line still showed the error from the action before it.
3. **Answer when a dialog opens.** An action that opens a dialog returns only after the dialog closes, so the helper must not wait for it.

## Tools

### Look

| Tool | Input | Answers with | Kdenlive part |
|---|---|---|---|
| `snapshot` | `target` (optional part number) | The list, whole or below one part | See the table above |
| `take_screenshot` | `frame` (optional position in the timeline) | A picture of the window with its open dialogs and menus, and of nothing else on the screen. With `frame`, a picture of the video there | `QWidget::grab`. A copy of the project renders the frame, so the playhead stays |
| `watch` | `from`, `to` | One picture of a range of the finished video: up to 12 frames with their numbers, and below them the loudness of the sound from -60 to 0 dB. The text says which clip starts or ends at a frame | A copy of the project renders the frames and the sound, with all effects |

**Why `watch` draws a picture.** A model takes pictures, but no video and no sound. The picture shows both sides of every place where a clip starts or ends, and fills the widest gaps with the remaining frames. Tried on three October 2026 recordings: a cut left 16 frames of the third one, which starts black, so the video flashed black. `snapshot` lists such a scrap as one more clip, and `watch` shows it.

### Act on the window

| Tool | Input | Does | Fails when |
|---|---|---|---|
| `click` | `ref` | Clicks the middle of the part with the mouse: presses a button, opens a menu or a tab. On a clip of the timeline, it selects the clip. On a track, it makes the track active | The part is gone, hidden or disabled, or a dialog covers it |
| `type` | `ref`, `text`, `submit` (optional) | Replaces the text of a field, in any language. `submit` presses Enter after it, as in Playwright, because a field such as "Position" only acts on Enter | The part takes no text |
| `handle_dialog` | `button` (its text or number) | Presses that button | No dialog is open, or it has no such button |

**The mouse click is real.** It goes through Qt like the click of a user, with the function Qt's own test library uses, so it also closes an open menu that is in the way. A part that is scrolled out of view is pressed through its accessibility action, because the mouse would hit another part.

While a dialog is open, every tool but `snapshot`, `take_screenshot`, `watch`, `listen`, `find_pauses`, `click`, `type` and `handle_dialog` fails and names the dialog.

**Clips are selected through `TimelineModel::requestAddToSelection`, not with the mouse.** Tried: the mouse missed, the function worked.

### Edit the timeline

| Tool | Input | Does | Fails when |
|---|---|---|---|
| `cut_range` | `from`, `to`, `revision`, `tracks` (numbers, default: all) | Removes the range on those tracks and closes the gap, as one undo step | The revision is old, the range is empty or outside the project, or a track in it is locked |
| `undo` | `revision` | Undoes the last step and names it | There is nothing to undo, or the revision is old |

What the code says about `cut_range`:

- It calls `TimelineFunctions::extractZoneWithUndo`. Kdenlive's own "extract" command uses a marked zone when there is one, so it could cut a different range.
- `extractZoneWithUndo` **skips a locked track and still reports success**. The picture could then move while the sound stays. The helper checks for locked tracks first.
- When it fails halfway, the helper undoes the part that was done and adds no undo step.
- It moves the markers only when every track is cut and the markers are not locked, as Kdenlive's own command does. Subtitles stay where they are, also as in Kdenlive.
- `to` is the first frame that stays, so a cut from 280 to 340 removes 60 frames.
- Cutting one track of a recording moves its picture and its sound apart. On 2026-12-13 an agent did that to hide a small jump of the page, and the picture ran 1.4 to 2.4 seconds ahead of the voice. The tool's description now warns about it.

`undo` uses the undo history of the window (`MainWindow::m_commandStack`), which follows the open project.

### Listen

`find_pauses` measures how loud the sound is. `listen` writes down the words.

| Tool | Input | Answers with | Kdenlive part |
|---|---|---|---|
| `find_pauses` | `ref` of an audio track or a clip on one, `min_length` (frames, default: one second), `threshold` (dB, default: -38) | Each pause in timeline frames, with its loudness, and how loud the sound is in general | None: `kdenlive_mcp` reads the recording with ffmpeg |

| `listen` | `from`, `to` | The words in that range of the finished video, one line per sentence or part of one: `from=2178 to=2435 loudness=-26 dB: [2178]We [2186]frequently [2229]work`. The number before a word is the frame it starts at | The sound is rendered from a copy of the project, with all effects. Then Kdenlive's own script runs Whisper or VOSK, as chosen in Settings > Configure Kdenlive > Plugins |

`find_pauses` changes nothing. The agent decides which ranges to pass to `cut_range`, and starts from the last one, because each cut moves everything after it.

**How it listens.** A frame is loud when the 0.1 seconds around it are louder than the threshold. A noise shorter than 0.15 seconds, such as a click, doesn't end a pause. It reads the recording itself, so effects and volume changes in Kdenlive don't count, and it refuses a clip that doesn't play at normal speed.

**How well it listens.** On 2026-12-13 it heard the nine uncut October 2026 recordings, 25 minutes in a room with a loud fan, in two seconds. Compared with the 51 sections the owner had cut by hand:

| | Sections | Why |
|---|---|---|
| Found | 50 of 51 | 45 are covered for 90% or more. The other five hold speech between the pauses |
| Missed | 1 | 76% of it is as loud as speech, so it is not a pause. The owner cut words there |
| Extra | 60 | 19 lie in parts the owner left out at the start or end of a recording. 41 lie in parts the owner kept, 25 of them shorter than 1.5 seconds. The longest two, of 21 and 15 seconds, show the screen without a voice |

The result hardly moves with the settings: between -40 and -36 dB it finds 46 to 50. The owner doesn't cut a pause from edge to edge: about 0.6 seconds stay after the last word, and 0.35 seconds before the next one. The tool's description tells the agent so.

**How well `listen` hears.** On 2026-12-14 Whisper (`large-v3-turbo`) wrote down the eleven-minute October recording in one minute on an RTX 3060. Without a graphics card, two minutes of video took four.

- It mishears names and rare words: "Snapchat" for "snapshots", "poor requests" for "pull requests". The agent can compare with the text on the screen.
- It makes up words where nobody speaks. Those take less than 0.09 seconds each, real ones 0.21 or more on average, so the tool marks a line below 0.1 as "too fast for a voice, probably not said".
- Its times are good enough to find a sentence, not to cut at it. Of the first words after a pause, 61% start within 0.3 seconds of the real sound, and some are almost a second off. So the agent takes the exact place from `find_pauses` or `watch`.

## Example: a refused cut

```
cut_range  from=4200 to=4440 revision=7

status:    failed
error:     Track A1 is locked. Unlock it, or leave it out of tracks.
```

## Not proven yet

- The whole loop in a visible window. The probe ran hidden.
- File choosers drawn by the desktop. They may not be part of Kdenlive's window, so the helper may not see them.
- Names in dialogs, and in panels that are closed in the default layout, such as Markers and Media Browser.
