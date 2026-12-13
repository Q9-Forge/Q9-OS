#!/usr/bin/env python3
"""Execute identical kernel bytes at the Pi and virt physical load addresses.

Uses the test variant's semihosting completion after module/allocator checks.
No native hardware drivers are initialized by this test.
"""
from pathlib import Path
import os
import shutil
import subprocess
import sys
import tempfile

here=Path(__file__).resolve().parents[2]
build=Path(sys.argv[1]).resolve()
cc=os.environ.get('Q9A_CC') or subprocess.check_output(['xcrun','--find','clang'],text=True).strip()
qemu=shutil.which('qemu-system-aarch64') or '/opt/homebrew/bin/qemu-system-aarch64'
stream=(build/'q9boot').read_bytes()
with tempfile.TemporaryDirectory(prefix='q9-relocation-') as tmp:
    out=Path(tmp)
    for board,base,uart,machine in [('virt',0x40000000,0x09000000,'virt,gic-version=2'),
                                    ('pi400',0,0xfe201000,'raspi4b')]:
        flags=['--target=aarch64-none-elf','-mcpu=cortex-a72','-O2','-ffreestanding','-fno-builtin',
               '-mgeneral-regs-only','-I'+str(here),'-I'+str(here.parents[1]/'native'),'-I'+str(here.parents[1]/'core')]
        if board=='pi400': flags+=['-DQ9A_BOARD_PI400=1']
        source=out/'handoff.c'
        source.write_text('''
#include "boot_info.h"
static struct q9a_boot_environment env;
static void early(unsigned char ch) {
    while(*(volatile unsigned *)(uintptr_t)(UART+0x18)&(1U<<5)) {}
    *(volatile unsigned *)(uintptr_t)UART=ch;
}
void q9boot_main(const void *tree) {
    (void)tree;
    struct q9a_boot_info info={Q9A_BOOT_FILE_MAGIC,LENGTH,(const void *)(BASE+0x800000),early};
    env=(struct q9a_boot_environment){.magic=Q9A_BOOT_ENV_MAGIC,.abi=Q9A_BOOT_ENV_ABI,.size=sizeof(env),
        .loader_start=BASE+0x80000,.loader_end=BASE+0x100000,
        .module_start=BASE+0x100000,.module_size=0x100000,
        .stream_start=BASE+0x800000,.stream_size=LENGTH};
    q9_boot_memory_init(&env.memory);
    q9_boot_memory_add(&env.memory,0,BASE+0x1000000,0,0x3000000,Q9_BOOT_RAM_BYTE,0);
    MALFORMED
    ((void (*)(const struct q9a_boot_info *,const struct q9a_boot_environment *))(BASE+0x200800))(&info,&env);
    for(;;) __asm__ volatile("wfe");
}
'''.replace('UART',hex(uart)).replace('BASE',hex(base)+'UL').replace('LENGTH',str(len(stream))))
        original=source.read_text()
        for name,malformed,corrupt in [('valid','',False),('bad-crc','',True),
            ('foreign-boot-abi','env.abi++;',False),
            ('overlapping-memory',f'env.memory[0].start={hex(base+0x200000)};',False)]:
            source.write_text(original.replace('MALFORMED',malformed))
            objects=[]
            for src in [here/'boot/entry.S',source,here.parents[1]/'core/q9k_string.c']:
                obj=out/(src.stem+'.o');objects.append(str(obj))
                subprocess.run([cc,*flags,'-c',str(src),'-o',str(obj)],check=True)
            script=out/'boot.ld'
            script.write_text((here/'boot/boot.ld').read_text().replace('0x40100000',hex(base+0x80000)).replace('0x40300000',hex(base+0x100000)))
            elf=out/'loader.elf'
            subprocess.run(['ld.lld','-m','aarch64elf','-T',str(script),'-o',str(elf),*objects],check=True)
            image=out/'loader.img'
            subprocess.run(['llvm-objcopy','-O','binary',str(elf),str(image)],check=True)
            data=bytearray(stream)
            if corrupt: data[-8]^=1
            raw=out/'q9boot';raw.write_bytes(data)
            command=[qemu,'-M',machine,'-display','none','-serial','stdio','-monitor','none',
                '-semihosting-config','enable=on,target=native','-kernel',str(image if board=='pi400' else elf),
                '-device',f'loader,file={raw},addr={hex(base+0x200000)},force-raw=on',
                '-device',f'loader,file={raw},addr={hex(base+0x800000)},force-raw=on']
            if board=='virt': command+=['-cpu','cortex-a72','-m','128M']
            result=subprocess.run(command,stdout=subprocess.PIPE,stderr=subprocess.STDOUT,timeout=15)
            success=name=='valid'
            assert result.returncode==(0 if success else 1),(board,name,result.returncode,result.stdout)
            if success: assert b'BOOTSTRAP PASS' in result.stdout,result.stdout
            print(board+' '+name+': passed')
print('Identical kernel bytes passed relocation and boot-contract checks on both QEMU machines.')
