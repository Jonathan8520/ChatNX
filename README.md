# ChatNX

An AI chat app for the Nintendo Switch (homebrew). A native `.nro` written in
C++ with SDL2 and libcurl that talks to free AI services over HTTPS, directly
from the console. **No account, no token, nothing to set up.**

Unofficial homebrew project, not affiliated with Nintendo.

## Features

- Chat with free AI models through [Kilo Gateway](https://kilo.ai). **Auto**
  picks a working free model for you; the other free models of the moment are
  listed in the options.
- Ask about a Switch screenshot: pick it from the album, ask your question, a
  model that reads images answers.
- Ask for a picture in plain words ("draw a cabin in the snow"): it is drawn by
  [Pollinations](https://pollinations.ai) (with its small logo) and kept in a
  gallery with a full-screen zoom/pan viewer.
- Voice dictation with a USB microphone, transcribed by OVHcloud's Whisper.
- An interface in the style of the console's own settings, in light or dark
  (following the console by default), with the touchscreen working everywhere.
- Interface and answers in 28 languages, Arabic and Hebrew right to left.

## Screenshots

<!-- TODO: options.png and chat.png (and the others) come from the desktop
     build (tools/hostapp), whose Latin font differs from the console's: retake
     them on a console. -->

|  |  |
|:---:|:---:|
| ![A conversation with a generated picture](assets/screenshots/chat.png) | ![The same in the light theme](assets/screenshots/chat-light.png) |
| ![A question about a screenshot](assets/screenshots/screenshot-analysis.png) | ![Picking a screenshot from the album](assets/screenshots/captures.png) |
| ![The free models of the moment](assets/screenshots/models.png) | ![Options](assets/screenshots/options.png) |

## Requirements

- A Nintendo Switch running custom firmware (Atmosphère)
- A Wi-Fi connection

That's all: no account and no key, anywhere.

## Installation

Copy `ChatNX.nro` into the `/switch/` folder on the SD card, or send it over
the network with nxlink:

```
nxlink ChatNX.nro -a <switch-ip>
```

On first launch ChatNX shows what it sends where (below) and starts in the
console's own language. Its settings live in `sdmc:/config/ChatNX/config.json`
and are changed from the Options screen; there is nothing to edit by hand.

## Privacy and limits

ChatNX uses free AI models through Kilo Gateway, Pollinations and OVHcloud. No
account is needed. These free models may store your messages and screenshots
and use them to improve their services: don't send personal or confidential
information.

The free services have limits, per connection (so per home, not per console):

| Service | Used for | Limit |
|---|---|---|
| Kilo Gateway | chat, screenshot questions | 200 messages per hour |
| Pollinations | pictures | one picture every 45 seconds |
| OVHcloud AI Endpoints (Whisper) | dictation | 2 dictations per minute |

ChatNX says so when a limit is reached. The notice is shown again from
Options > About & privacy. Conversations stay on the SD card.

## Controls

| Button   | Action                                                                 |
|----------|------------------------------------------------------------------------|
| A        | Write a message / select                                               |
| B        | Back                                                                   |
| X        | New conversation                                                       |
| Y        | Retry a failed answer / rename or delete a conversation (sidebar)      |
| +        | Options                                                                |
| −        | Show/hide the conversation list                                        |
| L        | Ask about a screenshot (pick one from the album)                       |
| R (hold) | Dictate, release to send (USB microphone)                              |
| ←        | Go to the conversation list                                            |
| →        | Select the latest picture in the chat (A opens it)                     |
| ↑ / ↓    | Scroll / move (hold ZL or ZR to scroll faster)                         |
| ZL / ZR  | Zoom out / in (picture viewer)                                         |

In handheld mode the touchscreen works too: tap anything, including the button
hints at the bottom, and drag to scroll.

## Building

Requires [devkitPro](https://devkitpro.org) with `switch-dev` and the portlibs
`switch-sdl2`, `switch-sdl2_ttf`, `switch-curl`. From the devkitPro shell:

```
make            # or: ./scripts/build.sh
```

The `.nro` is produced at the project root. `sh tests/run.sh` runs the offline
tests on a PC, `sh tests/run_live.sh` checks the live services (see
[tests/README.md](tests/README.md)), and `tools/hostapp` runs the whole app on
Linux from a script (see [its README](tools/hostapp/README.md)).

## Code layout

Headers live in `include/`, implementations in `source/`:

- `main` — the console side: services, window, fonts, controller, system theme
- `app` — input (buttons and touch), navigation, answers arriving from the network
- `ui` — screen rendering and touch hit regions (palettes and geometry in `theme.h`)
- `gfx` — drawing primitives (text with font fallback and right-to-left, rounded rectangles, images)
- `net`, `kilo`, `catalog` — the Kilo Gateway client: requests, answers, the free-model list
- `imagegen` — Pollinations pictures
- `audio`, `speech`, `stt` — microphone capture, WAV preparation, Whisper transcription
- `history` — what of a conversation is sent to the model
- `store` — conversations and config on the SD card
- `i18n` — translations (`romfs/lang`, 28 languages)
- `util`, `json`, `album`, `keyboard` — helpers (strings, JSON, screenshots, system keyboard)

`scripts/service-check.py` checks the live services; a GitHub workflow runs it
every 6 hours and opens an issue when one breaks.

## Notes

- Free models come and go. Auto uses Kilo's free router, which picks one of
  them for each message, and a model you picked that stops being free switches
  you back to Auto.
- Conversations are saved on the SD card (custom `.cnx` format).
- The on-screen keyboard behaves better in handheld mode than docked.
- Answers are shown as plain text (any Markdown is stripped).
- **Typing is limited to the scripts the console itself supports.** The interface
  and the AI's replies work in all 28 languages, but text entry goes through the
  Switch's own keyboard, and the console ships keyboards for only eleven
  languages: Japanese, English, French, German, Italian, Spanish, Simplified and
  Traditional Chinese, Korean, Dutch, Portuguese and Russian. Hebrew, Arabic,
  Thai, Hindi and Greek have no Switch keyboard at all, and the Russian one lacks
  the Ukrainian letters і, ї, є and ґ. Those languages are readable but not
  typeable; voice dictation is the only other input path. This is a limitation of
  the console, not of the app — the system keyboard offers no way to add a
  layout.

## Acknowledgements

- [Kilo Gateway](https://kilo.ai) — the free AI models behind chat and screenshot questions
- [Pollinations](https://pollinations.ai) — picture generation
- [OVHcloud AI Endpoints](https://endpoints.ai.cloud.ovh.net) — Whisper speech-to-text for dictation
- [devkitPro / libnx](https://devkitpro.org) — the Switch toolchain and SDK
- SDL2, SDL2_ttf, libcurl, HarfBuzz and FreeType — rendering, networking, text shaping
- [Noto Sans](https://fonts.google.com/noto) fonts, [`stb_image`](https://github.com/nothings/stb) and [cJSON](https://github.com/DaveGamble/cJSON)

## License

Code under the MIT license (see [LICENSE](LICENSE)). Bundled third-party code and
assets keep their own licenses: the Noto Sans fonts under the SIL Open Font
License 1.1 (see `romfs/NOTO-OFL-LICENSE.txt`), `stb_image` (public domain / MIT)
and cJSON (MIT).
