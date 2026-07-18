# ChatNX

An AI chat client for the Nintendo Switch (homebrew). A native `.nro` app written
in C++ with SDL2 and libcurl that talks to [Puter](https://puter.com)'s AI gateway
over HTTPS, directly from the console.

Unofficial homebrew project, not affiliated with Nintendo.

## Requirements

- Nintendo Switch on Custom Firmware (Atmosphère)
- A Wi-Fi connection
- A Puter account and an API token ([puter.com/dashboard](https://puter.com/dashboard))

## Installation

Copy `ChatNX.nro` into the `/switch/` folder on the SD card, or send it over
the network with nxlink:

```
nxlink ChatNX.nro -a <switch-ip>
```

On first launch the app creates `sdmc:/config/ChatNX/config.json`. You can enter
the token from inside the app (Y on the config screen) or edit that file directly:

```json
{
  "puter_token": "<your token>",
  "model": "claude-haiku-4-5",
  "image_driver": "cloudflare-image-generation",
  "language": "fr"
}
```

The token is never displayed or written to logs, and `config.json` is git-ignored.

## Controls

| Button | Action                        |
|--------|-------------------------------|
| A      | Write a message / confirm     |
| B      | Back                          |
| X      | New conversation              |
| +      | Options                       |
| −      | Show/hide the sidebar         |
| L      | Delete the conversation       |
| ↑ / ↓  | Scroll / navigate             |
| Y      | Enter the token (config screen) |

In handheld mode the touchscreen works: tap the buttons, scroll the chat with a finger.

## Building

Requires [devkitPro](https://devkitpro.org) with `switch-dev` and the portlibs
`switch-sdl2`, `switch-sdl2_ttf`, `switch-curl`. From the devkitPro shell:

```
make            # or: ./scripts/build.sh
```

The `.nro` is produced at the project root.

## Code layout

Headers live in `include/`, implementations in `source/`:

- `main` — initialization, main loop, input (pad + touch)
- `ui` — screen rendering and touch hit-tests (geometry in `theme.h`)
- `gfx` — drawing primitives (text, anti-aliased rounded rectangles)
- `net` — Puter client (chat and quota, on detached threads)
- `store` — persistence of conversations and config on the SD card
- `i18n` — translations (full UI and AI responses in 28 languages)
- `util`, `json`, `album`, `keyboard` — helpers (strings, parsing, screenshots, keyboard)

## Notes

- The Puter quota is shared across all models.
- Conversations are saved on the SD card (custom `.cnx` format).
- The on-screen keyboard behaves better in handheld mode than docked.
- Responses are shown as plain text (any Markdown is stripped).

## License

Code under the MIT license (see [LICENSE](LICENSE)). Bundled third-party assets
keep their own licenses: the Noto Sans fonts under the SIL Open Font License 1.1
(see `romfs/NOTO-OFL-LICENSE.txt`) and `stb_image` (public domain / MIT).
