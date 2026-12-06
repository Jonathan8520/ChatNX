# Tests

Two suites, both runnable from a development machine with no Switch attached.

```sh
sh tests/run.sh                  # offline, free, no network
sh tests/run.sh store i18n       # just those suites
sh tests/run.sh --clean          # force a full rebuild
sh tests/run_live.sh             # the live services (network)
```

Both exit non-zero on failure.

Everything links into a single `tests/build/chatnx_tests.exe`, and the build
is incremental: rerunning with nothing changed writes no new file at all.
Real-time antivirus stops to inspect every freshly written unsigned executable,
so one binary that usually is not rebuilt beats several that always are. If
Avast (or similar) still interrupts on the first build of the day, whitelist
`tests/build/`.

## `run.sh` — offline

Compiles the portable part of the app (`util`, `json`, `kilo`, `catalog`,
`imagegen`, `speech`, `history`, `store`, `i18n`) with the host compiler and
exercises it directly. Only `types.h` reaches for `<switch.h>` and
`<SDL2/SDL.h>`, which `tests/stubs` supplies with just the names those headers
need. Nothing here is part of the Switch build — the Makefile compiles
`source` only.

Two files are generated into `tests/build` rather than edited in place, so the
tests drive the real code without an SD card:

- `constants.h` with the `sdmc:/` paths pointed at a scratch directory
- a copy of `i18n.cpp` with `romfs:/lang` pointed at the repo's `romfs/lang`

Covered, about 300 checks across nine suites:

- `json`, `kilo`: the request body sent to Kilo Gateway (text turns, never an
  empty message, image parts, the image tool) and every answer shape seen live
  (text, `null` content, tool call, errors), with the failure classes the app
  turns into messages;
- `catalog`: parsing a trimmed real `GET /models` answer, which models are free,
  which read images, the choice of the vision model, the cache round-trip;
- `history`: what is sent of a conversation (error bubbles never, only the
  latest screenshot, merged turns, windowing);
- `image`: the Pollinations URL, the file extension from the bytes, `stb_image`
  on the bundled pictures;
- `speech`: the WAV sent for dictation (resampling, filter) and the cleanup of
  Whisper's text;
- `store`: config migration (a 1.x `puter_token` is dropped and the file
  rewritten, an unknown model falls back to Auto, the theme), `.cnx` round-trips
  including recovery from an interrupted save;
- `util`, `i18n`: base64, escaping, UTF-8 cuts, conversation titles, all 28
  languages plus the English fallback.

Needs a host `g++` (`scoop install mingw` on Windows); override with `CXX=...`.

## `run_live.sh` — the live services

Offline tests cannot see the failure that actually stops ChatNX: a free service
changing under it. A free model starting to ask for an account, an endpoint
moving, a different answer format — none of that is visible to the compiler.

So this asks the real services, anonymously like the app, five questions: does
Kilo Gateway's free router answer, does its catalog still list free models and
one that reads images, does that model read a small picture, does Pollinations
draw, does OVHcloud's Whisper transcribe. Each ends OK, LIMITED or FAIL; LIMITED
(HTTP 429, or Pollinations' 402) is a free limit reached from this connection,
not an outage.

The same script (`scripts/service-check.py`, Python 3, standard library only)
runs every 6 hours on GitHub and opens an issue labelled `service-down` when a
check fails. Run it by hand after any change to how the app talks to a service,
and whenever the app misbehaves for no reason the code can explain.

GitHub turns a scheduled workflow off after 60 days without activity in the
repository, and says so in the Actions tab: turn "Service monitor" back on
there (or push anything) to keep the checks running.
