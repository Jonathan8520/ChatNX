#include "audio.h"
#include "constants.h"
#include "speech.h"

#include <switch.h>
#include <SDL2/SDL.h>

#include <atomic>
#include <cstring>
#include <mutex>

// ============================================================================
//  AUDIO CAPTURE — libnx audin at 48 kHz stereo, handed out as a 16 kHz mono
//  WAV (speech.cpp does the conversion).
// ============================================================================

// audin hardware is fixed at 48 kHz stereo on Switch; any other rate is rejected.
static constexpr int SAMPLE_RATE  = 48000;
static constexpr int CHANNELS     = 2;
static constexpr int BITS         = 16;
static constexpr int BYTES_PER_S  = SAMPLE_RATE * CHANNELS * (BITS / 8);
static constexpr int MAX_SECONDS  = MIC_MAX_SECONDS;  // shared cap (constants.h)
static constexpr int SILENCE_PEAK = 500;     // peak amplitude below this = no real input
static constexpr int BUFFER_SIZE  = 0x4000;  // 16 KiB — larger to handle 48 kHz stereo
static constexpr int NUM_BUFFERS  = 4;       // ring of hardware buffers

static bool           g_serviceUp  = false;
static bool           g_deviceOpen = false;
static std::atomic<bool> g_capturing{false};
static u32            g_realSampleRate  = SAMPLE_RATE;
static u32            g_realChannelCount = CHANNELS;

// Recording thread state
static SDL_Thread*    g_captureThread = nullptr;
static std::mutex     g_pcmMutex;
static std::vector<uint8_t> g_pcmData;

// audin hardware buffers (must be 4K-aligned for DMA)
static AudioInBuffer  g_audioBufs[NUM_BUFFERS];
static uint8_t        g_audioBufData[NUM_BUFFERS][BUFFER_SIZE] __attribute__((aligned(0x1000)));

// ----------------------------------------------------------------------------
//  Capture thread
// ----------------------------------------------------------------------------

static int SDLCALL captureThreadFunc(void*) {
    // Submit all buffers to the hardware
    for (int i = 0; i < NUM_BUFFERS; ++i) {
        g_audioBufs[i].next     = nullptr;
        g_audioBufs[i].buffer   = g_audioBufData[i];
        g_audioBufs[i].buffer_size = BUFFER_SIZE;
        g_audioBufs[i].data_size   = BUFFER_SIZE;
        g_audioBufs[i].data_offset = 0;
        audinAppendAudioInBuffer(&g_audioBufs[i]);
    }

    audinStartAudioIn();

    int maxBytes = MAX_SECONDS * BYTES_PER_S;

    while (g_capturing.load()) {
        u32 count = 0;
        AudioInBuffer* buf = nullptr;
        // Collect all released buffers
        while (R_SUCCEEDED(audinGetReleasedAudioInBuffer(&buf, &count)) && buf != nullptr) {
            {
                std::lock_guard<std::mutex> lock(g_pcmMutex);
                if ((int)g_pcmData.size() < maxBytes) {
                    int space = maxBytes - (int)g_pcmData.size();
                    int copy  = (int)buf->data_size < space ? (int)buf->data_size : space;
                    g_pcmData.insert(g_pcmData.end(),
                                     (uint8_t*)buf->buffer,
                                     (uint8_t*)buf->buffer + copy);
                }
            }
            // Re-submit buffer
            buf->data_size   = BUFFER_SIZE;
            buf->data_offset = 0;
            audinAppendAudioInBuffer(buf);
            
            if (count == 0) break;
        }

        if (buf == nullptr) {
            SDL_Delay(5);
        }

        // Auto-stop at max duration
        {
            std::lock_guard<std::mutex> lock(g_pcmMutex);
            if ((int)g_pcmData.size() >= maxBytes) {
                g_capturing.store(false);
                break;
            }
        }
    }

    audinStopAudioIn();
    return 0;
}

// ----------------------------------------------------------------------------
//  Public API
// ----------------------------------------------------------------------------

bool audioInit() {
    if (g_serviceUp) return true;
    Result rc = audinInitialize();
    if (R_FAILED(rc)) {
        printf("[AUDIO] audinInitialize failed: 0x%08x\n", rc);
        return false;
    }
    g_serviceUp = true;
    printf("[AUDIO] audin service initialized.\n");
    return true;
}

void audioExit() {
    g_capturing.store(false);
    if (g_captureThread) { SDL_WaitThread(g_captureThread, nullptr); g_captureThread = nullptr; }
    if (g_deviceOpen) {
        audinStopAudioIn();
        g_deviceOpen = false;
    }
    if (g_serviceUp) {
        audinExit();
        g_serviceUp = false;
        printf("[AUDIO] audin service exited.\n");
    }
}

bool audioHasDevice() {
    if (!g_serviceUp) return false;

    // Try to enumerate audio input devices
    char names[0x100 * 8] = {};
    u32 count = 0;
    Result rc = audinListAudioIns(names, 8, &count);
    if (R_FAILED(rc)) {
        printf("[AUDIO] audinListAudioIns failed: 0x%08x\n", rc);
        return false;
    }
    return count > 0;
}

void audioStartCapture() {
    if (!g_serviceUp || g_capturing.load()) return;

    // Open the default audio input device if not already done
    if (!g_deviceOpen) {
        // List devices and open the first one
        char devName[0x100] = {};
        u32 count = 0;
        Result rc = audinListAudioIns(devName, 1, &count);
        if (R_FAILED(rc) || count == 0) {
            printf("[AUDIO] No audio input device available.\n");
            return;
        }

        // Pass 0 to let the driver choose its native rate/channels, then read back actuals.
        u32 sampleRate = 0;
        u32 channelCount = 0;
        PcmFormat format = PcmFormat_Int16;
        AudioInState devState = AudioInState_Stopped;
        rc = audinOpenAudioIn(devName, devName, 0, 0,
                              &sampleRate, &channelCount, &format, &devState);
        if (R_FAILED(rc)) {
            printf("[AUDIO] audinOpenAudioIn failed: 0x%08x\n", rc);
            return;
        }
        g_realSampleRate   = sampleRate   ? sampleRate   : SAMPLE_RATE;
        g_realChannelCount = channelCount ? channelCount : CHANNELS;
        printf("[AUDIO] Opened device: %s (%u Hz, %u ch)\n", devName, g_realSampleRate, g_realChannelCount);
        g_deviceOpen = true;
    }

    // Clear accumulated PCM data
    {
        std::lock_guard<std::mutex> lock(g_pcmMutex);
        g_pcmData.clear();
        g_pcmData.reserve(5 * BYTES_PER_S);  // pre-alloc ~5s
    }

    g_capturing.store(true);
    // Explicit stack: the default SDL thread stack is small and has overflowed on
    // this platform before. audin IPC + the capture loop are light, but give it
    // real headroom to rule the stack out as a crash cause.
    g_captureThread = SDL_CreateThreadWithStackSize(captureThreadFunc, "audin-cap", 512 * 1024, nullptr);
    if (!g_captureThread) {
        printf("[AUDIO] Failed to create capture thread: %s\n", SDL_GetError());
        g_capturing.store(false);
        return;
    }
    printf("[AUDIO] Capture started.\n");
}

std::vector<uint8_t> audioStopCapture() {
    g_capturing.store(false);
    if (g_captureThread) {                          // join — the thread is not detached
        SDL_WaitThread(g_captureThread, nullptr);
        g_captureThread = nullptr;
    }

    std::vector<uint8_t> pcm;
    {
        std::lock_guard<std::mutex> lock(g_pcmMutex);
        pcm = std::move(g_pcmData);
        g_pcmData.clear();
    }
    if (pcm.empty()) return {};

    // 48 kHz stereo (fixed by the hardware) -> 16 kHz mono, what Whisper works
    // at: a sixth of the upload.
    std::vector<int16_t> mono = toMono16k(reinterpret_cast<const int16_t*>(pcm.data()),
                                          pcm.size() / (2 * g_realChannelCount),
                                          g_realSampleRate, g_realChannelCount);
    if (mono.empty()) return {};

    // The Switch always exposes a default "DeviceIn" endpoint, so audin "records"
    // even with no real microphone — capturing only digital silence/noise. There is
    // no reliable libnx API to detect a physical mic (audinListAudioIns always
    // returns that endpoint; the filtered HOS command isn't wrapped), so we detect
    // "no usable input" from the signal: reject near-silent captures. This also
    // avoids Whisper hallucinating phrases on silence.
    int peak = peakAmplitude(mono);
    printf("[AUDIO] Capture stopped: %zu B raw -> %zu B mono, peak=%d.\n", pcm.size(), mono.size() * 2, peak);
    if (peak < SILENCE_PEAK) return {};   // no real input (or pure silence)

    return monoWav(mono, 16000);
}

bool audioIsCapturing() {
    return g_capturing.load();
}
