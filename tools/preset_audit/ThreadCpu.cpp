#include "ThreadCpu.h"

#if defined(_WIN32)
    #define WIN32_LEAN_AND_MEAN
    #define NOMINMAX
    #include <windows.h>
#else
    #include <time.h>
#endif

namespace augur::tools
{
#if defined(_WIN32)
namespace
{
double seconds (const FILETIME& kernel, const FILETIME& user)
{
    const auto ticks = [] (const FILETIME& f) { return (static_cast<unsigned long long> (f.dwHighDateTime) << 32) | f.dwLowDateTime; };
    return static_cast<double> (ticks (kernel) + ticks (user)) * 1.0e-7; // 100 ns units
}
} // namespace

double threadCpuSeconds()
{
    FILETIME created, exited, kernel, user;
    return GetThreadTimes (GetCurrentThread(), &created, &exited, &kernel, &user) ? seconds (kernel, user) : 0.0;
}

double processCpuSeconds()
{
    FILETIME created, exited, kernel, user;
    return GetProcessTimes (GetCurrentProcess(), &created, &exited, &kernel, &user) ? seconds (kernel, user) : 0.0;
}
#else
namespace
{
double clockSeconds (clockid_t id)
{
    timespec t {};
    return clock_gettime (id, &t) == 0 ? static_cast<double> (t.tv_sec) + static_cast<double> (t.tv_nsec) * 1.0e-9 : 0.0;
}
} // namespace

double threadCpuSeconds() { return clockSeconds (CLOCK_THREAD_CPUTIME_ID); }
double processCpuSeconds() { return clockSeconds (CLOCK_PROCESS_CPUTIME_ID); }
#endif
} // namespace augur::tools
