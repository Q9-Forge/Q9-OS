"""Exercise the PC USB image through the QEMU xHCI and VBE devices."""
from pathlib import Path
import socket
import subprocess
import sys
import tempfile
import time

tools = Path(__file__).resolve().parents[3]/"tools/image"
sys.path.insert(0, str(tools/"x86"))
from test_usb import exchange
from q9_qmp import qmp, mouse_controls


def exercise(vm, folder):
    assert b"Q9-OS/x86-64 q9sh ready" in exchange(vm)
    with socket.socket(socket.AF_UNIX) as sock:
        sock.settimeout(5)
        sock.connect(str(folder/"qmp"))
        with sock.makefile("rwb") as file:
            execute = qmp(file)

            def frame():
                path = folder/"screen.ppm"
                execute("screendump", filename=str(path))
                magic, size, limit, pixels = path.read_bytes().split(b"\n", 3)
                assert (magic, size, limit) == (b"P6", b"1024 768", b"255")
                return pixels

            def window(args, expected):
                data = exchange(vm, "window "+args)
                assert expected in data, data

            time.sleep(1)
            before = frame()
            assert any(before[:1024*128*3])
            for key in ("e", "c", "h", "o", "spc", "u", "s", "b", "ret"):
                execute("send-key", keys=[dict(type="qcode", data=key)], **{"hold-time":60})
                time.sleep(.12)
            response = exchange(vm)
            assert b"echo usb" in response and b"\nusb\n" in response, response
            assert before[:1024*200*3] != frame()[:1024*200*3]
            window("/w1 mouse", b"Mouse 480,384")
            move, button = mouse_controls(execute, window)
            before = frame()
            move(40, 20, b"Mouse 520,404")
            assert before[340*3072:460*3072] != frame()[340*3072:460*3072]
            button(True)
            button(False)
            print("PASS VBE text, USB keyboard, mouse motion, cursor pixels and buttons")


with tempfile.TemporaryDirectory() as directory:
    work = Path(directory)
    image = Path(sys.argv[1])/"q9-usb.img"
    args = ["qemu-system-x86_64", "-cpu", "max", "-m", "8192", "-nodefaults",
            "-device", "VGA", "-usb", "-drive", f"file={image},if=none,id=u,format=raw,snapshot=on",
            "-device", "usb-storage,drive=u,bootindex=1", "-device", "qemu-xhci,id=xhci",
            "-device", "usb-kbd,bus=xhci.0", "-device", "usb-mouse,bus=xhci.0",
            "-qmp", f"unix:{work}/qmp,server,nowait", "-display", "none",
            "-serial", "stdio", "-nic", "none", "-no-reboot"]
    with subprocess.Popen(args, stdin=subprocess.PIPE, stdout=subprocess.PIPE) as proc:
        try:
            exercise(proc, work)
        finally:
            proc.kill()
