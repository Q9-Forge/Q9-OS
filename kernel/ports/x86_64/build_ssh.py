"""Optional native SSH runtime from pinned local sources."""
from pathlib import Path
import subprocess as sp
from q9build.elf import ELF64, pack_program
from q9build.wolf import ssh_program_sources


def build_server(out, root, port, flags, common, ssl, ssh, sync):
    folder = out/'objects/q9ssh'
    folder.mkdir(parents=True, exist_ok=True)
    name = folder/'name.S'
    name.write_text('.section .rodata.module_name,"a"\n.global q9a_module_name\n'
                    'q9a_module_name: .asciz "q9ssh"\n')
    opts = [*flags, '-Oz', '-Wno-error', '-Wno-unused-parameter',
            '-DWOLFSSL_USER_SETTINGS', '-DQ9_NATIVE_SSH', '-DQ9_WOLFSSH_CLIENT',
            '-DQ9_PLAIN_ARGUMENTS', '-DQ9_NATIVE_DATA_SIZE=4088']
    opts += ['-I'+str(p) for p in (root/'manager/network/ssh', ssl, ssh, port/'include')]
    objects = []
    for i, source in enumerate([Path('program_start.S'), *common, *ssh_program_sources(root, ssl, ssh),
                                port/'native_runtime.c', name]):
        obj = folder/f'{i}.o'
        extra = ['-D__Q9_NATIVE64__=1','-I'+str(port/'include')] if source.parent == port else []
        sp.check_call([opts[0], *extra, *opts[1:], '-c', source, '-o', obj])
        objects.append(obj)
    return private_program(folder/'q9ssh.elf', objects, sync)


def private_program(elf, objects, sync, scratch=0):
    # IDREF carries static pointers. Relative references need no fixups.
    sp.check_call(['ld.lld', '-static', '--gc-sections', '--undefined=q9a_module_name',
                   f'--defsym=__scratch={scratch}', '--emit-relocs', '--no-relax', '-T', Path(__file__).with_name('private.ld'), '-o', elf, *objects])
    image = ELF64(elf.read_bytes(), 62)
    data = image.by_name['.data']
    bias = data[3]
    code = bytearray(bias)
    text = image.by_name['.image']
    assert text[3] == 88 and not image.by_name.get('.got')
    code[88:88+text[5]] = image.bytes(text)
    refs = [bias]
    for section, addr, kind, _, _ in image.relocations():
        if kind in (2, 4):  # PC32, PLT32
            continue
        if kind != 1 or section != '.data' or addr % 8:
            raise ValueError(f'unsupported relocation {kind} in {section} at {addr:#x}')
        refs.append(addr)
    symbols = {row[2]:int(row[0],16) for line in sp.check_output(['llvm-nm',elf],text=True).splitlines()
               if len(row:=line.split()) == 3}
    assert symbols['q9a_program_entry'] == 88
    return pack_program(code, symbols['q9a_module_name'], sync, 65536, image.bytes(data),
                        symbols['__bss_end'], [], refs, data_bias=bias, data_offset=bias)
