// Dictation: what the recording becomes before it is sent, and how the answer
// is read. The resampler is checked on synthetic tones whose spectrum is known.
#include "check.h"
#include "suites.h"
#include "speech.h"

#include <cmath>
#include <vector>

using check::is;

static const double PI = 3.14159265358979323846;

// Interleaved stereo at 48 kHz: a sine of `hz` on both channels.
static std::vector<int16_t> stereoTone(double hz, double seconds, int amplitude) {
    size_t frames = (size_t)(48000 * seconds);
    std::vector<int16_t> s(frames * 2);
    for (size_t i = 0; i < frames; ++i) {
        int16_t v = (int16_t)std::lround(amplitude * std::sin(2 * PI * hz * i / 48000.0));
        s[2 * i] = v;
        s[2 * i + 1] = v;
    }
    return s;
}

static double rms(const std::vector<int16_t>& x, size_t skip) {
    double acc = 0;
    size_t n = 0;
    for (size_t i = skip; i + skip < x.size(); ++i, ++n) acc += (double)x[i] * x[i];
    return n ? std::sqrt(acc / n) : 0;
}

static int zeroCrossings(const std::vector<int16_t>& x) {
    int z = 0;
    for (size_t i = 1; i < x.size(); ++i) if ((x[i - 1] < 0) != (x[i] < 0)) ++z;
    return z;
}

int run_speech() {
    check::reset();

    check::section("48 kHz stereo -> 16 kHz mono");
    {
        std::vector<int16_t> in = stereoTone(1000, 1.0, 10000);
        std::vector<int16_t> out = toMono16k(in.data(), in.size() / 2, 48000, 2);
        is("one third of the frames", out.size() == 16000, std::to_string(out.size()));
        double gain = rms(out, 64) / (10000 / std::sqrt(2.0));
        is("1 kHz passes at full level", gain > 0.97 && gain < 1.03, std::to_string(gain));
        int z = zeroCrossings(out);
        is("1 kHz stays 1 kHz", z >= 1990 && z <= 2010, std::to_string(z));
    }
    {
        // 12 kHz cannot exist at 16 kHz: without the low-pass it would fold
        // back to 4 kHz, right in the speech band.
        std::vector<int16_t> in = stereoTone(12000, 1.0, 10000);
        std::vector<int16_t> out = toMono16k(in.data(), in.size() / 2, 48000, 2);
        double left = rms(out, 64) / (10000 / std::sqrt(2.0));
        is("12 kHz is filtered out, not aliased", left < 0.01, std::to_string(left));
        std::vector<int16_t> in9 = stereoTone(9000, 1.0, 10000);
        std::vector<int16_t> out9 = toMono16k(in9.data(), in9.size() / 2, 48000, 2);
        double left9 = rms(out9, 64) / (10000 / std::sqrt(2.0));
        is("9 kHz (just above the new Nyquist) strongly cut", left9 < 0.05, std::to_string(left9));
    }
    {
        std::vector<int16_t> in = {1000, -1000, 3000, 1000, -32768, -32768, 32767, 32767};
        std::vector<int16_t> out = toMono16k(in.data(), 4, 16000, 2);
        is("16 kHz stereo: channels averaged, no resampling",
           out.size() == 4 && out[0] == 0 && out[1] == 2000 && out[2] == -32768 && out[3] == 32767);
        std::vector<int16_t> full = stereoTone(1000, 0.1, 32767);
        std::vector<int16_t> o = toMono16k(full.data(), full.size() / 2, 48000, 2);
        // Filter ripple pushes a full-scale sine a hair past the limits: it
        // must clamp there, not wrap to the opposite sign.
        bool sameSign = true;
        for (size_t i = 40; i + 40 < o.size(); ++i) {
            double expect = std::sin(2 * PI * 1000 * (3.0 * i) / 48000.0);
            if (expect > 0.9 && o[i] < 0) sameSign = false;
            if (expect < -0.9 && o[i] > 0) sameSign = false;
        }
        is("full-scale input clamps, never wraps", sameSign && peakAmplitude(o) > 32000,
           std::to_string(peakAmplitude(o)));
        std::vector<int16_t> mono44 = stereoTone(440, 0.5, 8000);
        std::vector<int16_t> o44 = toMono16k(mono44.data(), mono44.size() / 2, 44100, 2);
        is("other rates: interpolated to 16 kHz", o44.size() == (size_t)(24000 * 16000 / 44100), std::to_string(o44.size()));
        is("nothing in, nothing out", toMono16k(nullptr, 0, 48000, 2).empty() && toMono16k(in.data(), 4, 0, 2).empty());
        int16_t one[2] = {500, 700};
        is("a single frame survives", toMono16k(one, 1, 48000, 2).size() == 1);
        std::vector<int16_t> fifteen = stereoTone(300, 15.0, 3000);
        std::vector<int16_t> o15 = toMono16k(fifteen.data(), fifteen.size() / 2, 48000, 2);
        is("15 s clip: 2.9 MB -> 480 KB", monoWav(o15, 16000).size() == 44 + 480000,
           std::to_string(monoWav(o15, 16000).size()));
    }

    check::section("WAV container");
    {
        std::vector<int16_t> pcm = {0, 1, -1, 32767, -32768};
        std::vector<uint8_t> w = monoWav(pcm, 16000);
        auto u32 = [&](size_t at) { return (uint32_t)w[at] | (uint32_t)w[at + 1] << 8 | (uint32_t)w[at + 2] << 16 | (uint32_t)w[at + 3] << 24; };
        auto u16 = [&](size_t at) { return (uint16_t)(w[at] | w[at + 1] << 8); };
        is("RIFF/WAVE/fmt /data tags", std::string(w.begin(), w.begin() + 4) == "RIFF"
           && std::string(w.begin() + 8, w.begin() + 16) == "WAVEfmt " && std::string(w.begin() + 36, w.begin() + 40) == "data");
        is("sizes", w.size() == 54 && u32(4) == 46 && u32(40) == 10);
        is("PCM, mono, 16 kHz, 16-bit", u16(20) == 1 && u16(22) == 1 && u32(24) == 16000 && u32(28) == 32000
           && u16(32) == 2 && u16(34) == 16);
        is("samples little-endian", u16(44 + 6) == 0x7FFF && u16(44 + 8) == 0x8000 && u16(44 + 4) == 0xFFFF);
    }

    check::section("peak, language");
    is("peak of silence", peakAmplitude(std::vector<int16_t>(100, 0)) == 0);
    is("peak counts negatives (and -32768)", peakAmplitude({3, -32768, 5}) == 32768);
    is("zh-CN -> zh", sttLanguage("zh-CN") == "zh" && sttLanguage("zh-TW") == "zh");
    is("fr stays fr", sttLanguage("fr") == "fr" && sttLanguage("").empty());

    check::section("transcriptionText");
    // The exact answer OVHcloud's Whisper gave on 2026-12-06 for a TTS clip.
    is("real answer, leading space trimmed",
       transcriptionText(R"({"text":" Hello, this is a test of the voice dictation feature on the Nintendo Switch","usage":{"type":"duration","seconds":5.0}})")
           == "Hello, this is a test of the voice dictation feature on the Nintendo Switch");
    is("UTF-8 kept", transcriptionText(R"({"text":" こんにちは"})") == "\xe3\x81\x93\xe3\x82\x93\xe3\x81\xab\xe3\x81\xa1\xe3\x81\xaf");
    // ...and what it "heard" in a 1 s 440 Hz tone with language=fr.
    is("subtitle-credit hallucination dropped", transcriptionText(R"({"text":" Sous-titrage ST' 501"})").empty());
    is("same, other spelling", transcriptionText(R"({"text":"Thanks for watching!"})").empty());
    is("a real sentence containing it is kept",
       transcriptionText(R"({"text":" Thanks for watching my kids yesterday"})") == "Thanks for watching my kids yesterday");
    is("only spaces -> empty", transcriptionText(R"({"text":"   "})").empty());
    is("rate-limit body -> empty", transcriptionText(R"({"message":"API rate limit exceeded","request_id":"x"})").empty());
    is("not JSON -> empty", transcriptionText("<html>").empty() && transcriptionText("").empty());

    return check::report("speech");
}
