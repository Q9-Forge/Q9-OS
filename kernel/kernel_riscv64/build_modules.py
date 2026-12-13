#!/usr/bin/env python3
"""Build the small RV64 QEMU virt module set using Q9's common module ABI."""
from pathlib import Path
import json
import os
import struct
import subprocess
import sys

here = Path(__file__).resolve().parent
repo = here.parents[1]
out = Path(sys.argv[1]).resolve()
sys.path.insert(0, str(repo / "kernel"))
from kernel_common.module_format import FORMAT_REVISION, RISCV_MODULE_SYNC, seal
from kernel_common.device_descriptor import build_descriptor, build_remote_descriptor
from kernel_common.init_module import build_init
from shared_program import build_program

cc = os.environ.get("Q9R_CC", "riscv64-unknown-elf-gcc")
ld = os.environ.get("Q9R_LD", "riscv64-unknown-elf-ld")
objcopy = os.environ.get("Q9R_OBJCOPY", "riscv64-unknown-elf-objcopy")
nm = os.environ.get("Q9R_NM", "riscv64-unknown-elf-nm")
flags = ["-march=rv64ima_zicsr_zifencei", "-mabi=lp64", "-mcmodel=medany",
         "-mno-relax", "-std=c11", "-O2", "-ffreestanding", "-fno-builtin",
         "-msmall-data-limit=0", "-ffixed-gp",
         "-fno-stack-protector", "-fno-pic", "-fno-pie", "-fvisibility=hidden",
         "-fno-jump-tables", "-Wall", "-Wextra", "-Werror",
         "-Wno-misleading-indentation", f"-DQ9X_MODULE_SYNC={RISCV_MODULE_SYNC:#x}U",
         "-I"+str(repo/"include"), "-I"+str(repo/"kernel/kernel_common"),
         "-I"+str(here), "-I"+str(repo/"kernel/kernel_common/native")]
program_flags = [*flags, "-fpie", "-ffixed-s11", "-DQ9A_RISCV64"]
modules = out / "modules"
modules.mkdir(parents=True, exist_ok=True)
groups = [
    ("platform", "c", "system", "q9a_platform_start",
     [here/"platform_module.c"], "platform"),
    ("tkvirt", "c", "system", "q9a_ticker_start",
     [here/"ticker_module.c"], "ticker"),
    ("ioman", "c", "system", "q9a_ioman_start",
     [repo/"ioman/ioman_common/native/ioman.c", repo/"ioman/ioman_68k/q9ioman.c"], "ioman"),
    ("scf", "c", "fileman", "q9a_scf_start",
     [repo/"manager/scf/scf_common/native.c"], "scf"),
    ("sc16550", "c", "driver", "q9a_16550_start",
     [repo/"driver/scf/sc16550/sc16550.c"], "sc16550"),
    ("rfm", "c", "fileman", "q9a_rfm_start",
     [repo/"fileman/rfm/rfm.c"], "rfm"),
    ("dwio", "c", "driver", "q9a_dwio_start",
     [repo/"driver/remote/dwio/dwio.c"], "dwio"),
]
type_code = {"system": 0x0c01, "fileman": 0x0d01, "driver": 0x0e01}
for name, language, kind, entry, sources, _ in groups:
    folder = out / "module-objects" / name
    folder.mkdir(parents=True, exist_ok=True)
    start = folder / "start.S"
    start.write_text(f'.section .text.start,"ax"\n.global q9a_program_entry\n'
                     f'q9a_program_entry:\n    j {entry}\n')
    name_asm = folder / "name.S"
    name_asm.write_text('.section .rodata.module_name,"a"\n.global q9a_module_name\n'
                        f'q9a_module_name:\n.asciz "{name}"\n')
    objects = []
    for i, source in enumerate([start, *sources, name_asm]):
        obj = folder / f"{i}.o"
        module_flags = [*flags, "-DQ9A_RISCV64"] if name == "dwio" else flags
        subprocess.run([cc, *module_flags, "-c", str(source), "-o", str(obj)], check=True)
        objects.append(str(obj))
    elf = folder / (name + ".elf")
    subprocess.run([ld, "-m", "elf64lriscv", "-static", "--no-relax",
                    "-T", str(here/"module.ld"), "-o", str(elf), *objects], check=True)
    payload_path = folder / (name + ".bin")
    subprocess.run([objcopy, "-O", "binary", "--only-section=.image", str(elf), str(payload_path)], check=True)
    payload = payload_path.read_bytes()
    symbols = {}
    for row in subprocess.check_output([nm, "-n", str(elf)], text=True).splitlines():
        columns = row.split()
        if len(columns) == 3:
            symbols[columns[2]] = int(columns[0], 16)
    if symbols["__bss_end"] != symbols["__bss_start"]:
        raise SystemExit(f"{name}: Q9 system/driver module cannot have private BSS")
    image = bytearray(0x58) + payload
    struct.pack_into("<HHI", image, 0, RISCV_MODULE_SYNC, FORMAT_REVISION, len(image))
    struct.pack_into("<I", image, 0x0c, symbols["q9a_module_name"])
    struct.pack_into("<HHHH", image, 0x10, 0x555, type_code[kind], 0xa000, 1)
    struct.pack_into("<I", image, 0x24, 0x58)
    (modules/(name+".mod")).write_bytes(seal(image))
    print(f"Built {name}.mod: {len(image)} bytes")

descriptor = json.loads((repo/"driver/scf/sc16550/desc/term.json").read_text())
(modules/"term.mod").write_bytes(build_descriptor(descriptor, RISCV_MODULE_SYNC))
print(f"Built term.mod")

remote_config_path = Path(os.environ.get("Q9R_DD_CONFIG", repo/"driver/remote/dwio/desc/dd-riscv64.json"))
remote_config = json.loads(remote_config_path.read_text())
(modules/(remote_config["name"]+".mod")).write_bytes(build_remote_descriptor(remote_config, RISCV_MODULE_SYNC))
print(f"Built {remote_config['name']}.mod remote-storage descriptor")

init = {
    "initial_program": "sysgo", "parameters": "", "system_device": "/dd",
    "console": "/term", "processes": 8, "paths": 64, "tick_rate": 100,
    "time_slice": 1, "max_signals": 32, "system_priority": 128,
    "min_priority": 0, "max_age": 0, "compat": 4,
    "ticker": "tkvirt", "rtc": "rtvirt", "ioman": "ioman"
}
(modules/"init.mod").write_bytes(build_init(init, module_sync=RISCV_MODULE_SYNC))
print("Built init.mod")

def build_program_module(name, source):
    folder = out / "module-objects" / name
    folder.mkdir(parents=True, exist_ok=True)
    name_asm = folder / "name.S"
    name_asm.write_text('.section .rodata.module_name,"a"\n.global q9a_module_name\n'
                        f'q9a_module_name:\n.asciz "{name}"\n')
    objects = []
    for obj_name, src in (("start.o", here/"program_start.S"),
                          (name+".o", source), ("name.o", name_asm)):
        obj = folder/obj_name
        subprocess.run([cc, *program_flags, "-c", str(src), "-o", str(obj)], check=True)
        objects.append(str(obj))
    elf = folder/(name+".elf")
    subprocess.run([ld, "-m", "elf64lriscv", "-static", "--no-relax", "--emit-relocs",
                    "-T", str(here/"program.ld"), "-o", str(elf), *objects], check=True)
    module = build_program(elf.read_bytes(), name, module_sync=RISCV_MODULE_SYNC)
    (modules/(name+".mod")).write_bytes(module)
    print(f"Built {name}.mod: {len(module)} bytes")

def build_native_shared_program(name, source, entry_source, banner=None, defines=()):
    folder=out/"module-objects"/name
    folder.mkdir(parents=True,exist_ok=True)
    sources=[("start.o",here/"program_start.S",[]),
             (name+".o",source,list(defines)),
             ("entry.o",entry_source,[]),
             ("runtime.o",repo/"kernel/kernel_common/native/programs/q9rt_native.c",[])]
    objects=[]
    for obj_name,src,extra in sources:
        obj=folder/obj_name
        command=[cc,*program_flags,*extra,"-I"+str(here.parents[0]/"kernel_common/native"),
                 "-I"+str(repo/"include"),"-I"+str(repo/"cmds/common"),"-c",str(src),"-o",str(obj)]
        if src == source and banner:
            command.insert(len(command)-4, '-DQ9_SYSTEM_BANNER="Q9 Operating System\\r\\nRV64"')
        subprocess.run(command,check=True)
        objects.append(str(obj))
    name_asm=folder/"name.S"
    name_asm.write_text('.section .rodata.module_name,"a"\n.global q9a_module_name\n'
                        f'q9a_module_name:\n.asciz "{name}"\n')
    name_obj=folder/"name.o"
    subprocess.run([cc,*program_flags,"-c",str(name_asm),"-o",str(name_obj)],check=True)
    objects.append(str(name_obj))
    elf=folder/(name+".elf")
    subprocess.run([ld,"-m","elf64lriscv","-static","--no-relax","--emit-relocs",
                    "-T",str(here/"program.ld"),"-o",str(elf),*objects],check=True)
    module=build_program(elf.read_bytes(),name,module_sync=RISCV_MODULE_SYNC)
    (modules/(name+".mod")).write_bytes(module)
    print(f"Built {name}.mod (shared command): {len(module)} bytes")

build_native_shared_program("sysgo",repo/"cmds/common/sysgo.c",
                            repo/"kernel/kernel_common/native/programs/sysgo_entry.c",
                            banner=True)

def build_shared_shell():
    name="q9sh"
    folder=out/"module-objects"/name
    folder.mkdir(parents=True,exist_ok=True)
    sources=[("start.o",here/"program_start.S",[]),
             ("q9sh.o",repo/"cmds/q9sh/q9sh.c",
              ["-DQ9SH_Q9_RUNTIME","-DQ9SH_NO_NATIVE_MAIN",'-DQ9SH_PLATFORM_NAME="RV64"']),
             ("entry.o",repo/"kernel/kernel_common/native/programs/q9sh_entry.c",[]),
             ("runtime.o",repo/"kernel/kernel_common/native/programs/q9rt_native.c",[]),
             ("param.o",repo/"cmds/lib/q9param.c",[])]
    objects=[]
    for obj_name,source,defines in sources:
        obj=folder/obj_name
        subprocess.run([cc,*program_flags,*defines,"-I"+str(repo/"cmds/lib"),
                        "-c",str(source),"-o",str(obj)],check=True)
        objects.append(str(obj))
    name_asm=folder/"name.S"
    name_asm.write_text('.section .rodata.module_name,"a"\n.global q9a_module_name\n'
                        'q9a_module_name:\n.asciz "q9sh"\n')
    name_obj=folder/"name.o"
    subprocess.run([cc,*program_flags,"-c",str(name_asm),"-o",str(name_obj)],check=True)
    objects.append(str(name_obj))
    elf=folder/"q9sh.elf"
    subprocess.run([ld,"-m","elf64lriscv","-static","--no-relax","--emit-relocs",
                    "-T",str(here/"program.ld"),"-o",str(elf),*objects],check=True)
    module=build_program(elf.read_bytes(),name,module_sync=RISCV_MODULE_SYNC)
    (modules/(name+".mod")).write_bytes(module)
    print(f"Built q9sh.mod (shared shell): {len(module)} bytes")

build_shared_shell()

# Q9 Tools keeps command code and its RISC-V syscall runtime in the shared
# sources. Its ARM64 command manifest describes the same Q9A service surface;
# the RISC-V entry/runtime supply the architecture-specific ecall boundary.
tools_root = Path(os.environ.get("Q9_TOOLS_ROOT", repo.parent/"Q9-Tools")).resolve()
tool_manifest = json.loads((tools_root/"ports/arm64/commands.json").read_text())
tool_include = ["-I"+str(tools_root/"ports/riscv64"),
                "-I"+str(tools_root/"ports/common/include"),
                "-I"+str(tools_root/"ports/arm64/include"),
                "-I"+str(repo/"include"), "-I"+str(here), "-I"+str(repo/"kernel/kernel_common/native")]
tool_runtime_source = tools_root/"ports/riscv64/runtime.c"
tool_start_source = tools_root/"ports/riscv64/start.c"
tool_names = []
for name, metadata in tool_manifest.items():
    folder=out/"module-objects"/name
    folder.mkdir(parents=True,exist_ok=True)
    objects=[]
    source=tools_root/metadata["source"]
    command_defines=["-D__Q9_ARM64__=1"]
    if name=="ident": command_defines.append("-DQ9_IDENT_RISCV64=1")
    sources=[("start.o",here/"program_start.S",[]),
             ("command.o",source,command_defines),
             ("entry.o",tool_start_source,["-D__Q9_ARM64__=1",'-DQ9A_TOOL_NAME="'+name+'"']),
             ("runtime.o",tool_runtime_source,["-D__Q9_ARM64__=1"])]
    for obj_name,src,defines in sources:
        obj=folder/obj_name
        warning_flags=["-Wno-maybe-uninitialized"] if name=="iso2kr" else []
        subprocess.run([cc,*tool_include,*program_flags,*defines,*warning_flags,"-c",str(src),"-o",str(obj)],check=True)
        objects.append(str(obj))
    name_asm=folder/"name.S"
    name_asm.write_text('.section .rodata.module_name,"a"\n.global q9a_module_name\n'
                        f'q9a_module_name:\n.asciz "{name}"\n')
    name_obj=folder/"name.o"
    subprocess.run([cc,*program_flags,"-c",str(name_asm),"-o",str(name_obj)],check=True)
    objects.append(str(name_obj))
    elf=folder/(name+".elf")
    subprocess.run([ld,"-m","elf64lriscv","-static","--no-relax","--emit-relocs",
                    "-T",str(here/"program.ld"),"-o",str(elf),*objects],check=True)
    module=build_program(elf.read_bytes(),name,stack_size=metadata.get("stack",16384),
                         module_sync=RISCV_MODULE_SYNC)
    (modules/(name+".mod")).write_bytes(module)
    tool_names.append(name)
    print(f"Built {name}.mod Q9-Tools command: {len(module)} bytes")

from system_image import stage
stage(out,["q9sh",*tool_names])

boot_order = ["platform", "tkvirt", "init", "ioman", "scf", "sc16550", "term",
              "rfm", "dwio", remote_config["name"], "sysgo"]
assembly = ['.section .rodata.bootmodules,"a"']
for name in boot_order:
    module = modules/(name+".mod")
    assembly += [".balign 4096", f"module_{name}:", f'.incbin "{module}"',
                 f"module_{name}_end:"]
assembly += [".balign 8", ".global q9boot_modules", "q9boot_modules:"]
for name in boot_order:
    assembly.append(f".quad module_{name}, module_{name}_end, 0xa647")
(out/"bootmodules.S").write_text("\n".join(assembly)+"\n")
(out/"bootmodules.json").write_text(json.dumps(boot_order, indent=2)+"\n")
