#!/usr/bin/env python3
"""Builds fixes.json: the byte patches for five bugs in libndk_translation 37.2 r08.

Run it on the untouched binaries (it needs objdump):

    gen_fixes.py vendor/pc-ndk-local/system/lib64 > fixes.json

Fix 1, narrow-return: the JNI and proxy trampolines store a jboolean/jbyte/jchar/jshort (or a C
bool/uint8/int16/uint16) result with a 1- or 2-byte store into the guest's x0 slot, so bits 8..63
(or 16..63) keep the JNIEnv* the guest passed in x0. Each store is replaced by a short jump into
the int3 padding between functions, where a cave extends the value to 64 bits (zero-extension for
unsigned types, sign-extension for jbyte/jshort/GLshort), stores all of x0 and jumps back. When no
padding is within reach of a rel8 jump, a rel32 detour also carries the instructions it overwrote.

Fix 2, shrl-fold: x86_64::InsnFolding::NewInsnFromTwoImmediatesOperation folds a 32-bit SHRL of two
constants as uint32(imm1 >> n) instead of uint32(imm1) >> n. One 64-bit shr becomes a 32-bit one.

Fix 3, vfork-thread-map: CloneGuestThread leaves a guest vfork() child (popen, posix_spawn) in
GuestThreadMap after its execve, and a new thread that later gets the same pid aborts in
GuestThreadMap::InsertThread. After clone() returns for a CLONE_VFORK clone, a cave removes the
child's entry and destroys its GuestThread (build_vfork_thread_map).

Fix 4, guest-seccomp: the guest seccomp syscall went to the host with the guest's arm64 BPF filter,
which traps every x86_64 syscall (Chromium's renderer sandbox, #601), and PrctlForGuest passed
PR_SET_SECCOMP mode 2 on after rewriting jump constants. Both now fail with EINVAL, like a kernel
without CONFIG_SECCOMP, as our Berberis fork does in source (build_guest_seccomp).

Fix 5, jni-table-rewrap: ToGuestJNIEnv wraps the host JNIEnv function table only once per process.
ART switches every thread to another table when its JNI id type changes. A child zygote (the
app zygote of Chromium browsers) still has zygote's swapable ids, wraps that table while preloading,
and its children move to the pointer-id table after the fork. Guest calls into that table then hit
host code nobody wrapped and die in HandleNoExec (#601). The guard now holds the low half of the
table it wrapped, so a new table gets wrapped too (build_jni_table_rewrap).
"""
import hashlib
import json
import re
import struct
import subprocess
import sys
from pathlib import Path

BRIDGE = 'libndk_translation.so'

# JNIEnv vtable slot -> (function, extension). The trampolines of Call<T>Method and Call<T>MethodV
# go through Call<T>MethodA, so the A slots cover all three.
JNI_SLOTS = {0x58: ('IsAssignableFrom', 'z8'), 0xc0: ('IsSameObject', 'z8'),
             0x100: ('IsInstanceOf', 'z8'), 0x720: ('ExceptionCheck', 'z8')}
NARROW_TYPES = (('Boolean', 'z8'), ('Byte', 's8'), ('Char', 'z16'), ('Short', 's16'))
for first_slot, pattern in ((0x128, 'Call%sMethodA'), (0x218, 'CallNonvirtual%sMethodA'),
                            (0x3a8, 'CallStatic%sMethodA')):
    for index, (type_name, ext) in enumerate(NARROW_TYPES):
        JNI_SLOTS[first_slot + 0x18 * index + 0x10] = (pattern % type_name, ext)
for index, (type_name, ext) in enumerate(NARROW_TYPES):
    JNI_SLOTS[0x300 + 8 * index] = ('Get%sField' % type_name, ext)
    JNI_SLOTS[0x490 + 8 * index] = ('GetStatic%sField' % type_name, ext)

# Proxy functions whose narrow result is not an unsigned 8-bit type.
PROXY_EXT = {'AFont_getWeight': 'z16', 'glGetStageIndexNV': 's16'}

EXTEND = {'z8': b'\x0f\xb6\xc0',        # movzbl %al,%eax
          's8': b'\x48\x0f\xbe\xc0',    # movsbq %al,%rax
          'z16': b'\x0f\xb7\xc0',       # movzwl %ax,%eax
          's16': b'\x48\x0f\xbf\xc0'}   # movswq %ax,%rax
STORE_X0 = b'\x48\x89\x03'              # mov %rax,(%rbx)
NARROW_STORE = {8: b'\x88\x03', 16: b'\x66\x89\x03'}
NORETURN = ('__stack_chk_fail', 'abort', '__android_log_assert')

SHRL_FOLD = dict(offset=0x45945f, old='48d3ea', new='d3ea90',
                 what='InsnFolding::NewInsnFromTwoImmediatesOperation, case Shrl: shr %cl,%rdx -> shr %cl,%edx')
SHRL_FOLD_CONTEXT = (0x45945c, '80e11f48d3ea')  # and $0x1f,%cl; shr %cl,%rdx

# Fix 3, vfork-thread-map. In CloneGuestThread (CLONE_VM branch), right after clone@plt returns in
# the parent: mov %rax,%rbx; cmp $-1,%eax; je <clone failed>. %ebx still holds the clone flags
# before the mov, and the child's GuestThread* is info.thread at -0x50(%rbp).
VFORK_CLONE_CALL = 0x3c8dd5                   # call clone@plt
VFORK_HOOK = 0x3c8dda
VFORK_HOOK_OLD = '4889c383f8ff'               # mov %rax,%rbx; cmp $0xffffffff,%eax
VFORK_RESUME = 0x3c8de0                       # je 3c8e50 (clone failed), keeps its flags test
VFORK_RESUME_OLD = '746e'
VFORK_INFO_THREAD = (0x3c8ce7, '488945b0')    # mov %rax,-0x50(%rbp) after GuestThread::CreateClone
VFORK_PLT = {'GetInstance': '_ZN8berberis14GuestThreadMap11GetInstanceEv',
             'FindThread': '_ZN8berberis14GuestThreadMap10FindThreadEi',
             'RemoveThread': '_ZN8berberis14GuestThreadMap12RemoveThreadEi',
             'Destroy': '_ZN8berberis11GuestThread7DestroyEPS0_',
             'clone': 'clone'}

# Fix 4, guest-seccomp. RunGuestSyscallImpl (rdi = guest nr, rsi/rdx/rcx = arguments 1-3) sends arm64
# __NR_seccomp (277) to `mov $317,%edi; jmp <tail>`, and the tail tail-calls syscall@plt. PrctlForGuest
# tests `option == PR_SET_SECCOMP && arg2 == SECCOMP_MODE_FILTER` and then walks the filter.
SECCOMP_JUMP_TABLE = (0x7cca26, '4881ffc2010000')   # cmp $0x1c2,%rdi: the dispatch of RunGuestSyscallImpl
SECCOMP_CASE = 0x7cd129
SECCOMP_CASE_OLD = 'bf3d010000e9240900'               # mov $0x13d,%edi; jmp (first 4 bytes of rel32)
SECCOMP_TAIL = 0x7cda57                               # xor %eax,%eax; add $8,%rsp; pop %rbx; pop %rbp; jmp syscall@plt
SECCOMP_TAIL_OLD = '31c04883c4085b5de9'
PRCTL_FUNCTION = 0x7cffc0                             # PrctlForGuest
PRCTL_HOOK = 0x7cffdf
PRCTL_HOOK_OLD = '83ff160f95c0488975c84883fe020f95c108c10f85e8000000'
PRCTL_PASS = 0x7d00e0                                 # reloads the arguments and tail-calls prctl@plt
PRCTL_EPILOGUE = (0x7d00f4, '4883c4285b415c415d415e415f5d')
PRCTL_END = 0x7d000d                                  # first branch target after the test (the log path)
EINVAL = 22

JNI_FUNCTION = 0x3b0e20                               # ToGuestJNIEnv, with WrapJNIEnv inlined
JNI_GUARD = 0x83c360                                  # g_jni_env_wrapped (uint32, .bss)
JNI_HOOK = 0x3b0e4a
JNI_HOOK_OLD = '8b0510b5480085c00f85541e0000'         # mov g(%rip),%eax; test %eax,%eax; jne 3b2cac
JNI_LOAD = (0x3b0e58, '498b5d00')                     # mov 0x0(%r13),%rbx: rbx = env->functions
JNI_MAPPING = 0x3b2cac                                # lock g_jni_guard_mutex and look the env up
JNI_STORE = 0x3b2ca2
JNI_STORE_OLD = 'c705b496480001000000'                # movl $1,g(%rip), rbx still the table


def disassemble(path):
    out = subprocess.run(['objdump', '-d', '-w', str(path)], capture_output=True, text=True,
                         check=True).stdout
    insns = []
    for line in out.splitlines():
        match = re.match(r'\s+([0-9a-f]+):\t([0-9a-f ]+)\t(.*)', line)
        if match:
            size = len(match.group(2).split())
            insns.append((int(match.group(1), 16), size, re.sub(r'\s+', ' ', match.group(3).strip())))
    return insns


def find_branch_targets(insns):
    targets = set()
    for _, _, text in insns:
        match = re.match(r'(?:j\w+|call|loop\w*) ([0-9a-f]+)\b', text)
        if match:
            targets.add(int(match.group(1), 16))
    return targets


def find_padding(insns):
    """int3 runs after an instruction that never falls through: free space for caves."""
    gaps = []
    index = 1
    while index < len(insns):
        if insns[index][2] != 'int3':
            index += 1
            continue
        previous = insns[index - 1][2]
        end = index
        while end < len(insns) and insns[end][2] == 'int3':
            end += 1
        ends_flow = previous.startswith(('ret', 'jmp ', 'ud2')) or (
            previous.startswith('call ') and any(name in previous for name in NORETURN))
        if ends_flow:
            gaps.append([insns[index][0], insns[end - 1][0] + 1])
        index = end
    return gaps


def find_section(path, name):
    out = subprocess.run(['readelf', '-SW', str(path)], capture_output=True, text=True, check=True).stdout
    for match in re.finditer(r'\]\s+(\S+)\s+\S+\s+([0-9a-f]+)\s+([0-9a-f]+)\s+([0-9a-f]+)', out):
        if match.group(1) == name:
            return int(match.group(3), 16), int(match.group(4), 16)
    raise SystemExit('%s: no %s' % (path, name))


def find_function_start(data, address):
    while data[address - 1] != 0xcc:
        address -= 1
    return address


def find_proxy_name(path, data, function):
    """The proxy libraries list (name, thunk) pairs in .data.rel.ro."""
    offset, size = find_section(path, '.data.rel.ro')
    words = [struct.unpack_from('<Q', data, offset + i)[0] for i in range(0, size, 8)]
    for index, word in enumerate(words):
        if word != function:
            continue
        for near in (index - 1, index + 1):
            if 0 <= near < len(words) and 0 < words[near] < len(data):
                name = data[words[near]:data.find(b'\0', words[near])].decode(errors='replace')
                if re.fullmatch(r'[A-Za-z_]\w{2,}', name):
                    return name
    raise SystemExit('%s: no name for the thunk at %#x' % (path, function))


def find_narrow_returns(path, data, insns):
    by_address = {address: (size, text) for address, size, text in insns}
    sites = []
    for index, (address, _, text) in enumerate(insns[:-1]):
        if not text.startswith('call'):
            continue
        site, _, store = insns[index + 1]
        match = re.match(r'mov %(al|ax),\(%rbx\)$', store)
        if not match:
            continue
        width = 8 if match.group(1) == 'al' else 16
        function = find_function_start(data, site)
        prologue = [by_address[a][1] for a in sorted(by_address) if function <= a < site]
        if 'mov %rsi,%rbx' not in prologue:
            raise SystemExit('%s %#x: %%rbx is not the guest register file' % (path.name, site))
        slot = re.match(r'call \*(0x[0-9a-f]+)\(%r\w+\)$', text)
        if slot:
            name, ext = JNI_SLOTS[int(slot.group(1), 16)]
        else:
            name = find_proxy_name(path, data, function)
            ext = PROXY_EXT.get(name, 'z8')
        if (width == 8) != (ext in ('z8', 's8')):
            raise SystemExit('%s %#x: %s stores %d bits, extension %s' % (path.name, site, name, width, ext))
        sites.append(dict(site=site, width=width, name=name, ext=ext))
    return sites


def fits_rel8(distance):
    return -128 <= distance <= 127


def take(gap, size):
    start = gap[0]
    gap[0] += size
    return start


def plan_near(gaps, site, back, pieces):
    """rel8 path: everything in one gap, or one piece per gap chained by rel8 jumps."""
    nearest = sorted(gaps, key=lambda gap: abs(gap[0] - site))[:60]
    whole = b''.join(pieces)
    for gap in nearest:
        size = len(whole) + 2
        if gap[1] - gap[0] >= size and fits_rel8(gap[0] - (site + 2)) and fits_rel8(back - (gap[0] + size)):
            return [(take(gap, size), whole)]
    first, second = len(pieces[0]) + 2, len(pieces[1]) + 2
    for gap_a in nearest:
        if gap_a[1] - gap_a[0] < first or not fits_rel8(gap_a[0] - (site + 2)):
            continue
        for gap_b in nearest:
            if gap_b is gap_a or gap_b[1] - gap_b[0] < second:
                continue
            if fits_rel8(gap_b[0] - (gap_a[0] + first)) and fits_rel8(back - (gap_b[0] + second)):
                return [(take(gap_a, first), pieces[0]), (take(gap_b, second), pieces[1])]
    return None


def write_near(data, original, site, old_size, back, plan):
    patches = []
    for index, (cave, code) in enumerate(plan):
        target = plan[index + 1][0] if index + 1 < len(plan) else back
        blob = code + b'\xeb' + (target - (cave + len(code) + 2)).to_bytes(1, 'little', signed=True)
        patches.append((cave, blob))
    jump = b'\xeb' + (plan[0][0] - (site + 2)).to_bytes(1, 'little', signed=True)
    patches.append((site, jump + b'\x90' * (old_size - 2)))
    return patches


def plan_detour(gaps, targets, insns_at, site, old_size, pieces, name):
    """rel32 path: the store plus the next instructions (5 bytes or more) move into the caves."""
    moved = []
    covered = old_size
    address = site + old_size
    ends_flow = False
    while covered < 5:
        size, text = insns_at[address]
        relative = re.match(r'(?:j\w+|call|loop\w*) [0-9a-f]+\b', text)
        if address in targets or '%rip' in text or relative or text.startswith('call'):
            raise SystemExit('%s %#x: cannot move "%s"' % (name, address, text))
        moved.append((address, size))
        covered += size
        address += size
        if text.startswith('ret') or text.startswith('jmp *%'):
            ends_flow = True
            break
    return moved, covered, ends_flow


def write_detour(data, original, gaps, site, covered, chunks, ends_flow):
    tail = 0 if ends_flow else 5
    back = site + covered
    nearest = sorted(gaps, key=lambda gap: abs(gap[0] - site))
    whole = b''.join(chunks)
    single = next((gap for gap in nearest if gap[1] - gap[0] >= len(whole) + tail), None)
    pieces = [(single, whole)] if single else []
    if not single:
        used = set()
        for index, chunk in enumerate(chunks):
            need = len(chunk) + (tail if index == len(chunks) - 1 else 5)
            gap = next((g for g in nearest if id(g) not in used and g[1] - g[0] >= need), None)
            if gap is None:
                raise SystemExit('%#x: no padding left for the detour' % site)
            used.add(id(gap))
            pieces.append((gap, chunk))
    starts = [gap[0] for gap, _ in pieces]
    patches = []
    for index, (gap, chunk) in enumerate(pieces):
        last = index == len(pieces) - 1
        cave = gap[0]
        if last and ends_flow:
            blob = chunk
        else:
            target = back if last else starts[index + 1]
            blob = chunk + b'\xe9' + (target - (cave + len(chunk) + 5)).to_bytes(4, 'little', signed=True)
        take(gap, len(blob))
        patches.append((cave, blob))
    jump = b'\xe9' + (starts[0] - (site + 5)).to_bytes(4, 'little', signed=True)
    patches.append((site, jump + b'\x90' * (covered - 5)))
    return patches


def build_narrow_returns(path, data):
    original = bytes(data)
    insns = disassemble(path)
    insns_at = {address: (size, text) for address, size, text in insns}
    gaps = find_padding(insns)
    targets = find_branch_targets(insns)
    patches = []
    for site in find_narrow_returns(path, original, insns):
        address = site['site']
        old_size = len(NARROW_STORE[site['width']])
        if original[address:address + old_size] != NARROW_STORE[site['width']]:
            raise SystemExit('%s %#x: unexpected store bytes' % (path.name, address))
        pieces = [EXTEND[site['ext']], STORE_X0]
        plan = plan_near(gaps, address, address + old_size, pieces)
        if plan:
            written = write_near(data, original, address, old_size, address + old_size, plan)
        else:
            moved, covered, ends_flow = plan_detour(gaps, targets, insns_at, address, old_size, pieces,
                                                    site['name'])
            chunks = pieces + [original[a:a + s] for a, s in moved]
            written = write_detour(data, original, gaps, address, covered, chunks, ends_flow)
        what = '%s (%s) store at %#x' % (site['name'], site['ext'], address)
        for offset, blob in written:
            if offset != address and original[offset:offset + len(blob)] != b'\xcc' * len(blob):
                raise SystemExit('%s %#x: cave is not padding' % (path.name, offset))
            data[offset:offset + len(blob)] = blob
            patches.append(dict(fix='narrow-return', offset=offset, old=original[offset:offset + len(blob)].hex(),
                                new=blob.hex(), what=what if offset == address else 'cave for ' + what))
    return patches


def build_shrl_fold(data):
    start, context = SHRL_FOLD_CONTEXT
    if bytes(data[start:start + len(context) // 2]).hex() != context:
        raise SystemExit('%s: the Shrl fold is not where 37.2 r08 has it' % BRIDGE)
    offset = SHRL_FOLD['offset']
    data[offset:offset + 3] = bytes.fromhex(SHRL_FOLD['new'])
    return [dict(fix='shrl-fold', **SHRL_FOLD)]


def find_plt(insns, symbol):
    for _, _, text in insns:
        match = re.fullmatch(r'call ([0-9a-f]+) <%s@plt>' % re.escape(symbol), text)
        if match:
            return int(match.group(1), 16)
    raise SystemExit('%s: no call to %s@plt' % (BRIDGE, symbol))


def find_free_padding(insns, data, original):
    """Padding gaps, minus the bytes an earlier fix already turned into caves."""
    gaps = []
    for start, end in find_padding(insns):
        free = start
        for offset in range(start, end):
            if data[offset] != original[offset]:
                free = offset + 1
        if end - free >= 8:
            gaps.append([free, end])
    return gaps


def place_chain(gaps, near, code):
    """Lays out code over the padding gaps nearest to `near`, the pieces linked by jmp rel32.

    `code` holds (bytes, target) pairs, where target is None or the destination of the instruction's
    trailing rel32 (an address or a label name), and ('label', name) entries. Returns the
    (address, bytes) pieces; the first one is the entry."""
    # Every gap must take the longest instruction plus the jmp to the next piece.
    room = max(len(insn) for insn, _ in code if insn != 'label') + 5
    nearest = sorted((gap for gap in gaps if gap[1] - gap[0] >= room), key=lambda gap: abs(gap[0] - near))
    pieces, labels, fixups, pending = [], {}, [], []
    gap_index, cave, blob = 0, nearest[0][0], bytearray()
    for index, (insn, target) in enumerate(code):
        if insn == 'label':
            pending.append(target)
            continue
        last = index == len(code) - 1
        need = len(insn) + (0 if last else 5)
        if nearest[gap_index][1] - (cave + len(blob)) < need:
            gap_index += 1
            fixups.append((cave + len(blob) + 1, nearest[gap_index][0]))
            blob += b'\xe9\0\0\0\0'
            pieces.append((cave, blob))
            cave, blob = nearest[gap_index][0], bytearray()
        for label in pending:
            labels[label] = cave + len(blob)
        pending = []
        if target is not None:
            fixups.append((cave + len(blob) + len(insn) - 4, target))
        blob += insn
    pieces.append((cave, blob))
    image = {}
    for start, piece in pieces:
        for i, byte in enumerate(piece):
            image[start + i] = byte
    for field, target in fixups:
        address = labels[target] if isinstance(target, str) else target
        for i, byte in enumerate((address - (field + 4)).to_bytes(4, 'little', signed=True)):
            image[field + i] = byte
    return [(start, bytes(image[start + i] for i in range(len(piece)))) for start, piece in pieces]


def build_vfork_thread_map(path, data, original):
    """CloneGuestThread inserts a CLONE_VM child into the shared GuestThreadMap, and only the child's
    exit syscall removes it. A guest vfork() child (bionic arm64: clone(CLONE_VM|CLONE_VFORK|SIGCHLD)
    with a NULL stack, used by popen and posix_spawn) ends in execve or exit_group instead, so its pid
    stays in the parent's map. When the kernel hands that pid out again to a new guest thread of the
    app, InsertThread aborts with "CHECK failed: result.second".

    With CLONE_VFORK, clone() returns in the parent only after the child released the address space
    (execve or exit). The parent then removes the child's entry if it still maps to the GuestThread it
    created for the child, and destroys that GuestThread, as the failed-clone path already does."""
    insns = disassemble(path)
    insns_at = {address: (size, text) for address, size, text in insns}
    plt = {name: find_plt(insns, symbol) for name, symbol in VFORK_PLT.items()}
    if insns_at.get(VFORK_CLONE_CALL, (0, ''))[1] != 'call %x <clone@plt>' % plt['clone']:
        raise SystemExit('%s: clone@plt is not called where 37.2 r08 calls it' % BRIDGE)
    for offset, old in ((VFORK_HOOK, VFORK_HOOK_OLD), (VFORK_RESUME, VFORK_RESUME_OLD), VFORK_INFO_THREAD):
        if original[offset:offset + len(old) // 2].hex() != old:
            raise SystemExit('%s %#x: CloneGuestThread is not what 37.2 r08 has' % (BRIDGE, offset))
    if any(VFORK_HOOK < target < VFORK_RESUME for target in find_branch_targets(insns)):
        raise SystemExit('%s: a branch lands inside the CloneGuestThread hook' % BRIDGE)

    def call(name):
        return b'\xe8\0\0\0\0', plt[name]

    code = [(bytes.fromhex('f7c300400000'), None),   # test $0x4000,%ebx (CLONE_VFORK)
            (bytes.fromhex('4889c3'), None),         # mov %rax,%rbx (pid or -1)
            (b'\x0f\x84\0\0\0\0', 'done'),           # jz done
            call('GetInstance'),
            (bytes.fromhex('4889c7'), None),         # mov %rax,%rdi
            (bytes.fromhex('89de'), None),           # mov %ebx,%esi
            call('FindThread'),                      # FindThread(-1) is NULL as well
            (bytes.fromhex('483b45b0'), None),       # cmp -0x50(%rbp),%rax (info.thread)
            (b'\x0f\x85\0\0\0\0', 'done'),           # jne done (an exited child removed itself)
            call('GetInstance'),
            (bytes.fromhex('4889c7'), None),         # mov %rax,%rdi
            (bytes.fromhex('89de'), None),           # mov %ebx,%esi
            call('RemoveThread'),
            (bytes.fromhex('4889c7'), None),         # mov %rax,%rdi
            call('Destroy'),
            ('label', 'done'),
            (bytes.fromhex('83fbff'), None),         # cmp $0xffffffff,%ebx (for the je)
            (b'\xe9\0\0\0\0', VFORK_RESUME)]         # back to the original je
    caves = place_chain(find_free_padding(insns, data, original), VFORK_HOOK, code)
    hook = b'\xe9' + (caves[0][0] - (VFORK_HOOK + 5)).to_bytes(4, 'little', signed=True) + b'\x90'
    patches = []
    for offset, blob in caves + [(VFORK_HOOK, hook)]:
        if offset != VFORK_HOOK and data[offset:offset + len(blob)] != b'\xcc' * len(blob):
            raise SystemExit('%s %#x: cave is not free padding' % (BRIDGE, offset))
        data[offset:offset + len(blob)] = blob
        what = ('CloneGuestThread: after clone@plt, drop a CLONE_VFORK child from GuestThreadMap'
                if offset == VFORK_HOOK else 'cave for the CloneGuestThread vfork child cleanup')
        patches.append(dict(fix='vfork-thread-map', offset=offset, old=original[offset:offset + len(blob)].hex(),
                            new=blob.hex(), what=what))
    return patches


def build_guest_seccomp(path, data, original):
    """A guest seccomp filter is BPF built for arm64: it checks AUDIT_ARCH_AARCH64 and arm64 syscall
    numbers, but the host kernel runs it on x86_64 syscalls, the translator's own included, and kills
    the process. Strict mode would kill the translator on its next mmap. seccomp() with
    SECCOMP_SET_MODE_STRICT (0) or SECCOMP_SET_MODE_FILTER (1) and prctl(PR_SET_SECCOMP, any mode) now
    fail with EINVAL, what a kernel without CONFIG_SECCOMP returns. Chromium's sandbox then reports
    "Continuing without Seccomp-BPF" and keeps its renderer alive. Other seccomp operations
    (SECCOMP_GET_ACTION_AVAIL, SECCOMP_GET_NOTIF_SIZES) still reach the host."""
    insns = disassemble(path)
    insns_at = {address: (size, text) for address, size, text in insns}
    errno_plt = find_plt(insns, '__errno')
    checks = (SECCOMP_JUMP_TABLE, (SECCOMP_CASE, SECCOMP_CASE_OLD), (SECCOMP_TAIL, SECCOMP_TAIL_OLD),
              (PRCTL_HOOK, PRCTL_HOOK_OLD), PRCTL_EPILOGUE)
    for offset, old in checks:
        if original[offset:offset + len(old) // 2].hex() != old:
            raise SystemExit('%s %#x: the seccomp paths are not what 37.2 r08 has' % (BRIDGE, offset))
    if insns_at.get(SECCOMP_CASE + 5, (0, ''))[1] != 'jmp %x <_ZN8berberis16RunKernelSyscallEPNS_11ThreadStateE@@Base+0x10e7>' % SECCOMP_TAIL:
        raise SystemExit('%s: the seccomp case does not jump to the syscall tail' % BRIDGE)
    if not insns_at.get(PRCTL_FUNCTION + 0x1f, (0, ''))[1].startswith('cmp $0x16,%edi'):
        raise SystemExit('%s: PrctlForGuest does not test PR_SET_SECCOMP where 37.2 r08 does' % BRIDGE)
    targets = find_branch_targets(insns)
    if any(PRCTL_HOOK <= target < PRCTL_END for target in targets):
        raise SystemExit('%s: a branch lands inside the PrctlForGuest patch' % BRIDGE)
    if PRCTL_END not in targets:
        raise SystemExit('%s: PrctlForGuest is laid out differently' % BRIDGE)

    # RunGuestSyscallImpl, case __NR_seccomp. Its frame is push %rbp; push %rbx; push %rax.
    code = [(bytes.fromhex('83fe01'), None),             # cmp $1,%esi (the operation, unsigned int)
            (b'\x0f\x87\0\0\0\0', 'host'),           # ja host
            (b'\xe8\0\0\0\0', errno_plt),              # call __errno@plt
            (bytes.fromhex('c700') + EINVAL.to_bytes(4, 'little'), None),  # movl $EINVAL,(%rax)
            (bytes.fromhex('48c7c0ffffffff'), None),     # mov $-1,%rax
            (bytes.fromhex('4883c4085b5dc3'), None),     # add $8,%rsp; pop %rbx; pop %rbp; ret
            ('label', 'host'),
            (bytes.fromhex('bf3d010000'), None),         # mov $317,%edi
            (b'\xe9\0\0\0\0', SECCOMP_TAIL)]          # jmp to the syscall tail
    caves = place_chain(find_free_padding(insns, data, original), SECCOMP_CASE, code)
    hook = b'\xe9' + (caves[0][0] - (SECCOMP_CASE + 5)).to_bytes(4, 'little', signed=True) + b'\x90' * 5
    patches = []
    for offset, blob in caves + [(SECCOMP_CASE, hook)]:
        if offset != SECCOMP_CASE and data[offset:offset + len(blob)] != b'\xcc' * len(blob):
            raise SystemExit('%s %#x: cave is not free padding' % (BRIDGE, offset))
        data[offset:offset + len(blob)] = blob
        what = ('RunGuestSyscallImpl: guest seccomp SET_MODE_STRICT/FILTER fails with EINVAL'
                if offset == SECCOMP_CASE else 'cave for the guest seccomp EINVAL')
        patches.append(dict(fix='guest-seccomp', offset=offset, old=original[offset:offset + len(blob)].hex(),
                            new=blob.hex(), what=what))

    # PrctlForGuest: the filter walk after the PR_SET_SECCOMP test becomes "fail with EINVAL". The
    # store of arg2 stays first, since the pass-through path reloads it.
    errno_call = PRCTL_HOOK + 4 + 3 + 6
    blob = (bytes.fromhex('488975c8')                            # mov %rsi,-0x38(%rbp)
            + bytes.fromhex('83ff16')                            # cmp $PR_SET_SECCOMP,%edi
            + b'\x0f\x85' + (PRCTL_PASS - (PRCTL_HOOK + 13)).to_bytes(4, 'little', signed=True)  # jne pass
            + b'\xe8' + (errno_plt - (errno_call + 5)).to_bytes(4, 'little', signed=True)        # call __errno
            + bytes.fromhex('c700') + EINVAL.to_bytes(4, 'little')                               # movl $22,(%rax)
            + bytes.fromhex('b8ffffffff')                        # mov $-1,%eax
            + bytes.fromhex(PRCTL_EPILOGUE[1]) + b'\xc3')       # add $0x28,%rsp; pop x6; ret
    if PRCTL_HOOK + len(blob) > PRCTL_END:
        raise SystemExit('%s: the PrctlForGuest patch does not fit' % BRIDGE)
    data[PRCTL_HOOK:PRCTL_HOOK + len(blob)] = blob
    patches.append(dict(fix='guest-seccomp', offset=PRCTL_HOOK, old=original[PRCTL_HOOK:PRCTL_HOOK + len(blob)].hex(),
                        new=blob.hex(), what='PrctlForGuest: PR_SET_SECCOMP fails with EINVAL'))
    return patches


def build_jni_table_rewrap(path, data, original):
    """ToGuestJNIEnv wraps the functions of the first host JNIEnv table it sees and sets
    g_jni_env_wrapped to 1. ART points every JNIEnv to another table when the JNI id type changes
    (Runtime::SetJniIdType -> JNIEnvExt::ResetFunctionTable) or CheckJNI is turned on. Zygote runs
    with swapable ids (JNI<true> table) and InitNonZygoteOrPostFork moves apps to pointer ids
    (JNI<false> table), but returns early for a child zygote. Chromium's app zygote loads the browser
    library in its preload, so the translator wraps the JNI<true> table there, and the isolated
    renderers it forks call JNI<false> functions that were never wrapped: HandleNoExec raises SIGSEGV
    at art::JNI<false>::NewStringUTF.

    The guard keeps (table + 1) truncated to 32 bits instead of 1. A table is 8-byte aligned, so the
    value is odd and never the initial 0. ToGuestJNIEnv wraps again whenever the table differs from
    the last one it wrapped. Wrapping an entry again only replaces its trampoline."""
    insns = disassemble(path)
    insns_at = {address: (size, text) for address, size, text in insns}
    for offset, old in ((JNI_HOOK, JNI_HOOK_OLD), JNI_LOAD, (JNI_STORE, JNI_STORE_OLD)):
        if original[offset:offset + len(old) // 2].hex() != old:
            raise SystemExit('%s %#x: ToGuestJNIEnv is not what 37.2 r08 has' % (BRIDGE, offset))
    guard_uses = [address for address, size, text in insns if '# %x ' % JNI_GUARD in text + ' ']
    if guard_uses != [JNI_HOOK, JNI_STORE]:
        raise SystemExit('%s: g_jni_env_wrapped is used at %s' % (BRIDGE, [hex(a) for a in guard_uses]))
    if not insns_at.get(JNI_HOOK + 8, (0, ''))[1].startswith('jne %x ' % JNI_MAPPING):
        raise SystemExit('%s: the wrapped case does not skip to the mapping lookup' % BRIDGE)
    targets = find_branch_targets(insns)
    if any(JNI_HOOK < target <= JNI_LOAD[0] or JNI_STORE < target < JNI_MAPPING for target in targets):
        raise SystemExit('%s: a branch lands inside the ToGuestJNIEnv patch' % BRIDGE)
    if JNI_FUNCTION not in insns_at or insns_at[JNI_FUNCTION][1] != 'push %rbp':
        raise SystemExit('%s: ToGuestJNIEnv does not start where 37.2 r08 has it' % BRIDGE)

    # r13 is the host JNIEnv*. eax is free here, as it was in the original test.
    code = [(bytes.fromhex('498b4500'), None),           # mov 0x0(%r13),%rax (env->functions)
            (bytes.fromhex('8d4001'), None),             # lea 0x1(%rax),%eax
            (b'\x39\x05\0\0\0\0', JNI_GUARD),          # cmp %eax,g(%rip)
            (b'\x0f\x84\0\0\0\0', JNI_MAPPING),        # je: this table is wrapped
            (b'\xe9\0\0\0\0', JNI_LOAD[0])]            # wrap it: back to mov 0x0(%r13),%rbx
    caves = place_chain(find_free_padding(insns, data, original), JNI_HOOK, code)
    hook = b'\xe9' + (caves[0][0] - (JNI_HOOK + 5)).to_bytes(4, 'little', signed=True)
    hook += b'\x90' * (len(JNI_HOOK_OLD) // 2 - len(hook))
    store_field = JNI_STORE + 3 + 2
    store = (bytes.fromhex('8d4301')                             # lea 0x1(%rbx),%eax
             + b'\x89\x05' + (JNI_GUARD - (store_field + 4)).to_bytes(4, 'little', signed=True)  # mov %eax,g(%rip)
             + b'\x90')
    if len(store) != len(JNI_STORE_OLD) // 2:
        raise SystemExit('%s: the guard store does not fit' % BRIDGE)
    patches = []
    for offset, blob in caves + [(JNI_HOOK, hook), (JNI_STORE, store)]:
        if offset not in (JNI_HOOK, JNI_STORE) and data[offset:offset + len(blob)] != b'\xcc' * len(blob):
            raise SystemExit('%s %#x: cave is not free padding' % (BRIDGE, offset))
        data[offset:offset + len(blob)] = blob
        what = {JNI_HOOK: 'ToGuestJNIEnv: wrap again when env->functions is not the table last wrapped',
                JNI_STORE: 'ToGuestJNIEnv: remember the wrapped table (low half + 1) instead of 1'}.get(
                    offset, 'cave for the JNIEnv table check')
        patches.append(dict(fix='jni-table-rewrap', offset=offset, old=original[offset:offset + len(blob)].hex(),
                            new=blob.hex(), what=what))
    return patches


def main():
    folder = Path(sys.argv[1])
    table = {}
    for path in sorted(folder.glob('*.so')):
        original = path.read_bytes()
        data = bytearray(original)
        patches = build_narrow_returns(path, data)
        if path.name == BRIDGE:
            patches += build_shrl_fold(data)
            patches += build_vfork_thread_map(path, data, original)
            patches += build_guest_seccomp(path, data, original)
            patches += build_jni_table_rewrap(path, data, original)
        if not patches:
            continue
        table[path.name] = dict(sha256_in=hashlib.sha256(original).hexdigest(),
                                sha256_out=hashlib.sha256(data).hexdigest(),
                                patches=sorted(patches, key=lambda patch: patch['offset']))
    json.dump(table, sys.stdout, indent=1)
    sys.stdout.write('\n')


if __name__ == '__main__':
    main()
