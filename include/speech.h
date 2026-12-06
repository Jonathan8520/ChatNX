#pragma once
#include <cstdint>
#include <string>
#include <vector>

// ============================================================================
//  SPEECH — preparing a recording for transcription, and reading the answer.
//
//  Pure (no libnx, no curl, no files), so tests/ checks it on the host:
//  audio.cpp captures, stt.cpp sends, this decides what is sent and read.
// ============================================================================

// Interleaved 16-bit PCM at `rate` Hz with `channels` channels -> mono 16 kHz,
// what Whisper works at. Channels are averaged. When `rate` is a multiple of
// 16 kHz (the Switch captures at 48 kHz, fixed) the signal is low-passed below
// 8 kHz and decimated, so nothing above the new Nyquist folds back into the
// speech band; any other rate falls back to linear interpolation. A 15 s
// clip goes from ~2.9 MB to ~480 KB.
std::vector<int16_t> toMono16k(const int16_t* samples, size_t frames, uint32_t rate, uint32_t channels);

// A complete WAV file (RIFF header + 16-bit PCM, mono) around `mono`.
std::vector<uint8_t> monoWav(const std::vector<int16_t>& mono, uint32_t rate);

// Largest absolute sample: a near-silent capture (no microphone plugged in,
// only digital noise) is not worth sending.
int peakAmplitude(const std::vector<int16_t>& mono);

// The language hint Whisper takes: ISO 639-1, so "zh-CN"/"zh-TW" -> "zh".
std::string sttLanguage(const std::string& code);

// The transcription in an OpenAI-style answer ({"text":" ..."}), trimmed (it
// always starts with a space). Empty when there is none, and for the
// subtitle credits Whisper invents on noise or silence ("Sous-titrage ST'
// 501", "Thanks for watching!"...): sent as a chat message, those would be
// answered as if the user had said them.
std::string transcriptionText(const std::string& json);
