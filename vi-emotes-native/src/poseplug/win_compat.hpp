// Linux compatibility layer for the Windows VI Emotes pose plugin.
// Provides the small part of the Win32 API, SEH and calling convention that
// plugin.cpp uses, so the pose engine source stays close to upstream.
#pragma once

#if defined(_WIN32)
#  define VISE_GAME_CALL
#else

#include <pthread.h>
#include <csetjmp>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unistd.h>

#include <pulse/simple.h>
#include <pulse/error.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <thread>

typedef uint32_t DWORD;
typedef uint16_t WORD;
typedef unsigned int UINT;
typedef int BOOL;
typedef int32_t LONG;
typedef int64_t LONG64;
typedef void* HANDLE;
typedef void* HMODULE;
typedef void* HINSTANCE;
typedef void* LPVOID;
typedef void* HWND;
typedef void* HHOOK;
typedef uintptr_t WPARAM;
typedef intptr_t LPARAM;
typedef intptr_t LRESULT;
typedef uint32_t* PDWORD;

#define WINAPI
#define CALLBACK
#define TRUE 1
#define FALSE 0
#define MAX_PATH 260
#define WHEEL_DELTA 120
#define INFINITE 0xFFFFFFFFu
#define EXCEPTION_EXECUTE_HANDLER 1
#define WAVE_FORMAT_PCM 1
#define WAVE_FORMAT_IEEE_FLOAT 3
#define XAUDIO2_END_OF_STREAM 0
#define XAUDIO2_LOOP_INFINITE 255

// ms_abi is the Windows x64 calling convention used by the game functions and
// by the detours that the game calls in place of them.
#define VISE_GAME_CALL __attribute__((ms_abi))

struct WAVEFORMATEX {
    WORD wFormatTag;
    WORD nChannels;
    DWORD nSamplesPerSec;
    DWORD nAvgBytesPerSec;
    WORD nBlockAlign;
    WORD wBitsPerSample;
    WORD cbSize;
};

// ---- SEH replacement --------------------------------------------------------
// __try { ... } __except (EXCEPTION_EXECUTE_HANDLER) { ... } becomes a signal
// guarded block: a fault inside the block jumps to the handler.
struct ViseGuard {
    sigjmp_buf jb;
    ViseGuard* prev = nullptr;
    ~ViseGuard();
};

extern thread_local ViseGuard* g_vise_guard_tls;
inline void vise_guard_arm(ViseGuard* g)
{
    g->prev = g_vise_guard_tls;
    g_vise_guard_tls = g;
}

// SEH replacement: __try { ... } __except (EXCEPTION_EXECUTE_HANDLER) { ... }
// in the upstream source was renamed to VISE_SEH_TRY / VISE_SEH_EXCEPT.
#define VISE_SEH_TRY if (ViseGuard _vg; (vise_guard_arm(&_vg), sigsetjmp(_vg.jb, 1) == 0))
#define VISE_SEH_EXCEPT else

// ---- Win32 helpers ----------------------------------------------------------

FILE* wfopen_utf8(const wchar_t* path, const wchar_t* mode);
HANDLE CreateThread(void* attr, size_t stack, DWORD (WINAPI* fn)(LPVOID), void* param, DWORD flags, DWORD* tid);
DWORD WaitForSingleObject(HANDLE handle, DWORD ms);
BOOL CloseHandle(HANDLE handle);
void Sleep(DWORD ms);
DWORD GetCurrentProcessId();
#define PostThreadMessageW(a, b, c, d) (0)

#endif // _WIN32
