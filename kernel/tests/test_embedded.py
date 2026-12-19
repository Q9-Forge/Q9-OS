"""Boot a resident first program without any I/O or filesystem modules."""
from pathlib import Path
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]/'tools'))
from q9build.init_module import build_init
from q9build.module_format import X86_64_MODULE_SYNC


def run_embedded(out):
    image = out/'q9boot'
    boot = image.read_bytes()
    kernel = boot[:int.from_bytes(boot[4:8],'little')]
    sync = int.from_bytes(kernel[:2],'little')
    native = sync == X86_64_MODULE_SYNC
    if native:
        loader = out/'shell.elf'
        emulator = 'qemu-system-x86_64'
        platform = (out/'modules/platform.mod').read_bytes() + (out/'modules/tkpc.mod').read_bytes()
        program = (out/'modules/reboot.mod').read_bytes()
    else:
        loader = out/'q9boot.elf'
        emulator = 'qemu-system-i386'
        platform = (out/'cfg/platform').read_bytes()
        program = (out/'cmds/reboot').read_bytes()
    config = build_init(dict(initial_program='reboot', ticker='tkpc', compat=4,
                             ioman='', console='', system_device='', paths=0),
                        module_sync=sync)
    with tempfile.TemporaryDirectory() as work:
        stream = Path(work)/'q9boot'
        stream.write_bytes(kernel + platform + config + program)
        result = subprocess.run([emulator,'-cpu','max','-m','128',
            '-kernel',loader,'-initrd',stream,'-nodefaults','-display','none',
            '-nic','none','-serial','stdio','-no-reboot'], capture_output=True, timeout=10)
        assert result.returncode == 0 and result.stdout.strip() == (b'Rebooting.' if native else b''), result
        print('PASS', emulator, 'pathless resident first program without IOMan')


if __name__ == '__main__':
    run_embedded(Path(sys.argv[1]))
