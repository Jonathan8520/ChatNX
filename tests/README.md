# Tests

Two suites, both runnable from a development machine with no Switch attached.

```sh
sh tests/run.sh                                  # offline, free, no network
sh tests/run.sh store i18n                       # just those suites
sh tests/run.sh --clean                          # force a full rebuild
PUTER_TOKEN=eyJ... sh tests/run_live.sh          # checks the live Puter API
```

Both exit non-zero on failure.

Everything links into a single `tests/build/chatnx_tests.exe`, and the build is
incremental: rerunning with nothing changed writes no new file at all. Real-time
antivirus stops to inspect every freshly written unsigned executable, so one
binary that usually is not rebuilt beats five that always are. If Avast (or
similar) still interrupts on the first build of the day, whitelist
`tests/build/`.

## `run.sh` — offline

Compiles `util.cpp`, `json.cpp`, `store.cpp` and `i18n.cpp` with the host
compiler and exercises them directly. Those four are portable C++; only
`types.h` reaches for `<switch.h>` and `<SDL2/SDL.h>`, which `tests/stubs`
supplies with just the names those headers need. Nothing here is part of the
Switch build — the Makefile compiles `source` only.

Two files are generated into `tests/build` rather than edited in place, so the
tests drive the real code without an SD card:

- `constants.h` with the `sdmc:/` paths pointed at a scratch directory
- a copy of `i18n.cpp` with `romfs:/lang` pointed at the repo's `romfs/lang`

Covered, 94 checks across five suites: base64 (the images and STT audio ride on
it), `jsonEscape`, the `.cnx` escaping, `utf8Truncate`, token validation,
response parsing for every provider shape, config migration and the
driver/model pairing rules, `.cnx` round-trips including recovery from an
interrupted save, all 28 languages plus the English fallback, and image
decoding through `stb_image` including hostile input. Two checks fuzz all 256
byte values.

Needs a host `g++` (`scoop install mingw`); override with `CXX=...`.

## `run_live.sh` — drift detection

Offline tests cannot see the failure mode that actually took chat down: Puter
changing under us. In Sept 2026 the OpenAI-compatible chat endpoint went
subscription-only and started answering `402` for every free account, and
separately `gpt-5.5` began rejecting the `temperature` the app sends. Neither is
visible to the compiler.

So this suite asks the real API: does every model in `MODELS[]` still answer,
do the assumptions `buildRequest` is built on still hold (a message with role
`error` and one with empty content must still be *rejected*, and the app's
stand-ins must still be *accepted*), do the drivers in `IMAGE_ENGINES[]` still
exist, does speech-to-text still take the WAV shape `audio.cpp` produces, and
does `/metering/usage` still report its allowance in the unit the Usage screen
prints.

Image engines are probed for existence rather than exercised, because
generating costs credits; pass `--images` to actually generate one per engine.
The token is read from the environment only — never from a file in the repo.

Run this after any Puter-facing change, and whenever chat misbehaves for no
reason the code can explain.
