#include "bgm.h"

#include <mmsystem.h>

#include <cwchar>
#include <string.h>

namespace {

void Mci(const wchar_t* cmd)
{
    mciSendStringW(cmd, nullptr, 0, nullptr);
}

} // namespace

BgmPlayer::BgmPlayer()
{
    // Unique alias so several players (EVA panel + settings preview) can
    // coexist without colliding in MCI's alias namespace.
    static LONG counter = 0;
    const LONG n = InterlockedIncrement(&counter);
    swprintf(alias_, 48, L"ttsg_bgm_%lx_%ld", (unsigned long)GetCurrentProcessId(), n);
}

BgmPlayer::~BgmPlayer()
{
    Stop();
}

void BgmPlayer::SetPath(const wchar_t* path)
{
    if (!path)
        path = L"";
    wcsncpy(path_, path, kBgmPathMax);
    path_[kBgmPathMax - 1] = L'\0';
}

bool BgmPlayer::OpenPath(const wchar_t* path, bool isMp3)
{
    wchar_t cmd[kBgmPathMax + 128];
    if (isMp3) {
        swprintf(cmd, kBgmPathMax + 128,
                 L"open \"%ls\" type mpegvideo alias %ls shareable", path, alias_);
        if (mciSendStringW(cmd, nullptr, 0, nullptr) == 0) {
            open_ = true;
            return true;
        }
    }
    // Note: "shareable" is only valid with an explicit device type; the
    // auto-open form (extension-based) rejects it with MCIERR_UNSUPPORTED_FUNCTION.
    swprintf(cmd, kBgmPathMax + 128, L"open \"%ls\" alias %ls", path, alias_);
    if (mciSendStringW(cmd, nullptr, 0, nullptr) == 0) {
        open_ = true;
        return true;
    }
    return false;
}

// Some MP3 files (e.g. with a large ID3v2.4 tag) make MCI's mpegvideo device
// fail with MCIERR_INTERNAL, while the same audio without the leading ID3v2
// tag(s) plays fine. Copy the audio payload to a temporary file for a retry.
bool BgmPlayer::MakeTaglessCopy()
{
    HANDLE in = CreateFileW(path_, GENERIC_READ,
                            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                            OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (in == INVALID_HANDLE_VALUE)
        return false;
    LARGE_INTEGER fileSize{};
    if (!GetFileSizeEx(in, &fileSize)) {
        CloseHandle(in);
        return false;
    }
    ULONGLONG offset = 0;
    for (;;) {
        unsigned char hdr[10];
        LARGE_INTEGER pos{};
        pos.QuadPart = (LONGLONG)offset;
        DWORD read = 0;
        if (!SetFilePointerEx(in, pos, nullptr, FILE_BEGIN) ||
            !ReadFile(in, hdr, sizeof(hdr), &read, nullptr) || read < sizeof(hdr) ||
            hdr[0] != 'I' || hdr[1] != 'D' || hdr[2] != '3' || hdr[3] < 2 || hdr[3] > 4 ||
            ((hdr[6] | hdr[7] | hdr[8] | hdr[9]) & 0x80))
            break;
        const ULONGLONG tagSize = ((ULONGLONG)(hdr[6] & 0x7F) << 21) |
                                  ((ULONGLONG)(hdr[7] & 0x7F) << 14) |
                                  ((ULONGLONG)(hdr[8] & 0x7F) << 7) | (hdr[9] & 0x7F);
        ULONGLONG next = offset + 10 + tagSize;
        if (hdr[3] == 4 && (hdr[5] & 0x10))
            next += 10; // ID3v2.4 footer present
        if (next >= (ULONGLONG)fileSize.QuadPart)
            break;
        offset = next;
    }
    if (offset == 0) {
        CloseHandle(in);
        return false;
    }

    wchar_t tempDir[MAX_PATH];
    const DWORD dirLen = GetTempPathW(MAX_PATH, tempDir);
    if (dirLen == 0 || dirLen >= MAX_PATH) {
        CloseHandle(in);
        return false;
    }
    if (GetTempFileNameW(tempDir, L"ttsg", 0, tempPath_) == 0) {
        tempPath_[0] = L'\0';
        CloseHandle(in);
        return false;
    }
    HANDLE out = CreateFileW(tempPath_, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                             FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (out == INVALID_HANDLE_VALUE) {
        DeleteFileW(tempPath_);
        tempPath_[0] = L'\0';
        CloseHandle(in);
        return false;
    }
    LARGE_INTEGER audioPos{};
    audioPos.QuadPart = (LONGLONG)offset;
    SetFilePointerEx(in, audioPos, nullptr, FILE_BEGIN);
    bool ok = true;
    char buf[32768];
    for (;;) {
        DWORD got = 0;
        if (!ReadFile(in, buf, sizeof(buf), &got, nullptr)) {
            ok = false;
            break;
        }
        if (got == 0)
            break;
        DWORD written = 0;
        if (!WriteFile(out, buf, got, &written, nullptr) || written != got) {
            ok = false;
            break;
        }
    }
    CloseHandle(out);
    CloseHandle(in);
    if (!ok) {
        DeleteFileW(tempPath_);
        tempPath_[0] = L'\0';
        return false;
    }
    return true;
}

bool BgmPlayer::Open()
{
    // MP3 goes through the MPEG video device; for other extensions let MCI
    // pick the device from the file extension (e.g. WAV -> waveaudio).
    const wchar_t* ext = wcsrchr(path_, L'.');
    const bool isMp3 = ext && _wcsicmp(ext, L".mp3") == 0;
    if (OpenPath(path_, isMp3))
        return true;
    if (isMp3 && MakeTaglessCopy()) {
        if (OpenPath(tempPath_, true))
            return true;
        DeleteFileW(tempPath_);
        tempPath_[0] = L'\0';
    }
    return false;
}

void BgmPlayer::Close()
{
    wchar_t cmd[96];
    swprintf(cmd, 96, L"close %ls", alias_);
    Mci(cmd);
    open_ = false;
    if (tempPath_[0] != L'\0') {
        DeleteFileW(tempPath_);
        tempPath_[0] = L'\0';
    }
}

bool BgmPlayer::Play()
{
    Stop();
    if (path_[0] == L'\0')
        return false;
    if (!Open())
        return false;
    playing_ = true;
    wchar_t cmd[96];
    swprintf(cmd, 96, L"play %ls from 0", alias_);
    if (mciSendStringW(cmd, nullptr, 0, nullptr) != 0) {
        // Unplayable file: release the device instead of retrying every tick.
        Close();
        playing_ = false;
        return false;
    }
    return true;
}

void BgmPlayer::Stop()
{
    if (open_) {
        wchar_t cmd[96];
        swprintf(cmd, 96, L"stop %ls", alias_);
        Mci(cmd);
        Close();
    }
    playing_ = false;
}

void BgmPlayer::Poll()
{
    if (!open_ || !playing_)
        return;
    wchar_t mode[32] = {};
    wchar_t cmd[96];
    swprintf(cmd, 96, L"status %ls mode", alias_);
    if (mciSendStringW(cmd, mode, 32, nullptr) != 0)
        return;
    if (_wcsicmp(mode, L"stopped") == 0) {
        if (loop_) {
            // Track finished: loop back to the beginning until the panel closes.
            swprintf(cmd, 96, L"play %ls from 0", alias_);
            Mci(cmd);
        } else {
            // Single-shot playback: release the device and report idle.
            playing_ = false;
            Close();
        }
    }
}

bool BgmPlayer::TestPlayable(const wchar_t* path)
{
    if (!path || path[0] == L'\0')
        return false;
    const DWORD attrs = GetFileAttributesW(path);
    if (attrs == INVALID_FILE_ATTRIBUTES || (attrs & FILE_ATTRIBUTE_DIRECTORY))
        return false;
    BgmPlayer probe;
    probe.SetPath(path);
    const bool ok = probe.Play();
    probe.Stop();
    return ok;
}
