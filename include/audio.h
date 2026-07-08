#pragma once
#include <cstdint>
#include <string>
#include <vector>

// ============================================================================
//  AUDIO CAPTURE — microphone input via libnx audin service.
//
//  The Nintendo Switch has no built-in microphone; audio input comes from a
//  USB headset (audio class).  All functions degrade gracefully when no device
//  is available: audioHasDevice() returns false, and capture functions are
//  no-ops that return empty buffers.
// ============================================================================

// Initialize the audin service.  Call once at startup.
// Returns true if the service was initialised (does NOT imply a device is
// present — call audioHasDevice() for that).
bool audioInit();

// Shut down the audin service.  Safe to call even if audioInit() failed.
void audioExit();

// Returns true when at least one audio-input device (USB mic) is connected.
bool audioHasDevice();

// Begin recording PCM data from the microphone.  Non-blocking: audio is
// accumulated in an internal ring buffer on a dedicated thread.
// Does nothing if a capture is already in progress or no device is available.
void audioStartCapture();

// Stop an ongoing capture and return the recorded audio as a complete WAV file
// (RIFF header + 16-bit PCM, 16 kHz, mono).  Returns an empty vector if
// nothing was recorded or if no capture was in progress.
std::vector<uint8_t> audioStopCapture();

// Returns true while a capture is in progress.
bool audioIsCapturing();
