# Desktop runner

Runs the real app (`app.cpp`, `ui.cpp`, `gfx.cpp`, the network clients) on
Linux, driven by a script instead of a controller, and saves the screen at any
step. It is how the UI is checked without a console and how the README
screenshots are made.

What it replaces: the console services (`main.cpp`, `album.cpp`, `audio.cpp`,
`keyboard.cpp`) by `main_host.cpp` and `fakes.cpp`, and `<switch.h>` by a
small stub. The SD card is `tools/hostapp/build/sd/`. Requests go to the real
services.

```
sh tools/hostapp/build.sh            # needs g++, SDL2, SDL2_ttf, libcurl
SDL_VIDEODRIVER=dummy CHATNX_FONTS=romfs tools/hostapp/build/chatnx_host script.txt out/
```

A script is one command per line (see the top of `main_host.cpp`):

```
press A                 # accept the notice
type Hello there        # what the system keyboard will return
press A                 # open it: the message is sent
idle                    # wait for the answer
shot chat               # out/chat.bmp
systheme light
shot chat_light
expect Chat
```

Environment: `CHATNX_ALBUM` (a folder of pictures standing for the album),
`CHATNX_WAV` (what the microphone records), `CHATNX_MIC=0` (no microphone),
`CHATNX_CJK_FONT` (a font with Chinese, Japanese and Korean glyphs, which the
console has built in). The console's own fonts are not available on a PC:
Latin text is drawn with the bundled Noto Sans, so it looks slightly different
from the console.
