#ifndef JOS_WINRT_H
#define JOS_WINRT_H

// A read-only table at this address in the trusted, embedded runtime
// contains user virtual addresses. Keep names and slot indices in sync.
#define WINRT_BASE    0x02800000ULL
#define WINRT_EXPORTS (WINRT_BASE + 0x1000)
#define WINRT_LIMIT   (WINRT_BASE + 0x10000)
#define WINRT_API(X) \
    X(GetStdHandle) X(WriteFile) X(ReadFile) X(GetCurrentProcessId) \
    X(ExitProcess) X(Sleep) X(GetTickCount64) X(GetLastError) X(SetLastError) X(GetCommandLineA)

#endif
