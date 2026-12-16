/* Toolchain test for Windows 95 on a P5 Pentium.
 *
 * Exercises the parts of the compiler runtime where a toolchain built for i686 would execute
 * instructions that a P5 does not have: libgcc's arithmetic helpers, libatomic, libquadmath,
 * libssp, the mingw-w64 math and floating-point environment functions, and emulated TLS.
 * Every check compares against a known value, so it also catches wrong code, not only faults.
 *
 * DirectX is deliberately not used here; see ../directx-test.
 *
 * Operands are read through volatile objects so the compiler cannot fold the work away.
 * CRTDLL's printf has no %lld, so no 64-bit value is printed.
 *
 * Exit status: 0 if every check passed. A P5 fault appears as a Windows "illegal operation"
 * box; the last section name printed says where it happened. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <complex.h>
#include <fenv.h>
#include <float.h>
#include <math.h>
#include <quadmath.h>
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_pass, g_fail;

static void section(const char *name)
{
    printf("%s\n", name);
    fflush(stdout); /* so that the section is visible if the next instruction faults */
}

static void check(int ok, const char *what, int line)
{
    if (ok) {
        g_pass++;
    } else {
        g_fail++;
        printf("  FAIL line %d: %s\n", line, what);
        fflush(stdout);
    }
}
#define CHECK(cond) check((cond) != 0, #cond, __LINE__)

static int close_to(double got, double want)
{
    double scale = fabs(want) > 1.0 ? fabs(want) : 1.0;
    return fabs(got - want) <= 1e-12 * scale;
}

/* float -> unsigned and 64-bit integers: libgcc __fix* helpers */
static void test_float_to_int(void)
{
    volatile float f = 3000000000.0f, fn = -7.9f, fbig = 1099511627776.0f; /* 2^40 */
    volatile double d = 4294967295.0, dn = -123456789012.75, dbig = 18446744073709549568.0;
    volatile long double ld = 9223372036854775808.0L; /* 2^63 */

    section("float to integer conversions");
    CHECK((unsigned int)f == 3000000000u);
    CHECK((unsigned int)d == 4294967295u);
    CHECK((int)fn == -7);
    CHECK((long long)fn == -7LL);
    CHECK((long long)fbig == 1099511627776LL);
    CHECK((unsigned long long)fbig == 1099511627776ULL);
    CHECK((long long)dn == -123456789012LL);
    CHECK((unsigned long long)dbig == 0xFFFFFFFFFFFFF800ULL);
    CHECK((unsigned long long)ld == 0x8000000000000000ULL);
}

static void test_int_to_float(void)
{
    volatile unsigned int u = 4294967295u;
    volatile long long s = -123456789012LL;
    volatile unsigned long long ull = 0xFFFFFFFFFFFFF800ULL;

    section("integer to float conversions");
    CHECK((double)u == 4294967295.0);
    CHECK((double)s == -123456789012.0);
    CHECK((float)s < -1.2345e11f && (float)s > -1.2346e11f);
    CHECK((double)ull == 18446744073709549568.0);
    CHECK((long double)ull == 18446744073709549568.0L);
}

/* 64-bit multiply, divide and shift: __divdi3, __udivdi3, __moddi3, ... */
static void test_int64(void)
{
    volatile long long a = -1234567890123456789LL, b = 987654321LL;
    volatile unsigned long long u = 0xFEDCBA9876543210ULL, v = 0x12345ULL;
    volatile int shift = 37;
    long long q, r;
    unsigned long long uq, ur;

    section("64-bit integer arithmetic");
    q = a / b;
    r = a % b;
    CHECK(q * b + r == a);
    CHECK(q == -1249999988LL);
    CHECK(r <= 0 && -r < b);
    uq = u / v;
    ur = u % v;
    CHECK(uq * v + ur == u);
    CHECK(ur < v);
    CHECK((u >> shift) == 0x7F6E5D4ULL);
    CHECK((v << shift) == (0x12345ULL * 0x2000000000ULL));
    CHECK((a >> 60) == -2LL);
}

static void test_bits(void)
{
    volatile unsigned int x = 0x00F0F001u;
    volatile unsigned long long y = 0x8000000100000000ULL;

    section("bit operations");
    CHECK(__builtin_popcount(x) == 9);
    CHECK(__builtin_popcountll(y) == 2);
    CHECK(__builtin_parity(x) == 1);
    CHECK(__builtin_parityll(y) == 0);
    CHECK(__builtin_clz(x) == 8);
    CHECK(__builtin_clzll(y) == 0);
    CHECK(__builtin_ctzll(y) == 32);
    CHECK(__builtin_ffsll((long long)y) == 33);
    CHECK(__builtin_bswap32(x) == 0x01F0F000u);
    CHECK(__builtin_bswap64(y) == 0x0000000001000080ULL);
}

/* complex multiply and divide: __mulsc3, __divdc3, ..., which compare for NaN and infinity */
static void test_complex(void)
{
    volatile double one = 1.0, two = 2.0, three = 3.0, four = 4.0, zero = 0.0;
    double complex a = one + two * I, b = three + four * I;
    double complex p = a * b, q = p / b, inf;
    float complex fa = (float)one + (float)two * I, fq = (fa * fa) / fa;
    long double complex la = one + two * I, lq = (la * la) / la;

    section("complex arithmetic");
    CHECK(creal(p) == -5.0 && cimag(p) == 10.0);
    CHECK(close_to(creal(q), 1.0) && close_to(cimag(q), 2.0));
    CHECK(close_to(crealf(fq), 1.0) && close_to(cimagf(fq), 2.0));
    CHECK(close_to((double)creall(lq), 1.0) && close_to((double)cimagl(lq), 2.0));
    inf = a / (zero + zero * I);
    CHECK(isinf(creal(inf)) || isinf(cimag(inf)));
    CHECK(close_to(cabs(b), 5.0));
}

static void test_powi(void)
{
    volatile float f = 1.5f;
    volatile double d = 2.0;
    volatile long double l = 3.0L;
    volatile int n = 10, m = -3;

    section("integer powers");
    CHECK(__builtin_powif(f, n) == 57.6650390625f);
    CHECK(__builtin_powi(d, n) == 1024.0);
    CHECK(__builtin_powi(d, m) == 0.125);
    CHECK(__builtin_powil(l, n) == 59049.0L);
}

/* ordered and unordered comparisons, which i686 code does with FCOMI / FUCOMI */
static void test_compare(void)
{
    volatile double a = 1.0, b = 2.0, zero = 0.0;
    double nan_value = zero / zero, inf = a / zero;

    section("floating-point comparisons");
    CHECK(a < b && b > a && a != b);
    CHECK(!(nan_value == nan_value));
    CHECK(!(nan_value < a) && !(nan_value > a) && !(nan_value >= a) && !(nan_value <= a));
    CHECK(isnan(nan_value) && isinf(inf) && !isfinite(inf) && isfinite(a));
    CHECK(isunordered(nan_value, a) && !isunordered(a, b));
    CHECK(isless(a, b) && !isgreater(a, b));
    CHECK(fmax(a, b) == 2.0 && fmin(a, b) == 1.0);
    CHECK(fmax(nan_value, a) == 1.0);
    CHECK(signbit(-zero) && !signbit(zero));
}

static void test_math(void)
{
    volatile double half = 0.5, one = 1.0, two = 2.0, x = 10.0, neg = -2.5;
    const double pi = 3.14159265358979323846;
    int e;
    double ip, fr;

    section("math library");
    CHECK(close_to(sqrt(two), 1.41421356237309505));
    CHECK(close_to(pow(two, half), 1.41421356237309505));
    CHECK(close_to(pow(x, two), 100.0));
    CHECK(close_to(exp(one), 2.71828182845904524));
    CHECK(close_to(log(x), 2.30258509299404568));
    CHECK(close_to(log10(x), 1.0));
    CHECK(close_to(sin(pi / 6), 0.5));
    CHECK(close_to(cos(pi / 3), 0.5));
    CHECK(close_to(tan(pi / 4), 1.0));
    CHECK(close_to(asin(half), pi / 6));
    CHECK(close_to(acos(half), pi / 3));
    CHECK(close_to(atan(one), pi / 4));
    CHECK(close_to(atan2(one, -one), 3 * pi / 4));
    CHECK(fabs(neg) == 2.5);
    CHECK(floor(neg) == -3.0 && ceil(neg) == -2.0);
    CHECK(trunc(neg) == -2.0 && round(neg) == -3.0);
    CHECK(lround(neg) == -3L && llround(neg) == -3LL);
    CHECK(fmod(x, 3.0) == 1.0);
    CHECK(ldexp(one, 10) == 1024.0);
    fr = frexp(x, &e);
    CHECK(fr == 0.625 && e == 4);
    fr = modf(neg, &ip);
    CHECK(fr == -0.5 && ip == -2.0);
    CHECK(close_to(cbrt(27.0 * one), 3.0));
    CHECK(close_to(hypot(3.0 * one, 4.0), 5.0));
}

/* rounding modes: mingw-w64 __mingw_setfp, whose SSE path must be skipped on a P5 */
static void test_fenv(void)
{
    volatile double x = 2.5, y = -2.5, one = 1.0, three = 3.0;
    volatile double down, up;
    unsigned int old;

    section("floating-point environment");
    CHECK(fesetround(FE_UPWARD) == 0);
    CHECK(fegetround() == FE_UPWARD);
    up = one / three;
    CHECK(nearbyint(x) == 3.0);
    CHECK(fesetround(FE_DOWNWARD) == 0);
    down = one / three;
    CHECK(nearbyint(y) == -3.0);
    CHECK(fesetround(FE_TOWARDZERO) == 0);
    CHECK(nearbyint(y) == -2.0);
    CHECK(fesetround(FE_TONEAREST) == 0);
    CHECK(nearbyint(x) == 2.0);
    CHECK(down < up);
    feclearexcept(FE_ALL_EXCEPT);
    up = one / (three - three);
    CHECK(fetestexcept(FE_DIVBYZERO) != 0);
    feclearexcept(FE_ALL_EXCEPT);
    CHECK(fetestexcept(FE_DIVBYZERO) == 0);
    /* every function that reads the environment: none may execute STMXCSR on a P5 */
    {
        fenv_t env;
        fexcept_t flags;

        CHECK(feraiseexcept(FE_INVALID) == 0);
        CHECK(fegetexceptflag(&flags, FE_INVALID) == 0);
        feclearexcept(FE_ALL_EXCEPT);
        CHECK(fesetexceptflag(&flags, FE_INVALID) == 0);
        CHECK(fetestexcept(FE_INVALID) != 0);
        CHECK(fegetenv(&env) == 0);
        CHECK(feholdexcept(&env) == 0);
        CHECK(feupdateenv(&env) == 0);
        CHECK(fesetenv(FE_DFL_ENV) == 0);
        feclearexcept(FE_ALL_EXCEPT);
    }
    old = _controlfp(0, 0);
    _controlfp(_RC_CHOP, _MCW_RC);
    CHECK((_controlfp(0, 0) & _MCW_RC) == _RC_CHOP);
    _controlfp(old, _MCW_RC);
}

/* __float128: libgcc soft-float and libquadmath */
static void test_float128(void)
{
    volatile double done = 1.0, dthree = 3.0, dtwo = 2.0;
    __float128 one = done, three = dthree, two = dtwo, third, root;
    char buf[64];

    section("128-bit floating point");
    third = one / three;
    CHECK(fabsq(third * three - one) < 1e-33Q);
    root = sqrtq(two);
    CHECK(fabsq(root * root - two) < 1e-32Q);
    CHECK(root > 1.41421356237Q && root < 1.41421356238Q);
    CHECK((int)(root * 1000000) == 1414213);
    CHECK(quadmath_snprintf(buf, sizeof buf, "%.30Qf", root) > 0);
    CHECK(strcmp(buf, "1.414213562373095048801688724210") == 0);
}

struct big { unsigned int w[4]; };

static volatile long g_shared32;
static long long g_shared64;
static struct big g_big;

/* 4 bytes are inline, 8 use CMPXCHG8B, 16 go through libatomic */
static void test_atomics(void)
{
    struct big in = { { 1, 2, 3, 4 } }, out;
    long long expected = 5;

    section("atomics");
    __atomic_store_n(&g_shared32, 40, __ATOMIC_SEQ_CST);
    CHECK(__atomic_add_fetch(&g_shared32, 2, __ATOMIC_SEQ_CST) == 42);
    __atomic_store_n(&g_shared64, 5LL, __ATOMIC_SEQ_CST);
    CHECK(__atomic_compare_exchange_n(&g_shared64, &expected, 0x100000000LL, 0,
                                      __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST));
    CHECK(__atomic_load_n(&g_shared64, __ATOMIC_SEQ_CST) == 0x100000000LL);
    __atomic_store(&g_big, &in, __ATOMIC_SEQ_CST);
    __atomic_load(&g_big, &out, __ATOMIC_SEQ_CST);
    CHECK(memcmp(&in, &out, sizeof in) == 0);
}

#define THREADS 4
#define ROUNDS 5000

static __thread int t_local = 7; /* emulated TLS, in libgcc */
static volatile long g_counter;
static long long g_counter64;
static CRITICAL_SECTION g_lock;
static long g_locked_counter;

static DWORD WINAPI worker(LPVOID arg)
{
    int id = (int)(INT_PTR)arg, i;
    if (t_local != 7)
        return 1;
    t_local = id;
    for (i = 0; i < ROUNDS; i++) {
        __atomic_add_fetch(&g_counter, 1, __ATOMIC_SEQ_CST);
        __atomic_add_fetch(&g_counter64, 1, __ATOMIC_SEQ_CST);
        EnterCriticalSection(&g_lock);
        g_locked_counter++;
        LeaveCriticalSection(&g_lock);
        if (i % 500 == 0)
            Sleep(0);
    }
    return t_local == id ? 0 : 2;
}

static void test_threads(void)
{
    HANDLE h[THREADS];
    DWORD tid, code;
    int i;

    section("threads and thread-local storage");
    InitializeCriticalSection(&g_lock);
    t_local = 99;
    for (i = 0; i < THREADS; i++) {
        h[i] = CreateThread(NULL, 0, worker, (LPVOID)(INT_PTR)i, 0, &tid);
        CHECK(h[i] != NULL);
        if (h[i] == NULL)
            return;
    }
    CHECK(WaitForMultipleObjects(THREADS, h, TRUE, 60000) == WAIT_OBJECT_0);
    for (i = 0; i < THREADS; i++) {
        CHECK(GetExitCodeThread(h[i], &code) && code == 0);
        CloseHandle(h[i]);
    }
    CHECK(g_counter == THREADS * ROUNDS);
    CHECK(__atomic_load_n(&g_counter64, __ATOMIC_SEQ_CST) == THREADS * ROUNDS);
    CHECK(g_locked_counter == THREADS * ROUNDS);
    CHECK(t_local == 99);
    DeleteCriticalSection(&g_lock);
}

/* -fstack-protector: the guard is set up and checked by libssp */
static void test_stack_protector(void)
{
    char buf[32];
    volatile int n = 31;

    section("stack protector");
    memset(buf, 'x', (size_t)n);
    buf[n] = '\0';
    CHECK(strlen(buf) == 31);
}

static int compare_int(const void *a, const void *b)
{
    int x = *(const int *)a, y = *(const int *)b;
    return (x > y) - (x < y);
}

static jmp_buf g_jump;
static int g_constructed;

__attribute__((constructor)) static void construct(void)
{
    g_constructed = 1;
}

static void jump_back(void)
{
    longjmp(g_jump, 42);
}

static void test_runtime(void)
{
    int *v, i, jumped;
    char buf[64];
    char *end;

    section("C runtime");
    CHECK(g_constructed == 1);
    v = malloc(1000 * sizeof *v);
    CHECK(v != NULL);
    if (v != NULL) {
        for (i = 0; i < 1000; i++)
            v[i] = (i * 7919) % 1000;
        qsort(v, 1000, sizeof *v, compare_int);
        for (i = 0; i < 1000 && v[i] == i; i++)
            ;
        CHECK(i == 1000);
        free(v);
    }
    sprintf(buf, "%d %u %x %.6f %s", -5, 4000000000u, 0xBEEF, 2.5, "ok");
    CHECK(strcmp(buf, "-5 4000000000 beef 2.500000 ok") == 0);
    CHECK(strtod("3.25xyz", &end) == 3.25 && strcmp(end, "xyz") == 0);
    CHECK(strtol("-0x1F", NULL, 0) == -31);
    CHECK(strtoul("4294967295", NULL, 10) == 4294967295UL);
    jumped = setjmp(g_jump);
    if (jumped == 0)
        jump_back();
    CHECK(jumped == 42);
}

int main(void)
{
    DWORD version = GetVersion();

    printf("P5 toolchain test, Windows %u.%u\n",
           (unsigned)LOBYTE(LOWORD(version)), (unsigned)HIBYTE(LOWORD(version)));
    test_float_to_int();
    test_int_to_float();
    test_int64();
    test_bits();
    test_complex();
    test_powi();
    test_compare();
    test_math();
    test_fenv();
    test_float128();
    test_atomics();
    test_threads();
    test_stack_protector();
    test_runtime();

    printf("\n%s: %d passed, %d failed\n", g_fail ? "FAILED" : "PASSED", g_pass, g_fail);
    return g_fail != 0;
}
