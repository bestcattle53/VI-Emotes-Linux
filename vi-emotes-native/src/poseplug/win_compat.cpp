// Linux implementation of the Win32/SEH shims used by the pose plugin.
#include "win_compat.hpp"

#if !defined(_WIN32)

#include <ctime>
#include <cerrno>

thread_local ViseGuard* g_vise_guard_tls = nullptr;

ViseGuard::~ViseGuard()
{
    if (g_vise_guard_tls == this)
        g_vise_guard_tls = prev;
}

namespace {

struct sigaction g_old_segv{};
struct sigaction g_old_bus{};
struct sigaction g_old_ill{};
struct sigaction g_old_fpe{};
std::atomic<bool> g_handlers_installed{false};

void chain_fault(int sig, siginfo_t* info, void* uctx, const struct sigaction& old)
{
    if ((old.sa_flags & SA_SIGINFO) != 0 && old.sa_sigaction != nullptr) {
        old.sa_sigaction(sig, info, uctx);
        return;
    }
    if (old.sa_handler == SIG_IGN)
        return;
    if (old.sa_handler != SIG_DFL && old.sa_handler != nullptr) {
        old.sa_handler(sig);
        return;
    }
    // Restore the default action and let the signal happen again.
    struct sigaction dfl {};
    dfl.sa_handler = SIG_DFL;
    sigemptyset(&dfl.sa_mask);
    sigaction(sig, &dfl, nullptr);
    raise(sig);
}

void fault_handler(int sig, siginfo_t* info, void* uctx)
{
    ViseGuard* g = g_vise_guard_tls;
    if (g != nullptr) {
        g_vise_guard_tls = g->prev;
        siglongjmp(g->jb, sig != 0 ? sig : 1);
    }
    if (sig == SIGSEGV)
        chain_fault(sig, info, uctx, g_old_segv);
    else if (sig == SIGBUS)
        chain_fault(sig, info, uctx, g_old_bus);
    else if (sig == SIGILL)
        chain_fault(sig, info, uctx, g_old_ill);
    else if (sig == SIGFPE)
        chain_fault(sig, info, uctx, g_old_fpe);
}

void install_fault_handlers()
{
    if (g_handlers_installed.exchange(true))
        return;
    struct sigaction sa {};
    sa.sa_sigaction = &fault_handler;
    sa.sa_flags = SA_SIGINFO | SA_NODEFER;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGSEGV, &sa, &g_old_segv);
    sigaction(SIGBUS, &sa, &g_old_bus);
    sigaction(SIGILL, &sa, &g_old_ill);
    sigaction(SIGFPE, &sa, &g_old_fpe);
}

struct ThreadHandle {
    pthread_t thread{};
    DWORD (WINAPI* fn)(LPVOID) = nullptr;
    void* param = nullptr;
    bool joined = false;
    bool started = false;
};

void* thread_trampoline(void* raw)
{
    auto* h = static_cast<ThreadHandle*>(raw);
    if (h->fn)
        (void)h->fn(h->param);
    return nullptr;
}

} // namespace

FILE* wfopen_utf8(const wchar_t* path, const wchar_t* mode)
{
    if (!path || !mode)
        return nullptr;
    std::string p;
    for (const wchar_t* it = path; *it; ++it) {
        wchar_t c = *it;
        if (c == L'\\')
            c = L'/';
        if (c < 128)
            p.push_back(static_cast<char>(c));
        else
            p.push_back('?');
    }
    std::string m;
    for (const wchar_t* it = mode; *it; ++it)
        m.push_back(static_cast<char>(*it));
    return std::fopen(p.c_str(), m.c_str());
}

HANDLE CreateThread(void*, size_t, DWORD (WINAPI* fn)(LPVOID), void* param, DWORD, DWORD* tid)
{
    install_fault_handlers();
    auto* h = new ThreadHandle();
    h->fn = fn;
    h->param = param;
    if (pthread_create(&h->thread, nullptr, &thread_trampoline, h) != 0) {
        delete h;
        return nullptr;
    }
    h->started = true;
    if (tid)
        *tid = static_cast<DWORD>(reinterpret_cast<uintptr_t>(h->thread));
    return h;
}

DWORD WaitForSingleObject(HANDLE handle, DWORD ms)
{
    auto* h = static_cast<ThreadHandle*>(handle);
    if (!h || !h->started)
        return 0u;
    if (ms == INFINITE) {
        if (!h->joined) {
            pthread_join(h->thread, nullptr);
            h->joined = true;
        }
        return 0u;
    }
    struct timespec ts {};
    clock_gettime(CLOCK_REALTIME, &ts);
    const auto add_ns = static_cast<long>(ms) * 1000000L;
    ts.tv_sec += add_ns / 1000000000L;
    ts.tv_nsec += add_ns % 1000000000L;
    if (ts.tv_nsec >= 1000000000L) {
        ts.tv_sec += 1;
        ts.tv_nsec -= 1000000000L;
    }
    if (pthread_timedjoin_np(h->thread, nullptr, &ts) == 0) {
        h->joined = true;
        return 0u;
    }
    return 258u; // WAIT_TIMEOUT
}

BOOL CloseHandle(HANDLE handle)
{
    auto* h = static_cast<ThreadHandle*>(handle);
    if (!h)
        return 0;
    if (h->started && !h->joined) {
        // A thread that did not stop is left detached; it must not be killed.
        pthread_detach(h->thread);
    }
    delete h;
    return 1;
}

void Sleep(DWORD ms)
{
    usleep(static_cast<useconds_t>(ms) * 1000u);
}

DWORD GetCurrentProcessId()
{
    return static_cast<DWORD>(getpid());
}

// Install the fault handlers before main plugin initialisation runs.
namespace {
struct ViseGuardInit {
    ViseGuardInit() { install_fault_handlers(); }
} g_vise_guard_init;
} // namespace

#endif // !_WIN32
