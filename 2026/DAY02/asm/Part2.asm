; Copyright (C) Hugo N <hugo.n@linux.com>
; You should have received a copy of the GNU Affero General Public License
; along with this program.  If not, see <http://www.gnu.org/licenses/>.
;
; AOC 2026 Day 2 Part 2: distance travelled by the greedily rearranged program
;
; Build (Windows, MSVC linker):   nasm -f win64 Part2.asm -o Part2.obj
;                                 link /nologo /subsystem:console /entry:main /nodefaultlib /fixed Part2.obj kernel32.lib
; Build (Windows, MinGW):         nasm -f win64 Part2.asm -o Part2.obj
;                                 gcc -nostartfiles -nostdlib -s -Wl,-e,main -Wl,--disable-dynamicbase,--disable-high-entropy-va
;                                     -o Part2.exe Part2.obj -lkernel32
; Build (Linux, for testing):     nasm -f elf64 -DLINUX Part2.asm -o Part2.o && ld -o part2 Part2.o
;                                 (-DCOLDTIME: print TSC ticks of the first prepare + solve, -DLIB: object for a C harness)
; Run:  Part2.exe path | Part2.exe "<raw data>" | Part2.exe   (input.txt, ../input.txt, ../../input.txt,
;       2026/DAY02/input.txt). An argument that opens as a file is a path, anything else is data
; Needs AVX, BMI1 and BMI2 ~~ Haswell / Zen1 or newer
;
; Intuition
;
; Only the multiset of colours survives the rearranging, so the answer is a function of the six
; counts, and it turns out to depend on almost nothing. Standing on colour c, the best instruction
; is c itself (a full lap, 6), so the greedy robot empties the bucket of its current colour before
; it ever moves on. It then takes the nearest non empty colour below it, c - 1, c - 2, ... (mod 6),
; and every colour it skips is empty and stays empty. So starting on red it visits the non empty
; colours exactly once, in the order r v b g y o, and a run of k equal instructions entered with a
; jump of s backwards costs (6 - s) + 6 (k - 1) = 6k - s. The backward jumps add up to the total
; backward distance from red to the last colour visited, which is the smallest non red ordinal m
; present (o = 1 ... v = 5), so
;
;       distance = 6n - ((6 - m) mod 6)        (no non red colour present: 6n)
;
; n is the file length minus trailing whitespace, and m = 1 as soon as one 'o' turns up, so on any
; real input the answer is 6n - 5 after a single 16 byte compare. Only an input without 'o' falls
; through to a full pass that ORs one hot colour bits (the same pavgb + pshufb nibble hash as
; part 1, red and every non letter map to 0) and takes tzcnt. The loader shares part 1's prepare:
; the 'r' padding it writes behind the data can never look like an 'o' or a colour bit.

%ifdef LIB
%define LINUX
%endif

%use smartalign
alignmode p6, 32

%ifdef LINUX
bits 64
default rel
%ifdef LIB
global solve_lib
global prepare_lib
global buffer
%else
global _start
%endif
%else
bits 64
default rel
extern __imp_GetCommandLineA
extern __imp_CreateFileA
extern __imp_ReadFile
extern __imp_GetStdHandle
extern __imp_WriteFile
extern __imp_ExitProcess
global main
%endif

BUFFER_SIZE     equ 1 << 20

section .text align=64                         ; constants share the code page: one page fault, not two
align 16
o_bytes         times 16 db 'o'
onehot_table    db 0, 8, 0, 0, 4, 0, 0, 0, 1, 0, 0, 16, 0, 2, 0, 0
red_bytes       times 16 db 'r'
digits_mask     dq 0x000F000F000F000F
path_local      db "input.txt", 0
path_parent     db "../input.txt", 0
path_grand      db "../../input.txt", 0
path_tree       db "2026/DAY02/input.txt", 0

section .bss align=4096                         ; first page holds everything a normal run touches
path_buffer     resb 512
output_buffer   resb 64
front_pad       resb 64                         ; front_pad[63] gets the 'r' sentinel
buffer          resb BUFFER_SIZE + 256          ; data, 'r' padding, zero slack
FIRST_CHUNK     equ 4096 - (buffer - path_buffer) - 128     ; first read stays inside that page, padding too

section .text
%ifndef LIB
%ifdef LINUX
;; Linux test harness only (-DCOLDTIME prints the TSC ticks of the first prepare + solve instead)
open_and_read:                          ; rdi = path, returns rax = length or -1
        mov     eax, 2
        xor     esi, esi
        xor     edx, edx
        syscall
        test    rax, rax
        js      .failed
        mov     r8, rax                 ; fd
        xor     r9d, r9d                ; total
        mov     r10d, FIRST_CHUNK
.more:
        mov     rdi, r8
        lea     rsi, [buffer]
        add     rsi, r9
        mov     rdx, r10
        xor     eax, eax
        syscall
        test    rax, rax
        js      .eof
        add     r9, rax
        cmp     rax, r10
        jb      .eof                    ; short read: end of file
        mov     r10d, BUFFER_SIZE
        sub     r10, r9
        jnz     .more
.eof:
        mov     rax, r9
        ret
.failed:
        mov     rax, -1
        ret

_start:
        mov     rax, [rsp]
        cmp     rax, 2
        jb      .no_argument
        mov     r13, [rsp + 16]
        mov     rdi, r13
        call    open_and_read
        cmp     rax, -1
        jne     .loaded
        mov     rsi, r13                ; not a file: treat the argument as raw data
        lea     rdi, [buffer]
        xor     ecx, ecx
.copy_raw:
        movzx   eax, byte [rsi + rcx]
        test    eax, eax
        jz      .raw_done
        mov     [rdi + rcx], al
        inc     ecx
        cmp     ecx, BUFFER_SIZE
        jb      .copy_raw
.raw_done:
        mov     eax, ecx
        jmp     .loaded
.no_argument:
        lea     rdi, [path_local]
        call    open_and_read
        cmp     rax, -1
        jne     .loaded
        lea     rdi, [path_parent]
        call    open_and_read
        cmp     rax, -1
        jne     .loaded
        lea     rdi, [path_grand]
        call    open_and_read
        cmp     rax, -1
        jne     .loaded
        lea     rdi, [path_tree]
        call    open_and_read
        cmp     rax, -1
        jne     .loaded
        mov     edi, 1
        mov     eax, 231
        syscall
.loaded:
%ifdef COLDTIME
        mov     r14, rax
        lfence
        rdtscp
        lfence
        shl     rdx, 32
        or      rax, rdx
        mov     r15, rax
        mov     rax, r14
        call    prepare
        call    solve
        lfence
        rdtscp
        lfence
        shl     rdx, 32
        or      rax, rdx
        sub     rax, r15
%else
        call    prepare
        call    solve
%endif
%else
; Win x64
open_and_read:                          ; rcx = path, returns rax = length or -1
        push    rbx
        push    rsi
        push    rdi
        sub     rsp, 0x50
        mov     edx, 0x80000000         ; GENERIC_READ
        mov     r8d, 1                  ; FILE_SHARE_READ
        xor     r9d, r9d
        mov     dword [rsp + 32], 3     ; OPEN_EXISTING
        mov     dword [rsp + 40], 0x80  ; FILE_ATTRIBUTE_NORMAL
        mov     qword [rsp + 48], 0
        call    [__imp_CreateFileA]
        cmp     rax, -1
        je      .done
        mov     rbx, rax                ; handle
        xor     esi, esi                ; total
        mov     edi, FIRST_CHUNK        ; NtReadFile probes the whole user buffer: ask for one page first,
.more:                                  ; not for 1 MiB of untouched bss
        mov     rcx, rbx
        lea     rdx, [buffer]
        add     rdx, rsi
        mov     r8d, edi
        lea     r9, [rsp + 64]
        mov     qword [rsp + 32], 0
        mov     dword [rsp + 64], 0
        call    [__imp_ReadFile]
        mov     eax, [rsp + 64]
        add     esi, eax
        cmp     eax, edi
        jb      .eof                    ; short read: end of file
        mov     edi, BUFFER_SIZE
        sub     edi, esi
        jnz     .more
.eof:
        mov     eax, esi
.done:
        add     rsp, 0x50
        pop     rdi
        pop     rsi
        pop     rbx
        ret

main:
        sub     rsp, 0x58
        call    [__imp_GetCommandLineA]
        mov     rsi, rax
        cmp     byte [rsi], '"'         ; skip the program name (quoted or not)
        jne     .name_plain
        inc     rsi
.name_quoted:
        movzx   eax, byte [rsi]
        test    eax, eax
        jz      .no_argument
        inc     rsi
        cmp     eax, '"'
        jne     .name_quoted
        jmp     .skip_spaces
.name_plain:
        movzx   eax, byte [rsi]
        test    eax, eax
        jz      .no_argument
        cmp     eax, ' '
        je      .skip_spaces
        inc     rsi
        jmp     .name_plain
.skip_spaces:
        cmp     byte [rsi], ' '
        jne     .have_argument
        inc     rsi
        jmp     .skip_spaces
.have_argument:
        cmp     byte [rsi], 0
        je      .no_argument
        xor     r8d, r8d
        cmp     byte [rsi], '"'
        jne     .measure
        inc     rsi
        mov     r8d, 1
.measure:
        mov     rdi, rsi
.scan_end:
        cmp     byte [rdi], 0
        je      .scan_done
        inc     rdi
        jmp     .scan_end
.scan_done:
        test    r8d, r8d
        jz      .length_known
        cmp     rdi, rsi
        jbe     .length_known
        cmp     byte [rdi - 1], '"'
        jne     .length_known
        dec     rdi
.length_known:
        mov     r13, rsi                ; argument start
        mov     r12, rdi
        sub     r12, rsi                ; argument length
        lea     rdi, [path_buffer]
        mov     ecx, r12d
        cmp     ecx, 511
        jbe     .path_copy
        mov     ecx, 511
.path_copy:
        rep movsb
        mov     byte [rdi], 0
        lea     rcx, [path_buffer]
        call    open_and_read
        cmp     rax, -1
        jne     .loaded
        mov     rsi, r13                ; not a file: treat the argument as raw data
        lea     rdi, [buffer]
        mov     rcx, r12
        cmp     rcx, BUFFER_SIZE
        jbe     .raw_copy
        mov     ecx, BUFFER_SIZE
.raw_copy:
        mov     rax, rcx
        rep movsb
        jmp     .loaded
.no_argument:
        lea     rcx, [path_local]
        call    open_and_read
        cmp     rax, -1
        jne     .loaded
        lea     rcx, [path_parent]
        call    open_and_read
        cmp     rax, -1
        jne     .loaded
        lea     rcx, [path_grand]
        call    open_and_read
        cmp     rax, -1
        jne     .loaded
        lea     rcx, [path_tree]
        call    open_and_read
        cmp     rax, -1
        jne     .loaded
        mov     ecx, 1
        call    [__imp_ExitProcess]
.loaded:
        call    prepare
        call    solve
%endif

; print "Part 2: <rax>\n", branch free. rax < 10^8 (the buffer caps n, so the answer is < 6.3 * 10^6)
; Split into two 4 digit halves in 32 bit lanes, then /100 per 32 bit lane and /10 per 16 bit lane
; with multiply-shift reciprocals (no cross lane carries at these magnitudes): one byte per digit,
; most significant first. Leading zero digits are the low zero bytes, found by one tzcnt.
        mov     ecx, eax
        imul    rdx, rcx, 109951163     ; ceil(2^40 / 10^4): exact v / 10^4 for v < 2^32
        shr     rdx, 40                 ; hi = v / 10000
        imul    r8d, edx, 10000
        sub     ecx, r8d                ; lo = v % 10000
        shl     rcx, 32
        or      rdx, rcx                ; [hi | lo] in 32 bit lanes
        imul    rax, rdx, 10486         ; x * 10486 >> 20 == x / 100 for x < 43699
        shr     rax, 20
        mov     r8, 0x0000007F0000007F
        and     rax, r8
        imul    r8, rax, 100
        sub     rdx, r8
        shl     rdx, 16
        or      rax, rdx                ; [hi/100 | hi%100 | lo/100 | lo%100] in 16 bit lanes
        imul    rdx, rax, 103           ; x * 103 >> 10 == x / 10 for x < 179
        shr     rdx, 10
        and     rdx, [digits_mask]
        imul    r8, rdx, 10
        sub     rax, r8
        shl     rax, 8
        or      rax, rdx                ; 8 digits, one per byte, most significant in byte 0
        mov     rdx, rax
        bts     rdx, 56                 ; keep at least one digit (prints 0 as "0")
        tzcnt   rcx, rdx
        and     ecx, 56                 ; 8 * leading zero digits
        mov     rdx, 0x3030303030303030
        add     rax, rdx
        shrx    rax, rax, rcx
        shr     ecx, 3
        neg     rcx                     ; rcx = digits - 8
        lea     rdi, [output_buffer]
        mov     rdx, 'Part 2: '
        mov     [rdi], rdx
        mov     [rdi + 8], rax
        mov     byte [rdi + rcx + 16], 10
%ifdef LINUX
        lea     rdx, [rcx + 17]
        mov     rsi, rdi
        mov     edi, 1
        mov     eax, 1
        syscall
        xor     edi, edi
        mov     eax, 231
        syscall
%else
        lea     r12, [rcx + 17]
        mov     ecx, -11
        call    [__imp_GetStdHandle]
        mov     rcx, rax
        lea     rdx, [output_buffer]
        mov     r8, r12
        lea     r9, [rsp + 64]
        mov     qword [rsp + 32], 0
        call    [__imp_WriteFile]
        xor     ecx, ecx
        call    [__imp_ExitProcess]
%endif
%endif ; !LIB

%ifdef LIB
prepare_lib:                            ; SysV: rdi = bytes read -> rax = n
        mov     rax, rdi
        call    prepare
        mov     rax, rcx
        ret
solve_lib:                              ; SysV: rdi = n -> rax
        mov     rcx, rdi
        jmp     solve
%endif

; prepare: rax = bytes read -> rcx = n without trailing whitespace. Writes the 'r' sentinels: one in
; front of the data (the red start) and 128 behind it (the kernels' over-read lands on reds)
prepare:
        lea     rsi, [buffer]
        mov     rcx, rax
.trim:
        test    rcx, rcx
        jz      .pad
        cmp     byte [rsi + rcx - 1], 'a'
        jae     .pad
        dec     rcx
        jmp     .trim
.pad:
        mov     byte [rsi - 1], 'r'
        vmovdqa xmm0, [red_bytes]
        lea     rdx, [rsi + rcx]
%assign k 0
%rep 8
        vmovdqu [rdx + k], xmm0
%assign k k + 16
%endrep
        ret

; solve: rcx = n, data at buffer with the sentinels in place, returns rax
; clobbers rax rcx rdx rsi rdi r8 xmm0-xmm3
align 64
solve:
        lea     rax, [rcx + rcx * 2]
        add     rax, rax                ; 6n
        lea     rsi, [buffer]
        vmovdqa xmm1, [o_bytes]
        vpcmpeqb xmm0, xmm1, [rsi]      ; the padding is 'r', never 'o'
        vpmovmskb edx, xmm0
        test    edx, edx
        jz      .scan
        sub     rax, 5                  ; m = 1
        ret
.scan:
        test    rcx, rcx
        jz      .done
        lea     rdi, [rsi + rcx]
.find_o:
        add     rsi, 16
        cmp     rsi, rdi
        jae     .no_o
        vpcmpeqb xmm0, xmm1, [rsi]
        vpmovmskb edx, xmm0
        test    edx, edx
        jz      .find_o
        sub     rax, 5
        ret
.no_o:                                  ; OR of one hot colour bits: y g b v -> 2 4 8 16, r and padding 0
        lea     rsi, [buffer]
        vpxor   xmm0, xmm0, xmm0
        vmovdqa xmm1, [onehot_table]
        vpxor   xmm2, xmm2, xmm2
.presence:
        vpavgb  xmm3, xmm0, [rsi]
        vpshufb xmm3, xmm1, xmm3
        vpor    xmm2, xmm2, xmm3
        add     rsi, 16
        cmp     rsi, rdi
        jb      .presence
        vpunpckhqdq xmm3, xmm2, xmm2
        vpor    xmm2, xmm2, xmm3
        vmovq   rdx, xmm2
        mov     r8, rdx
        shr     r8, 32
        or      rdx, r8
        mov     r8d, edx
        shr     r8d, 16
        or      edx, r8d
        mov     r8d, edx
        shr     r8d, 8
        or      edx, r8d
        movzx   edx, dl
        test    edx, edx
        jz      .done                   ; all red: every step is a full lap
        tzcnt   edx, edx                ; m - 1
        lea     rax, [rax + rdx - 5]    ; 6n - 6 + m
.done:
        ret
