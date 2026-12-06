# The README screenshots (assets/screenshots), against the live services:
#   CHATNX_ALBUM=<a folder of 16:9 pictures> SDL_VIDEODRIVER=dummy CHATNX_FONTS=romfs \
#     tools/hostapp/build/chatnx_host tools/hostapp/readme-screenshots.txt out/
# then convert out/*.bmp to PNG. Answers and pictures differ on every run.
frames 10
press A
type Suggest three relaxing Switch games, one short line each.
press A
idle 90000
type Draw a cozy wooden cabin in a snowy forest at night, warm window lights
press A
idle 150000
frames 60
shot chat
systheme light
frames 5
shot chat-light
systheme dark
press X
press L
frames 60
press RIGHT
frames 5
type What is happening in this screenshot? Answer in two sentences.
press A
idle 120000
frames 40
shot screenshot-analysis
press PLUS
press A
frames 15
shot models
press B
frames 5
systheme light
frames 5
shot options
press B
press L
frames 60
press RIGHT
press RIGHT
frames 10
shot captures
