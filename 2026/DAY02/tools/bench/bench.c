// Harness for the NASM kernels (Linux, -DLIB objects): differential tests + timing.
// cc -O2 -DPART=1 bench.c Part1.o -o bench1
#define _GNU_SOURCE
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <x86intrin.h>
#include <alloca.h>

#define BUFFER_SIZE (1 << 20)
extern unsigned char buffer[];

extern uint64_t solve_lib(uint64_t n);

extern uint64_t prepare_lib(uint64_t raw_len);

static int ord_of(int ch)
{
    switch (ch)
    {
        case 'r': return 0;
        case 'o': return 1;
        case 'y': return 2;
        case 'g': return 3;
        case 'b': return 4;
        case 'v': return 5;
    }
    return -1;
}

static uint64_t ref1(const unsigned char *s, size_t n)
{
    uint64_t t = 0;
    int p = 0;
    for (size_t i = 0; i < n; i++)
    {
        int c = ord_of(s[i]);
        if (c < 0)
        {
            break;
        }
        int d = (c - p + 6) % 6;
        if (!d)
        {
            d = 6;
        }
        t += d;
        p = c;
    }
    return t;
}

static uint64_t ref2(const unsigned char *s, size_t n)
{
    // literal greedy simulation
    uint64_t cnt[6] = {0}, rem = 0, t = 0;
    int p = 0;
    for (size_t i = 0; i < n; i++)
    {
        int c = ord_of(s[i]);
        if (c < 0)
        {
            break;
        }
        cnt[c]++;
        rem++;
    }
    while (rem)
    {
        for (int k = 0; k < 6; k++)
        {
            int c = ((p - k) % 6 + 6) % 6;
            if (cnt[c])
            {
                cnt[c]--;
                rem--;
                t += 6 - k;
                p = c;
                break;
            }
        }
    }
    return t;
}

#if PART == 1
#define REF ref1
#else
#define REF ref2
#endif

static uint64_t rng = 0x9E3779B97F4A7C15ull;

static uint64_t rnd(void)
{
    rng ^= rng << 13;
    rng ^= rng >> 7;
    rng ^= rng << 17;
    return rng;
}

static size_t last_len = BUFFER_SIZE;

// timing loop kept out of main so the compiler cannot interleave it with anything else
__attribute__((noinline)) static double batch(size_t len, int reps, uint64_t *sum)
{
    double t0;
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    t0 = ts . tv_sec * 1e9 + ts . tv_nsec;
    uint64_t s = 0;
    for (int r = 0; r < reps; r++)
    {
        s += solve_lib(len);
    }
    clock_gettime(CLOCK_MONOTONIC, &ts);
    *sum += s;
    return (ts . tv_sec * 1e9 + ts . tv_nsec - t0) / reps;
}

static int check(size_t n, const char *tail, const char *alphabet)
{
    memset(buffer - 1, 0, last_len + 257);
    size_t a = strlen(alphabet);
    for (size_t i = 0; i < n; i++)
    {
        buffer[i] = alphabet[rnd() % a];
    }
    size_t t = strlen(tail);
    memcpy(buffer + n, tail, t);
    last_len = n + t + 128;
    uint64_t want = REF(buffer, n), got = solve_lib(prepare_lib(n + t));
    if (want != got)
    {
        fprintf(stderr, "FAIL n=%zu tail=%zu alphabet=%s want=%llu got=%llu\n", n, t, alphabet,
                (unsigned long long) want, (unsigned long long) got);
        return 1;
    }
    return 0;
}

static double now(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts . tv_sec * 1e9 + ts . tv_nsec;
}

int main(int argc, char **argv)
{
    // cold: the very first call in a fresh process, on the real input
    FILE *f = fopen(argc > 1 ? argv[1] : "input.txt", "rb");
    if (!f)
    {
        perror("input");
        return 1;
    }
    size_t len = fread(buffer, 1, BUFFER_SIZE, f);
    fclose(f);
    len = prepare_lib(len);
    unsigned aux;
    _mm_lfence();
    uint64_t t0 = __rdtscp(&aux);
    _mm_lfence();
    uint64_t ans = solve_lib(len);
    _mm_lfence();
    uint64_t t1 = __rdtscp(&aux);
    _mm_lfence();
    uint64_t cold = t1 - t0;

    if (getenv("COLD_ONLY"))
    {
        printf("%llu %llu\n", (unsigned long long) ans, (unsigned long long) cold);
        return 0;
    }

    // warm: the repo's BENCH protocol (mean over a batch of back-to-back solves), best of 60 batches
    // because this VM is noisy
    const int reps = 20000;
    uint64_t sum = 0, best = ~0ull;
    // best over 16 stack offsets: the call's return address push can 4K-alias the buffer loads and
    // inflate a harness measurement by ~30%, which says nothing about the kernel
    double warm = 1e30;
    for (int off = 0; off < 4096; off += 256)
    {
        volatile char *pad = alloca(off + 16);
        pad[0] = 0;
        for (int round = 0; round < 8; round++)
        {
            double v = batch(len, reps, &sum);
            if (v < warm)
            {
                warm = v;
            }
        }
    }
    for (int k = 0; k < 2000; k++)
    {
        // best-of TSC for a single call
        _mm_lfence();
        uint64_t a0 = __rdtsc();
        _mm_lfence();
        sum += solve_lib(len);
        _mm_lfence();
        uint64_t a1 = __rdtsc();
        _mm_lfence();
        if (a1 - a0 < best)
        {
            best = a1 - a0;
        }
    }
    _mm_lfence();
    uint64_t z0 = __rdtsc();
    _mm_lfence();
    _mm_lfence();
    uint64_t z1 = __rdtsc();
    _mm_lfence();
    printf("answer %llu  warm %.2f ns/solve  best %llu tsc (fence overhead ~%llu)  cold %llu tsc  (chk %llu)\n",
           (unsigned long long) ans, warm, (unsigned long long) best, (unsigned long long) (z1 - z0),
           (unsigned long long) cold, (unsigned long long) (sum & 0xff));

    if (getenv("NOTEST"))
    {
        return 0;
    }
    // differential tests (these overwrite the buffer)
    const char *alphabets[] = {
        "roygbv", "r", "o", "v", "rv", "rb", "ryygbbv", "rygbv", "ygbv", "gbv", "bv",
        "rrrrrrrrrrrrrro", "vvvvvvvvvvvvvvvb", "roygbvroygbvroygbvoooo", "yb"
    };
    const char *tails[] = {"", "\n", "\r\n", "\n\n", " \n"};
    int fails = 0, cases = 0;
    for (size_t n = 0; n <= 600; n++)
    {
        for (size_t a = 0; a < sizeof alphabets / sizeof *alphabets; a++)
        {
            for (size_t t = 0; t < 5; t++)
            {
                fails += check(n, tails[t], alphabets[a]);
                cases++;
            }
        }
    }
    for (int i = 0; i < 3000; i++)
    {
        size_t n = rnd() % 20000;
        fails += check(n, tails[rnd() % 5], alphabets[rnd() % (sizeof alphabets / sizeof *alphabets)]);
        cases++;
    }
    size_t bigs[] = {127 * 64 - 1, 127 * 64, 127 * 64 + 1, 2 * 127 * 64 + 33, BUFFER_SIZE - 3, BUFFER_SIZE - 2};
    for (size_t i = 0; i < sizeof bigs / sizeof *bigs; i++)
    {
        for (size_t a = 0; a < 3; a++)
        {
            fails += check(bigs[i], i == 5 ? "\r\n" : "\n", alphabets[a * 5]);
            cases++;
        }
    }
    // the puzzle's own examples
    struct
    {
        const char *s;
        uint64_t p1, p2;
    } ex[] = {
        {"obbvb", 16, 0}, {"roygbv", 11, 0}, {"vbgyor", 30, 0}, {"vvvvvv", 35, 0},
        {"rybryb", 0, 32}, {"vrvbvg", 0, 33}, {"groovyyoyo", 0, 55}, {"roygbvroygbvroygbv", 0, 103}
    };
    for (size_t i = 0; i < sizeof ex / sizeof *ex; i++)
    {
        uint64_t want = PART == 1 ? ex[i] . p1 : ex[i] . p2;
        if (!want)
        {
            continue;
        }
        memset(buffer - 1, 0, last_len + 257);
        size_t n = strlen(ex[i] . s);
        memcpy(buffer, ex[i] . s, n);
        last_len = n + 128;
        uint64_t got = solve_lib(prepare_lib(n));
        cases++;
        if (got != want)
        {
            fprintf(stderr, "EXAMPLE FAIL %s want %llu got %llu\n", ex[i] . s, (unsigned long long) want,
                    (unsigned long long) got);
            fails++;
        }
    }
    printf("tests: %d cases, %d failures\n", cases, fails);
    return fails != 0;
}
