#include "speech.h"
#include "cJSON.h"

#include <cmath>
#include <cstring>

static constexpr uint32_t TARGET_RATE = 16000;

// Windowed-sinc low-pass for decimation by `factor`: cutoff a little under the
// new Nyquist (7 kHz of 8 kHz at 16 kHz out), 63 taps with a Hamming window,
// i.e. a ~2.5 kHz transition at 48 kHz in. Speech intelligibility lives below
// 4 kHz, so the gentle edge costs nothing; folding 8-24 kHz noise back into
// the speech band would.
static std::vector<float> lowPass(uint32_t factor) {
    const int taps = 63;
    const int mid = taps / 2;
    const double cutoff = 7000.0 / (TARGET_RATE / 2.0 * factor);   // as a fraction of the input Nyquist
    const double pi = 3.14159265358979323846;
    std::vector<float> h(taps);
    double sum = 0;
    for (int n = 0; n < taps; ++n) {
        int k = n - mid;
        double sinc = k == 0 ? cutoff : std::sin(pi * cutoff * k) / (pi * k);
        double window = 0.54 - 0.46 * std::cos(2.0 * pi * n / (taps - 1));
        h[n] = (float)(sinc * window);
        sum += h[n];
    }
    for (float& v : h) v = (float)(v / sum);   // unity gain at DC
    return h;
}

static int16_t clamp16(double v) {
    if (v > 32767.0) return 32767;
    if (v < -32768.0) return -32768;
    return (int16_t)std::lround(v);
}

std::vector<int16_t> toMono16k(const int16_t* samples, size_t frames, uint32_t rate, uint32_t channels) {
    if (!samples || frames == 0 || rate == 0 || channels == 0) return {};

    std::vector<int16_t> mono(frames);
    for (size_t i = 0; i < frames; ++i) {
        int32_t acc = 0;
        for (uint32_t c = 0; c < channels; ++c) acc += samples[i * channels + c];
        mono[i] = (int16_t)(acc / (int32_t)channels);
    }
    if (rate == TARGET_RATE) return mono;

    std::vector<int16_t> out;
    if (rate % TARGET_RATE == 0) {
        const uint32_t factor = rate / TARGET_RATE;
        const std::vector<float> h = lowPass(factor);
        const long mid = (long)h.size() / 2;
        out.reserve(frames / factor + 1);
        // Only every factor-th output of the filter is kept, so only those are
        // computed. The edges see zeros beyond the clip.
        for (size_t i = 0; i < frames; i += factor) {
            double acc = 0;
            for (long k = 0; k < (long)h.size(); ++k) {
                long j = (long)i + k - mid;
                if (j >= 0 && j < (long)frames) acc += h[k] * mono[j];
            }
            out.push_back(clamp16(acc));
        }
        return out;
    }

    // Unusual rate: linear interpolation (no anti-aliasing, still intelligible).
    size_t dstFrames = (size_t)((uint64_t)frames * TARGET_RATE / rate);
    out.reserve(dstFrames);
    for (size_t i = 0; i < dstFrames; ++i) {
        double pos = (double)i * rate / TARGET_RATE;
        size_t i0 = (size_t)pos;
        double frac = pos - (double)i0;
        int16_t s0 = mono[i0];
        int16_t s1 = (i0 + 1 < frames) ? mono[i0 + 1] : s0;
        out.push_back(clamp16(s0 + (s1 - s0) * frac));
    }
    return out;
}

static void le16(std::vector<uint8_t>& v, uint16_t x) { v.push_back(x & 0xFF); v.push_back(x >> 8); }
static void le32(std::vector<uint8_t>& v, uint32_t x) { for (int i = 0; i < 4; ++i) v.push_back((x >> (8 * i)) & 0xFF); }

std::vector<uint8_t> monoWav(const std::vector<int16_t>& mono, uint32_t rate) {
    const uint32_t dataSize = (uint32_t)(mono.size() * 2);
    std::vector<uint8_t> wav;
    wav.reserve(44 + dataSize);
    wav.insert(wav.end(), {'R', 'I', 'F', 'F'});
    le32(wav, 36 + dataSize);
    wav.insert(wav.end(), {'W', 'A', 'V', 'E', 'f', 'm', 't', ' '});
    le32(wav, 16);
    le16(wav, 1);             // PCM
    le16(wav, 1);             // mono
    le32(wav, rate);
    le32(wav, rate * 2);      // byte rate
    le16(wav, 2);             // block align
    le16(wav, 16);            // bits per sample
    wav.insert(wav.end(), {'d', 'a', 't', 'a'});
    le32(wav, dataSize);
    for (int16_t s : mono) le16(wav, (uint16_t)s);
    return wav;
}

int peakAmplitude(const std::vector<int16_t>& mono) {
    int peak = 0;
    for (int16_t s : mono) {
        int a = s < 0 ? -(int)s : (int)s;
        if (a > peak) peak = a;
    }
    return peak;
}

std::string sttLanguage(const std::string& code) {
    if (code.size() > 2 && code[2] == '-') return code.substr(0, 2);
    return code;
}

// Folds a transcription for comparison: ASCII lowercase, letters and digits only.
static std::string fold(const std::string& s) {
    std::string out;
    for (unsigned char c : s) {
        if (c >= 'A' && c <= 'Z') out += (char)(c - 'A' + 'a');
        else if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c >= 0x80) out += (char)c;
    }
    return out;
}

std::string transcriptionText(const std::string& json) {
    cJSON* root = cJSON_ParseWithLength(json.data(), json.size());
    const cJSON* t = cJSON_GetObjectItemCaseSensitive(root, "text");
    std::string text = cJSON_IsString(t) && t->valuestring ? t->valuestring : "";
    cJSON_Delete(root);

    size_t a = text.find_first_not_of(" \t\r\n");
    size_t b = text.find_last_not_of(" \t\r\n");
    text = a == std::string::npos ? std::string() : text.substr(a, b - a + 1);

    // Whole-text matches only: these are the credits Whisper's training
    // subtitles taught it to "hear" in noise, never something to answer.
    static const char* const HALLUCINATIONS[] = {
        "sous-titrage st' 501", "sous-titrage st 501", "sous-titres réalisés par la communauté d'amara.org",
        "sous-titrage société radio-canada", "thanks for watching", "thank you for watching",
        "subtitles by the amara.org community", "ご視聴ありがとうございました",
        "untertitel der amara.org-community", "untertitel im auftrag des zdf, 2017",
        "subtítulos realizados por la comunidad de amara.org", "amara.org",
    };
    const std::string f = fold(text);
    for (const char* h : HALLUCINATIONS)
        if (f == fold(h)) return {};
    return text;
}
