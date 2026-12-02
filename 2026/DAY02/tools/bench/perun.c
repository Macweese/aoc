// perun: run a no-CRT Win64 console .exe (kernel32 imports only) on Linux, with a hostile ABI.
// Every import stub: checks rsp alignment at entry, scribbles the callee-owned shadow space,
// validates the stack-passed arguments, and on return trashes every volatile register
// (rcx rdx r8-r11 xmm0-xmm5) so the program cannot rely on anything Windows does not promise.
// cc -O2 perun.c -o perun ; ./perun Program.exe 'full command line as GetCommandLineA returns it'
#define _GNU_SOURCE
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#define MSABI __attribute__((ms_abi))
static const char *cmdline;

static void die(const char *m)
{
    fprintf(stderr, "perun: %s\n", m);
    _exit(99);
}

MSABI static const char *impl_GetCommandLineA(void)
{
    return cmdline;
}

MSABI static intptr_t impl_CreateFileA(const char *p, uint32_t acc, uint32_t share, void *sa,
                                       uint32_t disp, uint32_t flags, void *tmpl)
{
    if (acc != 0x80000000u || share != 1 || sa || disp != 3 || flags != 0x80 || tmpl)
        die("CreateFileA: bad arguments");
    int fd = open(p, O_RDONLY);
    return fd < 0 ? -1 : fd;
}

MSABI static int impl_ReadFile(intptr_t h, void *buf, uint32_t n, uint32_t *got, void *ov)
{
    if (ov)
    {
        die("ReadFile: overlapped != NULL (stack arg wrong)");
    }
    if (!got)
    {
        die("ReadFile: NULL lpNumberOfBytesRead");
    }
    size_t t = 0;
    ssize_t r;
    while (t < n && (r = read((int) h, (char*) buf + t, n - t)) > 0)
    {
        t += r;
    }
    *got = (uint32_t) t;
    return 1;
}

MSABI static intptr_t impl_GetStdHandle(uint32_t which)
{
    if (which != (uint32_t) -11)
    {
        die("GetStdHandle: not STD_OUTPUT_HANDLE");
    }
    return 0x1001;
}

MSABI static int impl_WriteFile(intptr_t h, const void *buf, uint32_t n, uint32_t *wr, void *ov)
{
    if (h != 0x1001)
    {
        die("WriteFile: wrong handle");
    }
    if (ov)
    {
        die("WriteFile: overlapped != NULL (stack arg wrong)");
    }
    if (!wr)
    {
        die("WriteFile: NULL lpNumberOfBytesWritten");
    }
    ssize_t r = write(1, buf, n);
    *wr = r < 0 ? 0 : (uint32_t) r;
    return 1;
}

MSABI static void impl_ExitProcess(uint32_t code)
{
    fflush(stdout);
    _exit((int) code);
}

// asm trampolines: one per import
void *impl_table[6] = {
    impl_GetCommandLineA, impl_CreateFileA, impl_ReadFile,
    impl_GetStdHandle, impl_WriteFile, impl_ExitProcess
};
uint64_t saved_ret;
__asm__(
    ".text\n"
    ".macro TRAMP idx\n"
    "tramp_\\idx:\n"
    "  test $15, %rsp\n" // at entry rsp must be 8 mod 16
    "  jz 1f\n"
    "  testb $8, %spl\n"
    "  jz 1f\n"
    "  movabs $0xDEADBEEFDEADBEEF, %rax\n"
    "  mov %rax, 8(%rsp)\n  mov %rax, 16(%rsp)\n  mov %rax, 24(%rsp)\n  mov %rax, 32(%rsp)\n"
    "  pop %rax\n"
    "  mov %rax, saved_ret(%rip)\n"
    "  call *impl_table+8*\\idx(%rip)\n"
    "  movabs $0x5A5A5A5A5A5A5A5A, %rcx\n"
    "  mov %rcx, %rdx\n  mov %rcx, %r8\n  mov %rcx, %r9\n  mov %rcx, %r10\n  mov %rcx, %r11\n"
    "  movq %rcx, %xmm0\n  pshufd $0, %xmm0, %xmm0\n  movdqa %xmm0, %xmm1\n  movdqa %xmm0, %xmm2\n"
    "  movdqa %xmm0, %xmm3\n  movdqa %xmm0, %xmm4\n  movdqa %xmm0, %xmm5\n"
    "  push saved_ret(%rip)\n"
    "  ret\n"
    "1: lea misaligned_msg(%rip), %rdi\n  call abi_fail\n"
    ".endm\n"
    "TRAMP 0\nTRAMP 1\nTRAMP 2\nTRAMP 3\nTRAMP 4\nTRAMP 5\n"
    ".globl run_entry\n"
    "run_entry:\n" // rdi = entry, rsi = stack top (16 aligned)
    "  mov %rsi, %rsp\n"
    "  call *%rdi\n" // entry sees rsp = 8 mod 16, like a real call
    "  ud2\n"
);
extern char tramp_0[], tramp_1[], tramp_2[], tramp_3[], tramp_4[], tramp_5[];
const char misaligned_msg[] = "import called with misaligned stack";

void abi_fail(const char *m)
{
    die(m);
}

void run_entry(void *entry, void *stack_top);

int main(int argc, char **argv)
{
    if (argc < 3)
    {
        die("usage: perun prog.exe 'command line'");
    }
    cmdline = argv[2];
    int fd = open(argv[1], O_RDONLY);
    if (fd < 0)
    {
        die("open exe");
    }
    static unsigned char file[1 << 20];
    ssize_t fl = read(fd, file, sizeof file);
    close(fd);
    if (fl < 0x200 || file[0] != 'M' || file[1] != 'Z')
    {
        die("not MZ");
    }
    uint32_t pe = *(uint32_t*) (file + 0x3c);
    if (memcmp(file + pe, "PE\0\0", 4))
    {
        die("not PE");
    }
    uint16_t nsec = *(uint16_t*) (file + pe + 6), optsz = *(uint16_t*) (file + pe + 20);
    unsigned char *opt = file + pe + 24;
    if (*(uint16_t*) opt != 0x20b)
    {
        die("not PE32+");
    }
    uint32_t entry = *(uint32_t*) (opt + 16);
    uint64_t base = *(uint64_t*) (opt + 24);
    uint32_t imgsz = *(uint32_t*) (opt + 56);
    uint16_t dllch = *(uint16_t*) (opt + 70);
    uint32_t imp_rva = *(uint32_t*) (opt + 112 + 8); // data directory 1: imports
    unsigned char *img = mmap((void*) base, imgsz, PROT_READ | PROT_WRITE | PROT_EXEC,
                              MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
    if (img != (void*) base)
    {
        die("cannot map at ImageBase");
    }
    memcpy(img, file, 0x400);
    unsigned char *sh = opt + optsz;
    for (int i = 0; i < nsec; i++, sh += 40)
    {
        uint32_t vs = *(uint32_t*) (sh + 8), va = *(uint32_t*) (sh + 12), rs = *(uint32_t*) (sh + 16), rp = *(
                     uint32_t*) (sh + 20);
        if (rs)
        {
            memcpy(img + va, file + rp, rs < vs || !vs ? rs : vs);
        }
    }
    const char *names[6] = {"GetCommandLineA", "CreateFileA", "ReadFile", "GetStdHandle", "WriteFile", "ExitProcess"};
    void *tr[6] = {tramp_0, tramp_1, tramp_2, tramp_3, tramp_4, tramp_5};
    int bound = 0;
    for (uint32_t *d = (uint32_t*) (img + imp_rva); d[3]; d += 5)
    {
        const char *dll = (const char*) img + d[3];
        if (strcasecmp(dll, "kernel32.dll"))
        {
            fprintf(stderr, "perun: unexpected import dll %s\n", dll);
            _exit(99);
        }
        uint64_t *ilt = (uint64_t*) (img + (d[0] ? d[0] : d[4])), *iat = (uint64_t*) (img + d[4]);
        for (; *ilt; ilt++, iat++)
        {
            const char *nm = (const char*) img + (uint32_t) *ilt + 2;
            int k;
            for (k = 0; k < 6 && strcmp(nm, names[k]); k++)
            {
            }
            if (k == 6)
            {
                fprintf(stderr, "perun: unexpected import %s\n", nm);
                _exit(99);
            }
            *iat = (uint64_t) tr[k];
            bound++;
        }
    }
    fprintf(stderr, "[perun] base %#llx size %#x entry %#x dllchar %#x imports %d\n",
            (unsigned long long) base, imgsz, entry, dllch, bound);
    size_t stk = 1 << 20;
    unsigned char *stack = mmap(NULL, stk, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    memset(stack, 0xCC, stk); // no zeroed stack to lean on
    run_entry(img + entry, stack + stk - 64);
    return 0;
}
