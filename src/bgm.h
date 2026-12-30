// Background music player for the EVA countdown panel.
// Uses the Windows MCI string interface (winmm) to play an MP3 (or other
// MCI-supported audio file, e.g. WAV) once per Show(), looping until Stop().
#pragma once
#include <windows.h>

inline constexpr size_t kBgmPathMax = 1024; // max file path length, incl. terminator

class BgmPlayer {
public:
    BgmPlayer();
    ~BgmPlayer();
    BgmPlayer(const BgmPlayer&) = delete;
    BgmPlayer& operator=(const BgmPlayer&) = delete;

    void SetPath(const wchar_t* path); // stored only; does not start playback
    void SetLoop(bool loop) { loop_ = loop; } // replay from start when track ends (default on)
    bool Play(); // (re)start playback of the stored path; false if empty or failed
    void Stop(); // stop playback and release the MCI device
    void Poll(); // called periodically while playing; loops when loop_ is on, else ends
    bool IsActive() const { return playing_; } // playback currently active (not yet ended/stopped)

    // Checks whether the given file exists and can actually be opened and
    // played by MCI (uses a temporary device, leaves nothing playing).
    static bool TestPlayable(const wchar_t* path);

private:
    bool Open();
    bool OpenPath(const wchar_t* path, bool isMp3);
    bool MakeTaglessCopy();
    void Close();

    wchar_t alias_[48] = {}; // unique MCI alias per player instance
    wchar_t path_[kBgmPathMax] = {};
    wchar_t tempPath_[kBgmPathMax] = {}; // tagless copy for MCI fallback, deleted on Close
    bool open_ = false;    // MCI device opened under our alias
    bool playing_ = false; // playback active (looping until Stop, or until track ends)
    bool loop_ = true;     // restart from beginning when the track finishes
};
