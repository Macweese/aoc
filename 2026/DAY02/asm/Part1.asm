; Copyright (C) Hugo N <hugo.n@linux.com>
; You should have received a copy of the GNU Affero General Public License
; along with this program.  If not, see <http://www.gnu.org/licenses/>.
;
; AOC 2026 Day 2 Part 1: distance travelled following the program from a red waypoint
;
; Build (Windows, MSVC linker):   nasm -f win64 Part1.asm -o Part1.obj
;                                 link /nologo /subsystem:console /entry:main /nodefaultlib /fixed Part1.obj kernel32.lib
; Build (Windows, MinGW):         nasm -f win64 Part1.asm -o Part1.obj
;                                 gcc -nostartfiles -nostdlib -s -Wl,-e,main -Wl,--disable-dynamicbase,--disable-high-entropy-va
;                                     -o Part1.exe Part1.obj -lkernel32
; Build (Linux, for testing):     nasm -f elf64 -DLINUX Part1.asm -o Part1.o && ld -o part1 Part1.o
;                                 (-DCOLDTIME: print TSC ticks of the first prepare + solve, -DLIB: object for a C harness)
; Add -DAVX512 to any nasm line for the AVX-512 kernel (needs AVX512BW + AVX512VBMI: Ice Lake / Zen 4 or newer)
; Run:  Part1.exe path | Part1.exe "<raw data>" | Part1.exe   (input.txt, ../input.txt, ../../input.txt,
;       2026/DAY02/input.txt). An argument that opens as a file is a path, anything else is data
; Needs AVX2, BMI1 and BMI2 ~~ Haswell / Zen1 or newer
;
; Intuition
;
; Number the colours r o y g b v as 0..5 and let c_0 = 0 be the red start. A step from c_{i-1} to c_i
; costs ((c_i - c_{i-1} - 1) mod 6) + 1, which is c_i - c_{i-1} when the colour goes up and
; c_i - c_{i-1} + 6 when it does not (a repeat is a full lap). Summed over the program the differences
; telescope to c_n - c_0 = c_n, so
;
;       distance = c_last + 6 * K,     K = #{ i : c_i <= c_{i-1} } = n - #{ i : c_i > c_{i-1} }
;
; and the whole problem is counting ascending neighbour pairs. No running position, no mod 6.
;
; The letters are not in alphabet order (r > o > g > b, y > v), so each byte has to become its
; ordinal. pshufb only looks at the low nibble and r (0x72) and b (0x62) share theirs, but
; pavgb(x, 0) = (x + 1) >> 1 is a per byte shift that pulls bit 4 down: r o y g b v land on the
; nibbles 9 8 D 4 1 B, all distinct, so pavgb + pshufb is a two instruction perfect hash to the
; ordinal. Per 32 bytes: map cur [p] and prev [p - 1] (both loads fold into pavgb), one pcmpgtb, one
; psubb into byte counters that psadbw folds every 127 iterations. That is 6 vector ops per 32 pairs
; and an exhaustive search over every byte op with a constant on either side, every combining op
; and every one op decision (pshufb class, signed or unsigned threshold, 0/c) finds nothing
; cheaper, so the loop sits on the vector port limit (12 uops per 64 B over 3 ports on Intel).
;
; The loader drops trailing whitespace and writes an 'r' in front of the data and 128 'r' bytes
; behind it. The front 'r' is exactly the robot's red start c_0, and a red after anything is never
; an ascent, so the kernels run whole vectors past the end with no tail or edge code at all.
;
; AVX512 variant: the 6 bit difference (prev - cur) & 63 of the raw ASCII bytes alone decides
; whether a pair ascends (checked over all 36 pairs, and the 'r' sentinels are just real pairs), so
; vpermb with a 64 byte 0/1 table classifies 64 raw pairs at once: vpsubb + vpermb + vpaddb per
; 64 bytes, no mapping at all. 3 uops on the two 512 bit ports, 128 bytes per iteration.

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
BLOCK_BYTES     equ 127 * 64                    ; AVX2: byte counters gain <= 2 per 64 bytes
BLOCK_BYTES_Z   equ 127 * 128                   ; AVX512: <= 2 per 128 bytes after the counter merge
ORD_NIBBLES     equ 0x0020500100030040          ; nibble (x + 1) >> 1 & 15 -> ordinal, 4 bits each
ASC_BITS        equ 0x1242100000852928          ; bit (prev - cur) & 63 set <=> cur ascends over prev

section .text align=64                         ; constants share the code page: one page fault, not two
%ifdef AVX512
asc_bytes:                                      ; byte k = 1 <=> (prev - cur) & 63 == k is an ascent
%assign k 0
%rep 64
                db (ASC_BITS >> k) & 1
%assign k k + 1
%endrep
%endif
align 16
ord_table       db 0, 4, 0, 0, 3, 0, 0, 0, 1, 0, 0, 5, 0, 2, 0, 0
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

; print "Part 1: <rax>\n", branch free. rax < 10^8 (the buffer caps n, so the answer is < 6.3 * 10^6)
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
        mov     rdx, 'Part 1: '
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
; clobbers rax rcx rdx rsi rdi r8 and vector registers 0-7 (AVX512: zmm0-zmm6)
align 64
solve:
        test    rcx, rcx
        jz      .empty
        lea     rsi, [buffer]
        movzx   eax, byte [rsi + rcx - 1]
        lea     eax, [rax * 2 + 2]      ; 4 * ((x + 1) >> 1) after the mask
        and     eax, 60
        mov     rdx, ORD_NIBBLES
        shrx    rdx, rdx, rax
        and     edx, 15                 ; c_last
        lea     rdi, [rsi + rcx]        ; end of data
%ifndef AVX512
        vpxor   xmm0, xmm0, xmm0        ; zero: pavgb operand and psadbw reference
        vbroadcasti128 ymm1, [ord_table]
        vpxor   xmm2, xmm2, xmm2        ; byte counters (negated ascent count)
        vpxor   xmm3, xmm3, xmm3        ; qword totals
.block:
        lea     r8, [rsi + BLOCK_BYTES]
        cmp     r8, rdi
        cmova   r8, rdi
align 32
.loop:
        vpavgb  ymm4, ymm0, [rsi]
        vpavgb  ymm5, ymm0, [rsi - 1]
        vpavgb  ymm6, ymm0, [rsi + 32]
        vpavgb  ymm7, ymm0, [rsi + 31]
        vpshufb ymm4, ymm1, ymm4        ; ordinal of cur
        vpshufb ymm5, ymm1, ymm5        ; ordinal of prev
        vpshufb ymm6, ymm1, ymm6
        vpshufb ymm7, ymm1, ymm7
        vpcmpgtb ymm4, ymm4, ymm5       ; -1 where cur ascends
        vpcmpgtb ymm6, ymm6, ymm7
        vpaddb  ymm4, ymm4, ymm6
        vpsubb  ymm2, ymm2, ymm4
        add     rsi, 64
        cmp     rsi, r8
        jb      .loop
        vpsadbw ymm2, ymm2, ymm0
        vpaddq  ymm3, ymm3, ymm2
        vpxor   xmm2, xmm2, xmm2
        cmp     rsi, rdi
        jb      .block
        vextracti128 xmm2, ymm3, 1
        vpaddq  xmm3, xmm3, xmm2
        vpunpckhqdq xmm2, xmm3, xmm3
        vpaddq  xmm3, xmm3, xmm2
        vmovq   rax, xmm3               ; ascents
        vzeroupper
%else
        vmovdqa64 zmm1, [asc_bytes]
        vpxor   xmm0, xmm0, xmm0        ; psadbw reference
        vpxor   xmm4, xmm4, xmm4        ; qword totals
.block:
        lea     r8, [rsi + BLOCK_BYTES_Z]
        cmp     r8, rdi
        cmova   r8, rdi
        vpxor   xmm2, xmm2, xmm2        ; byte counters, even and odd 64 byte halves
        vpxor   xmm3, xmm3, xmm3
align 32
.loop:
        vmovdqu8 zmm5, [rsi - 1]
        vmovdqu8 zmm6, [rsi + 63]
        vpsubb  zmm5, zmm5, [rsi]       ; (prev - cur) & 63 indexes the ascent table
        vpsubb  zmm6, zmm6, [rsi + 64]
        vpermb  zmm5, zmm5, zmm1        ; 1 where cur ascends
        vpermb  zmm6, zmm6, zmm1
        vpaddb  zmm2, zmm2, zmm5
        vpaddb  zmm3, zmm3, zmm6
        sub     rsi, -128
        cmp     rsi, r8
        jb      .loop
        vpaddb  zmm2, zmm2, zmm3
        vpsadbw zmm2, zmm2, zmm0
        vpaddq  zmm4, zmm4, zmm2
        cmp     rsi, rdi
        jb      .block
        vextracti64x4 ymm2, zmm4, 1
        vpaddq  ymm4, ymm4, ymm2
        vextracti128 xmm2, ymm4, 1
        vpaddq  xmm4, xmm4, xmm2
        vpunpckhqdq xmm2, xmm4, xmm4
        vpaddq  xmm4, xmm4, xmm2
        vmovq   rax, xmm4               ; ascents
        vzeroupper
%endif
        sub     rcx, rax                ; K = n - ascents
        lea     rcx, [rcx + rcx * 2]
        lea     rax, [rdx + rcx * 2]    ; c_last + 6K
        ret
.empty:
        xor     eax, eax
        ret
