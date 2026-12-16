/* Stack-protector runtime (__stack_chk_guard, __stack_chk_fail) for Windows 95.
 *
 * Replaces ssp.o in the sysroot's libssp.a. GCC's own version imports CryptAcquireContextA,
 * CryptGenRandom and CryptReleaseContext from advapi32.dll, which the original Windows 95 does
 * not export, so the loader refused to start any program built with -fstack-protector. Here
 * CryptoAPI is looked up at run time and used where it exists (OSR2 and later).
 *
 * Without it the canary is mixed from timers, ids and addresses: enough to catch accidental
 * overflows, not to withstand someone who is trying to guess it.
 *
 * __chk_fail (for -D_FORTIFY_SOURCE) and __stack_chk_fail_local were also in ssp.o. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <wincrypt.h>

void *__stack_chk_guard;

typedef BOOL (WINAPI *acquire_fn)(HCRYPTPROV *, LPCSTR, LPCSTR, DWORD, DWORD);
typedef BOOL (WINAPI *random_fn)(HCRYPTPROV, DWORD, BYTE *);
typedef BOOL (WINAPI *release_fn)(HCRYPTPROV, DWORD);

static DWORD crypto_random(void)
{
    HMODULE advapi = LoadLibraryA("advapi32.dll");
    acquire_fn acquire;
    random_fn generate;
    release_fn release;
    HCRYPTPROV provider = 0;
    DWORD value = 0;

    if (advapi == NULL)
        return 0;
    acquire = (acquire_fn)(void *)GetProcAddress(advapi, "CryptAcquireContextA");
    generate = (random_fn)(void *)GetProcAddress(advapi, "CryptGenRandom");
    release = (release_fn)(void *)GetProcAddress(advapi, "CryptReleaseContext");
    if (acquire != NULL && generate != NULL && release != NULL
        && acquire(&provider, NULL, NULL, PROV_RSA_FULL, CRYPT_VERIFYCONTEXT)) {
        if (!generate(provider, sizeof value, (BYTE *)&value))
            value = 0;
        release(provider, 0);
    }
    FreeLibrary(advapi);
    return value;
}

/* Runs before main; it must not itself be protected, as it changes the canary. */
__attribute__((constructor, no_stack_protector)) static void guard_setup(void)
{
    LARGE_INTEGER counter;
    DWORD value;

    if (__stack_chk_guard != NULL)
        return;
    value = crypto_random();
    if (value == 0) {
        counter.QuadPart = 0;
        QueryPerformanceCounter(&counter);
        value = GetTickCount() ^ counter.LowPart ^ (GetCurrentProcessId() << 16)
                ^ GetCurrentThreadId() ^ (DWORD)(ULONG_PTR)&counter;
    }
    /* A zero low byte stops string functions from copying past the canary. */
    __stack_chk_guard = (void *)(ULONG_PTR)(value & ~0xFFUL);
}

__attribute__((noreturn, no_stack_protector)) static void fail(const char *message)
{
    DWORD written;
    HANDLE err = GetStdHandle(STD_ERROR_HANDLE);

    if (err != NULL && err != INVALID_HANDLE_VALUE)
        WriteFile(err, message, (DWORD)lstrlenA(message), &written, NULL);
    /* The stack is not to be trusted: end the process without running anything else. */
    TerminateProcess(GetCurrentProcess(), 3);
    for (;;)
        Sleep(INFINITE);
}

__attribute__((noreturn)) void __chk_fail(void) { fail("*** buffer overflow detected ***\r\n"); }
__attribute__((noreturn)) void __stack_chk_fail(void) { fail("*** stack smashing detected ***\r\n"); }
__attribute__((noreturn)) void __stack_chk_fail_local(void) { __stack_chk_fail(); }
