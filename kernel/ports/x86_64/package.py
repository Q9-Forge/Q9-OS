"""Build the x86-64 QEMU boot stream from shared native Q9 components."""
from pathlib import Path
import json
import os
import subprocess as sp
import sys

here = Path(__file__).resolve().parent
repo = here.parents[2]
out = Path(sys.argv[1]).resolve()
sys.path.insert(0, str(repo / "tools"))
from q9build.module_format import X86_64_MODULE_SYNC, fixed_kernel, native_system_module
from q9build.elf import pack_program
from q9build.device_descriptor import build_descriptor, window_selector, BOOT_WINDOW_UNITS, REMOTE_TABS
from q9build.device_descriptor import build_block_descriptor, BLOCK_MANAGER_VOLUME, build_local_descriptor
from q9build.init_module import build_init

from q9build.bom import NETWORK_COMMANDS, check_boot, expand

sync = X86_64_MODULE_SYNC
modules = out / "modules"
modules.mkdir(exist_ok=True)
stream = bytearray()
resident = []
ssh_enabled = os.environ.get("Q9_X64_SSH") == "1"
disk_profile = os.environ.get("Q9_X64_DISK") == "1"
macpro = os.environ.get("Q9_X64_MACPRO11") == "1"
if macpro and (disk_profile or ssh_enabled):
    sys.exit("The Mac Pro first-boot profile must be built without disk or SSH options.")
ia32_bootstrap = out / "ia32_bootstrap.bin"
ia32_bootstrap.unlink(missing_ok=True)
target = "x86-64-disk" if disk_profile else "x86-64"
disk_modules = expand(target, "modules", extra=expand(target, "security") if ssh_enabled else []) if disk_profile else []
files = {}
disk_commands = expand(target, "optional_commands") if ssh_enabled else []
bt_fixture = os.environ.get("Q9_X64_TEST_BT", "")
classic_fixture = bt_fixture == "classic"
bt_fixture = bt_fixture == "1" or classic_fixture
classic_enabled = os.environ.get("Q9_X64_BT_CLASSIC") == "1"
if bt_fixture:
    if not disk_profile:
        raise ValueError("The Bluetooth QEMU fixture requires the disk profile")
    disk_modules.extend(("btfm", "btmock", "bt0"))
    disk_commands.append("btserve")
    if classic_fixture and ssh_enabled:
        disk_commands.append("btkeytest")
if classic_enabled:
    if not disk_profile or not ssh_enabled or bt_fixture:
        raise ValueError("Classic Bluetooth requires native SSH and an installed disk profile")
    disk_modules.extend(("btfm", "bt0"))
    disk_commands.append("btserve")
tpm_diag = os.environ.get("Q9_X64_TPM_DIAG") == "1"
if tpm_diag:
    if not disk_profile:
        raise ValueError("The TPM diagnostic requires the native disk profile")
    disk_modules.extend(("tpmx86", "tpm"))
    if "rawfm" not in disk_modules:
        disk_modules.append("rawfm")
    disk_commands.append("tpminfo")



def add(name, data, install=True):
    (modules / (name + ".mod")).write_bytes(data)
    if not install:
        return
    if disk_profile and (name in disk_modules or name in disk_commands):
        directory = "MODULES" if name in disk_modules else "CMDS"
        files[directory+"/"+name] = bytes(data)
    elif name in disk_commands:
        path = out/"rootfs/DD/CMDS"/name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)
    else:
        stream.extend(data)
        resident.append(name)


def extract(elf, section):
    binary = elf.with_suffix(".bin")
    sp.check_call(["llvm-objcopy", "-O", "binary", "--only-section="+section, elf, binary])
    symbols = {}
    for row in sp.check_output(["llvm-nm", "-n", elf], text=True).splitlines():
        fields = row.split()
        if len(fields) == 3:
            symbols[fields[2]] = int(fields[0], 16)
    return binary.read_bytes(), symbols


elf = out / "runtime.elf"
raw, symbols = extract(elf, ".kernel")
assert len(raw) == symbols["__bss_start"] - symbols["q9a_kernel_module"]
loader, _ = extract(elf, ".loader")
offset = symbols["__pc_loader_image"] - symbols["q9a_kernel_module"]
assert offset + len(loader) <= len(raw) - 4
raw = bytearray(raw)
raw[offset:offset + len(loader)] = loader
add("kernel", fixed_kernel(raw, symbols, sync))
sp.check_call(["llvm-objcopy", "--update-section", ".kernel="+str(modules/"kernel.mod"),
               elf, out/"sealed.elf"])
sp.check_call(["llvm-objcopy", "-O", "elf32-i386", out/"sealed.elf", out/"shell.elf"])

flags = ["clang", "--target=x86_64-none-elf", "-O2", "-ffreestanding", "-fno-builtin",
         "-ffunction-sections", "-fdata-sections", "-fno-stack-protector", "-fpie", "-fvisibility=hidden", "-fno-jump-tables",
         "-mno-red-zone", "-mgeneral-regs-only", "-Wall", "-Wextra", "-Werror",
         f"-DQ9X_MODULE_SYNC={sync}U", "-I.", "-I../x86", "-I../../native", "-I../../core",
         "-I../../../include", "-I../../../lib/q9rt/native", "-I../../../lib/q9rt"]


def build(name, kind, entry, sources, extra=(), scratch=0, install=True):
    folder = out / "objects" / name
    folder.mkdir(parents=True, exist_ok=True)
    asm = folder / "name.S"
    asm.write_text('.section .rodata.module_name,"a"\n.global q9a_module_name\n'
                   f'q9a_module_name: .asciz "{name}"\n')
    private = entry == "q9a_driver_dispatch"
    if private:
        start = here / "driver_start.S"
        sources = [*sources, repo/"kernel/core/q9k_string.c"]
    elif entry:
        start = folder / "start.S"
        start.write_text('.section .text.start,"ax"\n.global q9a_program_entry\n'
                         f'q9a_program_entry: jmp {entry}\n')
    else:
        start = here / "program_start.S"
    data_size = 4096 if not entry else 0
    if not entry:
        extra = [*extra, f"-DQ9_NATIVE_DATA_SIZE={data_size-8}"]
    if scratch:
        extra = [*extra, f"-DQ9_TOOL_PRIVATE_BYTES={scratch}"]
        data_size += scratch
    objects = []
    for i, src in enumerate([start, *sources, asm]):
        obj = folder / f"{i}.o"
        sp.check_call([flags[0], *[f for f in extra if not f.startswith("-W")], *flags[1:],
                       *[f for f in extra if f.startswith("-W")], "-c", src, "-o", obj])
        objects.append(obj)
    elf = folder / (name+".elf")
    if not entry and ((disk_profile and name in disk_commands) or not install):
        from build_ssh import private_program
        add(name, private_program(elf, objects, sync, scratch), install)
        return
    sp.check_call(["ld.lld", "-static", "--gc-sections", "--undefined=q9a_module_name", "--no-relax", "-T", "../../native/module.ld",
                   "-o", elf, *objects])
    raw, sym = extract(elf, ".image")
    if private:
        add(name, pack_program(bytearray(88)+raw, sym["q9a_module_name"], sync, 0,
                               b"", sym["__bss_end"], [], [], kind=kind, attributes=0xa000), install)
    elif entry:
        add(name, native_system_module(raw, sym, sync, kind))
    else:
        if sym["__bss_start"] != sym["__bss_end"]:
            raise ValueError(name + ": private data relocation not supported")
        add(name, pack_program(bytearray(88) + raw, sym["q9a_module_name"], sync,
                               65536, (8).to_bytes(8, "little"), data_size, [], [0]))


build("platform", 0xc01, "q9a_platform_start", ["platform_module.c"])
build("tkpc", 0xc01, "q9a_ticker_start", ["ticker_module.c"])
rtc = repo/"driver/rtc/pc_x86"
build("rtcpc", 0xc01, "q9a_rtc_start", [rtc/"native.c", rtc/"rtcpc.c"], ["-I../../paramblock"])
build("ioman", 0xc01, "q9a_ioman_start", [repo/"ioman/native/ioman.c", repo/"ioman/core/q9ioman.c"])
build("scf", 0xd01, "q9a_scf_start", [repo/"manager/scf/scf_common/native.c"])
build("sc16550", 0xe01, "q9a_16550_start", [repo/"driver/scf/sc16550/sc16550.c"],
      ['-DQ9_UART_BUS="port/uart_bus.h"', "-DQ9_UART_POLL_ONLY"])
term = json.loads((repo/"driver/scf/sc16550/desc/term.json").read_text())
term.update(port=0x3f8, irq=4, clock=1843200)
add("t0", build_descriptor(dict(term, name="t0"), sync))
drivers = repo/"driver"
dispatch = "q9a_driver_dispatch"
ahci = drivers/"block/ahci"
build("rbahci", 0xe01, dispatch, [ahci/"native.c", ahci/"ahci.c"],
      ["-I../x86/port", "-I"+str(ahci)])
fat = repo/"manager/fatfm"
build("fatfm", 0xd01, dispatch,
      [fat/file for file in ("fatfm.c", "vendor/ff.c", "vendor/ffunicode.c", "string.c")],
      ["-I"+str(fat/"service")] + (['-DQ9_FAT_ROOT="/Q9X64"'] if disk_profile else []))
volume = "dd" if disk_profile or ssh_enabled else "h0"
add(volume, build_block_descriptor(dict(name=volume, driver="rbahci", manager="fatfm",
                                      partition=BLOCK_MANAGER_VOLUME, mode=3), sync))
if disk_profile:
    for port in range(1, 4):
        name = f"h{port}"
        add(name, build_block_descriptor(dict(name=name, driver="rbahci", manager="fatfm",
                                              partition=BLOCK_MANAGER_VOLUME, mode=3, port=port), sync))
build("winman", 0xe01, dispatch, [drivers/"video/winman/winman.c"])
build("pcvideo", 0xe01, dispatch, [drivers/"scf/pc_x86/video.c"])
build("usbpc", 0xe01, dispatch, [drivers/file for file in
      ("usb/pc_x86/usbpc.c", "usb/pc_x86/uhci.c", "usb/xhci/xhci.c", "usb/host/bus.c", "input/hid.c",
       "bluetooth/usb_hci.c", "bluetooth/usb_host.c", "bluetooth/usb_register.c")])
build("scpc", 0xe01, "q9a_picns_start", [drivers/"scf/scpicns/scpicns.c"])
term.update(port=1, driver="scpc", baud=0, clock=0, irq=0,
            bindings=dict(output=dict(module="pcvideo"), mirror=dict(module="pcvideo"),
                          input=dict(module="usbpc", memory_limit=1<<32)))
add("term", build_descriptor(term, sync))
selector = window_selector(term, driver="scpc")
add("w", build_descriptor(selector, sync))
for unit in BOOT_WINDOW_UNITS:
    name = f"w{unit}"
    add(name, build_descriptor(dict(term, name=name, port=unit, bindings=selector["bindings"]), sync))
install_name = "Q9 kernel initialized on Mac Pro 1,1" if macpro else "Q9-OS/x86-64"
add("init", build_init(dict(install_name=install_name, initial_program="sysgo", parameters="", system_device="/dd",
    console="/term", processes=8, paths=64, tick_rate=100, time_slice=1, max_signals=32,
    system_priority=128, min_priority=0, max_age=0, compat=0, ticker="tkpc",
    rtc="rtcpc", ioman="ioman"), module_sync=sync))
rt = repo/"lib/q9rt"
common = [rt/"native_entry.c", rt/"q9rt_native.c"]
sys.path.insert(0, str(repo/"tools/image/common"))
from cursors import cursor_files
assets = out/"display.bin"
assets.write_bytes((drivers/"video/winman/fonts/console.fnt").read_bytes() +
                   b"".join(cursor_files().values()))
display = out/"display.S"
display.write_text('.section .rodata.display,"a"\n.global q9_display_start,q9_display_end\n'
                   f'q9_display_start: .incbin "{assets}"\nq9_display_end:\n')
tools = Path(os.environ.get("Q9_TOOLS_ROOT", repo.parent/"Q9-Tools")).resolve()
common_tools = tools/"ports/common"
sys.path.insert(0, str(common_tools))
from q9_commands import commands, programs, power_operations, warnings
manifest = commands(native=True)
utilities = programs("shared", "graphical")
if disk_profile:
    disk_commands += expand(target, "commands", tools=manifest, graphics=programs("graphical"))
build("sysgo", None, None, [repo/"cmds/sysgo/sysgo.c", *common, *([] if disk_profile else [display])],
      [*([] if disk_profile else ["-DQ9_DISKLESS_DISPLAY"])])
build("q9sh", None, None, [repo/"cmds/q9sh/q9sh.c", *common, rt/"q9param.c", repo/"kernel/core/q9k_string.c"],
      ["-DQ9SH_STACK_STATE", "-DQ9SH_Q9_RUNTIME", "-DQ9SH_NO_NATIVE_MAIN", '-DQ9SH_PLATFORM_NAME="x86-64"'])
if bt_fixture or classic_enabled or os.environ.get("Q9_X64_BT_MODULES") == "1":
    bluetooth = repo/"manager/bluetooth"
    if not classic_enabled:
        build("btserve", None, None, [repo/"cmds/btserve/btserve.c", *common], install=bt_fixture)
    build("btfm", 0xd01, dispatch,
          [bluetooth/"ioman.c", bluetooth/"hci_path.c", drivers/"bluetooth/usb_hci.c"],
          install=bt_fixture or classic_enabled)
if classic_enabled:
    from q9build.wolf import checkout
    ssl = checkout(Path(os.environ["Q9_WOLFSSL_ROOT"]))
    crypto = [ssl/"wolfcrypt/src"/(name+".c") for name in
              ("aes", "random", "sha256", "sha512", "hmac", "hash", "memory", "wc_port", "wolfmath")]
    build("btserve", None, None,
          [repo/"cmds/btclassic/btclassic.c", *common, *crypto, common_tools/"native_runtime.c",
           drivers/"input/hid.c", *(bluetooth/file for file in
            ("classic.c", "classic_hci.c", "service.c", "hog_input.c", "bonds.c", "bond_files.c", "bond_wolf.c"))],
          ["-DWOLFSSL_USER_SETTINGS", "-DQ9_NATIVE_SSH", "-D__Q9_NATIVE64__=1", "-DQ9_PLAIN_ARGUMENTS", "-Wno-error",
           "-I"+str(repo/"manager/network/ssh"), "-I"+str(ssl), "-I"+str(common_tools/"include")])
    add("bt0", build_local_descriptor("bt0", "btfm", "usbpc", sync))
if bt_fixture:
    if classic_fixture:
        protocol_sources = [bluetooth/file for file in
                            ("tests/classic_ioman_fixture.c", "classic_runtime.c", "classic_hci.c",
                             "classic_device.c", "classic.c", "service.c", "hog_input.c")]
        protocol_sources += [drivers/"input/hid.c", drivers/"bluetooth/usb_hci.c"]
    else:
        protocol_sources = [bluetooth/"tests/ioman_fixture.c", bluetooth/"nimble_device.c"]
    build("btmock", 0xe01, dispatch, [bluetooth/"device.c", bluetooth/"bonds.c", *protocol_sources])
    add("bt0", build_local_descriptor("bt0", "btfm", "btmock", sync))
    if classic_fixture and ssh_enabled:
        build("btkeytest", None, None, [bluetooth/"tests/key_consumer.c", *common])
if tpm_diag:
    tpm = drivers/"tpm"
    build("tpminfo", None, None, [repo/"cmds/tpminfo/tpminfo.c", *common])
    build("tpmx86", 0xe01, dispatch, [tpm/"pc.c", tpm/"tis.c"])
    add("tpm", build_local_descriptor("tpm", "rawfm", "tpmx86", sync))
build("window", None, None, [tools/utilities["window"]])
build("reboot", None, None, [tools/utilities["reboot"], *common],
      [f'-DQ9_POWER_OPERATION={power_operations()["reboot"]}'])


def utility(name):
    build(name, None, None, [tools/manifest[name]["source"], common_tools/"native_start.c",
                            common_tools/"native_runtime.c"],
          ["-I"+str(common_tools/"include"), "-D__Q9_NATIVE64__=1", f'-DQ9A_TOOL_NAME="{name}"',
           *warnings(manifest[name],"clang")], scratch=manifest[name].get("paramblock_data",0))


if disk_profile:
    from concurrent.futures import ThreadPoolExecutor
    with ThreadPoolExecutor(max_workers=4) as pool:
        list(pool.map(utility, manifest))
    # setkey arrives with the matching Q9-Tools checkout; older checkouts lack it.
    for name in [n for n in ("merge", "display", "play", "volume", "gplist", "setkey") if n in utilities]:
        build(name, None, None, [tools/utilities[name], *([rt/"q9rt_native.c"] if name=="merge" else [])])
    from q9build.device_descriptor import build_sound_descriptor
    for name in ("sndfm", "sndmix"):
        build(name, 0xd01 if name=="sndfm" else 0xe01, dispatch, [repo/"manager/sound"/(name+".c")])
    build("sndhda", 0xe01, dispatch, [drivers/"sound/hda/sndhda.c"], ["-I"+str(drivers/"sound/pc_x86")])
    add("snd", build_sound_descriptor("sndhda", sync))
else:
    for name in expand(target, "utilities") + (["echo"] if ssh_enabled else []):
        utility(name)
if disk_profile:
    from q9build import session_programs
    for name in session_programs.PROGRAMS:
        build(name, None, None, session_programs.sources(name), session_programs.options(name, "x86-64"))
net = repo/"manager/network"
build("e1000", 0xe01, dispatch, [drivers/"network/e1000/e1000.c"], ["-DQ9_NATIVE_DRIVER"])
build("netip", 0xd01, dispatch, [net/"native/path.c", *[net/"common"/file for file in
      ("module.c", "service.c", "tcp.c", "dns.c", "route.c")]], ["-I"+str(common_tools/"include")])
for name in ("net", "sock"):
    add(name, build_local_descriptor(name, "netip", "e1000", sync))
for name in expand("x86-64", "clients"):
    build(name, None, None, [net/"native/command.c", *common, repo/"kernel/core/q9k_string.c"],
          ["-DQ9_PLAIN_ARGUMENTS", f"-DQ9A_COMMAND={NETWORK_COMMANDS[name]}"])
if disk_profile:
    from q9build import net_tools
    for name in net_tools.PROGRAMS:
        source_files, session = net_tools.sources(name, tools)
        build(name, None, None, [*source_files, *net_tools.library(tools), rt/"q9rt_native.c",
                                 *([rt/"native_entry.c"] if session else [])],
              ["-DQ9_PLAIN_ARGUMENTS", f'-DQ9A_TOOL_NAME="{name}"', *net_tools.options(tools),
               *net_tools.OPTIONS.get(name, [])])
assert resident[0] == "kernel"
if ssh_enabled or tpm_diag:
    build("rawfm", 0xd01, dispatch, [repo/"manager/raw/native.c"])
if ssh_enabled:
    build("pkdvr", 0xe01, dispatch, [repo/"manager/pkman/native/device.c"])
    build("pcrng", 0xe01, dispatch, [drivers/"scf/pcrng/native.c"])
if disk_profile or ssh_enabled:
    build("sctty", 0xe01, "q9_tty_init", [repo/"manager/pkman/native/tty.c"])
if ssh_enabled:
    for name, driver in (("pty", "pkdvr"), ("rng", "pcrng")):
        add(name, build_local_descriptor(name, "rawfm", driver, sync))
    for unit in range(2):
        name = f"tty{unit}"
        add(name, build_descriptor(dict(name=name, manager="scf", driver="sctty",
            port=1+unit, irq=1, mode=3, baud=9600, clock=1, path_options="console",
            path_changes=REMOTE_TABS), sync))
    from build_ssh import build_server
    add("q9ssh", build_server(out, repo, common_tools, flags, common,
                              Path(os.environ["Q9_WOLFSSL_ROOT"]),
                              Path(os.environ["Q9_WOLFSSH_ROOT"]), sync))
    for name in expand(target,"optional_commands"):
        if name == "q9ssh":
            continue
        opts = ["-DQ9_NATIVE_SSH", "-DQ9_PLAIN_ARGUMENTS"]
        if name == "scp":
            opts.append("-DQ9_COPY")
        build(name, None, None, [net/"ssh/frontend.c", *common, repo/"kernel/core/q9k_string.c"], opts)
if disk_profile:
    from distribution import desktop, desktop_startup, stage
    from procedures import module_loads
    check_boot(target, resident[1:])
    wanted = {"CMDS/"+n for n in disk_commands} | {"MODULES/"+n for n in disk_modules}
    assert set(files) == wanted, sorted(set(files) ^ wanted)
    files.update(desktop(disk_commands))
    files["startup"] = desktop_startup(disk_commands, serial=False, before=module_loads("MODULES/"+n for n in disk_modules))
    files["SYS/q9ready"] = b"Q9ROOT1\r"
    files["q9boot"] = bytes(stream)
    stage(out/"rootfs/Q9X64",files)
else:
    check_boot(target, resident[1:], disk=volume, exec_tools=["echo"] if ssh_enabled else [],
               ssh_modules=expand(target, "secure") if ssh_enabled else [])
(out/"q9boot").write_bytes(stream)

# Keep the BIOS packaging separate from the Multiboot ELF used by QEMU.
sys.path.insert(0, str(repo/"tools/image/x86"))
from pack_usb import pack_banks

assert len(loader) <= 0x200000 and symbols["__loader_end"] <= 0x200000
assert symbols["__stack_top"] <= 0x600000 and len(stream) <= 0x100000
stub = out/"usb_entry.o"
sp.check_call(["clang", "--target=i386-unknown-none-elf", "-c", "usb_entry.S",
               *(["-DQ9_SATA_BOOT"] if disk_profile else []),
               f'-DENTRY_PC={symbols["start"]}', f'-DLOADER_END={symbols["__loader_end"]}',
               f'-DSTACK_TOP={symbols["__stack_top"]}', f"-DLOADER_BYTES={len(loader)}",
               f"-DKERNEL_BYTES={len(raw)}", "-o", stub])
objects = [stub]
link = ["-Ttext=0x200000"]
if disk_profile:
    link = ["-T", "disk_boot.ld"]
    for source in (here/"disk_boot.c", here.parent/"x86/q9boot/sata.c", ahci/"ahci.c",
                   fat/"vendor/ff.c", fat/"string.c", repo/"kernel/core/q9k_string.c"):
        obj = out/("bios_"+source.stem+".o")
        sp.check_call(["clang", "--target=i386-none-elf", "-Oz", "-ffreestanding",
            "-fno-builtin", "-fno-pic", "-fno-stack-protector", "-mgeneral-regs-only",
            "-ffunction-sections", "-fdata-sections", "-I../x86", "-I../x86/port",
            "-I../../core", "-I../../../include", "-I"+str(ahci), "-I"+str(fat/"service"),
            "-I"+str(fat/"vendor"), "-include", "../x86/q9boot/fat_readonly.h",
            f"-DQ9X_MODULE_SYNC={sync}U", '-DQ9_BOOT_DIRECTORY="Q9X64/"',
            "-c", source, "-o", obj])
        objects.append(obj)
sp.check_call(["ld.lld", "-m", "elf_i386", "--oformat=binary", "--image-base=0",
               "--gc-sections", *link, "-o", out/"usb_entry.bin", *objects])
stage = (out/"usb_entry.bin").read_bytes()
assert len(stage) <= 65536
payload = bytearray(stage.ljust(65536, b"\0") + (b"" if disk_profile else loader).ljust(0x200000, b"\0") + stream)
pack_banks(out, 0x200000, payload, video=True, high_ram=True)
if macpro:
    ia32_bootstrap.write_bytes(loader)
