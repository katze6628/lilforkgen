"""Game patch (formerly boot3): routine that replaces the game's call to sceVideoOutRegisterBuffers2 (0x851e0d5): 3rd display buffer.
First time: if the game is in HDR (format byte 24 at 0xE7BBA94, the same one the game reads right before registering),
it adds NOTHING (state 3) - the game stays as without LPZ (frame gen did not work in HDR yet, and the 3rd buffer
next to the 10-bit buffers froze the console when closing the game). In SDR: allocates and maps a 4K buffer (32 MiB), puts it
in the game's table right after its own and registers count+1. Then goes on to the original stub.
State (CAVE_STATE): +0 state (2 = ready, 3 = HDR: nothing done), +4 index of the 3rd, +8 va, +0x10 phys, +0x18 rc alloc,
+0x1c rc map, +0x20 original count, +0x24 options (bit 0: experimental HDR on - adds the 3rd buffer in HDR too;
the registration attribute is the game's own, so the buffer comes out as 2:10:10:10 like its own).
(0037) +0x28 entry saved (1 = saved, 2 = given back), +0x2c the game's 2nd output flag (0xE7BBAAC), +0x30 address of the
entry, +0x40..0x5f the original entry. The game has a table of 6 buffers (0xE3BEE20): those of the main screen and, right after
(from index count), those of the 2nd video output (sceVideoOutOpen type 1, registered at 0x851e1c8 right after the main one).
The 3rd buffer goes in table[count], which with the 2nd output on is already its 1st buffer: both outputs registered OUR buffer.
Now the routine calls the registration itself and gives the original entry back before the 2nd output registers.
(0039) +0x60 memory type of the 3rd buffer: 11 in SDR, 12 in HDR (format 24). Type 12 is what gk-lzp-lsfg
(github.com/gangouskhan/gk-lzp-lsfg) and ps5-mvfg use for an extra HDR display buffer; 11 with the 10-bit buffers
was the case that froze the console when closing the game in HDR.
(0069) the game can register the display buffers again (e.g. it opens in HDR and switches to SDR with the PS5's HDR on and the
game's off): the new set came without our buffer and the PS5 dropped the flip to the generated frame (counter 60, screen
30; 4 of 30 sessions of v1.3.x, issue #67). Now every later registration adds the SAME buffer (va already mapped) and saves/
gives back the 2nd output's entry as in the 1st. +0x64 how many later registrations, +0x68 the format of the last. Assembled with clang (Intel syntax); absolute addresses (eboot at 0x400000)."""
import os, subprocess, tempfile
B = 0x400000
# (0038) the routine no longer has a fixed address: it lives at the end of the game's .eh_frame (shared/ehcave.h, idea from Kuri - LPZ),
# outside the .text caves VI-Patch uses (0x8F6BC00 was the "Gyro aim" one). It only uses absolute addresses (movabs)
# and internal jumps, so it runs anywhere; the hook call is assembled by the game patch with the real address.
STATE = B + 0xE7C6F80          # (v1.2.1) was 0xE7C7F00: other game patches (VI Patch) keep data there; idea from PR #12/#25
AUXF = B + 0xE7BBAAC           # (0037) 1 = the game opens the 2nd video output (its buffers in the table right after the screen ones)
FMT = B + 0xE7BBA94            # format of the game's display buffers: 28 SDR (8 bits), 24 HDR (10 bits)
REG2, ALLOC, MAP, DMSIZE = B + 0x8f678e0, B + 0x8f669f0, B + 0x8f66a10, B + 0x8f66a00
HOOK = B + 0x851e0d5
src = f"""
.intel_syntax noprefix
push rbp
mov rbp, rsp
push rdi
push rsi
push rdx
push rcx
push r8
push r9
sub rsp, 0x20
movabs rax, {STATE:#x}
cmp dword ptr [rax], 2
je again
cmp dword ptr [rax], 0
jne done
mov dword ptr [rax + 0x20], r8d
movabs rcx, {FMT:#x}
movzx ecx, byte ptr [rcx]
cmp ecx, 24
jne sdr
test byte ptr [rax + 0x24], 1
jnz sdr
mov dword ptr [rax], 3
jmp done
sdr:
mov dword ptr [rax], 1
movabs rax, {DMSIZE:#x}
call rax
xor edi, edi
mov rsi, rax
mov edx, 0x2000000
mov ecx, 0x200000
movabs r8, {FMT:#x}
movzx r8d, byte ptr [r8]
cmp r8d, 24
mov r8d, 11
jne 2f
mov r8d, 12
2:
movabs r9, {STATE:#x}
mov dword ptr [r9 + 0x60], r8d
lea r9, [rsp]
movabs rax, {ALLOC:#x}
call rax
movabs rdx, {STATE:#x}
mov dword ptr [rdx + 0x18], eax
test eax, eax
js done
mov qword ptr [rsp + 8], 0
lea rdi, [rsp + 8]
mov esi, 0x2000000
mov edx, 0x33
xor ecx, ecx
mov r8, qword ptr [rsp]
mov r9d, 0x200000
movabs rax, {MAP:#x}
call rax
movabs rdx, {STATE:#x}
mov dword ptr [rdx + 0x1c], eax
test eax, eax
js done
mov rax, qword ptr [rsp + 8]
mov qword ptr [rdx + 8], rax
mov rcx, qword ptr [rsp]
mov qword ptr [rdx + 0x10], rcx
addbuf:
mov rcx, qword ptr [rbp - 0x20]
mov r8d, dword ptr [rbp - 0x28]
mov dword ptr [rdx + 4], r8d
shl r8, 5
add rcx, r8
mov qword ptr [rdx + 0x30], rcx
mov r9, qword ptr [rcx]
mov qword ptr [rdx + 0x40], r9
mov r9, qword ptr [rcx + 8]
mov qword ptr [rdx + 0x48], r9
mov r9, qword ptr [rcx + 0x10]
mov qword ptr [rdx + 0x50], r9
mov r9, qword ptr [rcx + 0x18]
mov qword ptr [rdx + 0x58], r9
movabs r9, {AUXF:#x}
movzx r9d, byte ptr [r9]
mov dword ptr [rdx + 0x2c], r9d
mov dword ptr [rdx + 0x28], 1
mov qword ptr [rcx], rax
mov qword ptr [rcx + 8], 0
mov qword ptr [rcx + 0x10], 0
mov qword ptr [rcx + 0x18], 0
inc dword ptr [rbp - 0x28]
mov dword ptr [rdx], 2
jmp done
again:
mov dword ptr [rax + 0x20], r8d
inc dword ptr [rax + 0x64]
movabs rcx, {FMT:#x}
movzx ecx, byte ptr [rcx]
mov dword ptr [rax + 0x68], ecx
mov rdx, rax
mov rax, qword ptr [rdx + 8]
jmp addbuf
done:
add rsp, 0x20
pop r9
pop r8
pop rcx
pop rdx
pop rsi
pop rdi
pop rbp
sub rsp, 8
push qword ptr [rsp + 24]
push qword ptr [rsp + 24]
movabs rax, {REG2:#x}
call rax
add rsp, 24
movabs rcx, {STATE:#x}
cmp dword ptr [rcx + 0x28], 1
jne 1f
mov rdx, qword ptr [rcx + 0x30]
mov r8, qword ptr [rcx + 0x40]
mov qword ptr [rdx], r8
mov r8, qword ptr [rcx + 0x48]
mov qword ptr [rdx + 8], r8
mov r8, qword ptr [rcx + 0x50]
mov qword ptr [rdx + 0x10], r8
mov r8, qword ptr [rcx + 0x58]
mov qword ptr [rdx + 0x18], r8
mov dword ptr [rcx + 0x28], 2
1:
ret
"""
llvm = r'C:/Program Files/LLVM/bin/'
tmp = tempfile.mkdtemp()
s, o, b = (os.path.join(tmp, x) for x in ('c.s', 'c.o', 'c.bin'))
open(s, 'w').write(src)
subprocess.check_call([llvm + 'clang.exe', '-target', 'x86_64-unknown-none', '-c', s, '-o', o])
subprocess.check_call([llvm + 'llvm-objcopy.exe', '-O', 'binary', '--only-section=.text', o, b])
code = open(b, 'rb').read()
# (0037) no jmp REG2 at the end: the routine calls the registration and comes back (ret) to give back the 2nd output's entry
assert len(code) <= 0x280, len(code)   # EH_CAVE3_MAX: the frame gen blob starts at +0x280 (0069)
assert code[-1] == 0xc3, "a rotina termina em ret"
with open('cave.h', 'w', newline='\n') as f:
    f.write('#define CAVE_STATE %#xULL\n#define CAVE_HOOK %#xULL\n' % (STATE, HOOK))
    f.write('static const uint8_t CAVE_CODE[%d] = {%s};\n' % (len(code), ','.join(str(x) for x in code)))
    f.write('static const uint8_t CAVE_ORIG[5] = {0xe8, 0x06, 0x98, 0xa4, 0x00};\n')
print(len(code), 'bytes')
