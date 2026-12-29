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


def exercise(vm, folder, expected_size):
    assert b"Q9-OS/x86-64 0.2" in exchange(vm)
    with socket.socket(socket.AF_UNIX) as sock:
        sock.settimeout(5)
        sock.connect(str(folder/"qmp"))
        with sock.makefile("rwb") as file:
            execute = qmp(file)

            def frame():
                path = folder/"screen.ppm"
                execute("screendump", filename=str(path))
                magic, size, limit, pixels = path.read_bytes().split(b"\n", 3)
                assert (magic, size, limit) == (b"P6", b"%d %d" % expected_size, b"255"), size
                return pixels

            def window(args, expected):
                data = exchange(vm, "window "+args)
                assert expected in data, data

            width, height = expected_size
            mouse_x, mouse_y = (width // 80) * 40, (height // 24) * 12
            time.sleep(1)
            before = frame()
            assert any(before[:width*128*3])
            for key in ("e", "c", "h", "o", "spc", "u", "s", "b", "ret"):
                execute("send-key", keys=[dict(type="qcode", data=key)], **{"hold-time":60})
                time.sleep(.12)
            response = exchange(vm)
            assert b"echo usb" in response and b"\nusb\n" in response, response
            assert before[:width*200*3] != frame()[:width*200*3]
            window("/w1 mouse", b"Mouse %d,%d" % (mouse_x, mouse_y))
            move, button = mouse_controls(execute, window)
            before = frame()
            move(40, 20, b"Mouse %d,%d" % (mouse_x + 40, mouse_y + 20))
            assert before[(mouse_y-20)*width*3:(mouse_y+60)*width*3] != frame()[(mouse_y-20)*width*3:(mouse_y+60)*width*3]
            button(True)
            button(False)
            assert b"+" in exchange(vm, "q9sh <>>>/w2 &")
            def focus_shell():
                execute("send-key", keys=[dict(type="qcode", data=key) for key in ("alt", "f1")],
                        **{"hold-time": 60})
                time.sleep(.15)

            window("/w2 88 12 32 14", b"q9$ ")
            focus_shell()
            window("/w2 size", b"30 x 12")
            cw, ch = width // 128, height // 48
            off_y = (height - ch * 48) // 2
            right, bottom = 120 * cw, 26 * ch
            x, y = right - 4, bottom - 4
            # HID relative reports are signed bytes. Split larger movements.
            mx, my = mouse_x + 40, mouse_y + 20
            while (mx, my) != (x, y):
                dx, dy = max(-100, min(100, x - mx)), max(-100, min(100, y - my))
                mx += dx
                my += dy
                move(dx, dy, b"Mouse %d,%d" % (mx, my))
            before = frame()
            # COM1 input follows focus, while only the primary pane mirrors output.
            for event in (dict(type="btn", data=dict(button="left", down=True)),
                          dict(type="rel", data=dict(axis="x", value=3)),
                          dict(type="rel", data=dict(axis="y", value=5)),
                          dict(type="btn", data=dict(button="left", down=False))):
                execute("input-send-event", events=[event])
                time.sleep(.15)
            focus_shell()
            window("/w1 mouse", b"Mouse %d,%d buttons 0" % (x + 3, y + 5))
            window("/w2 size", b"30 x 12")
            after = frame()
            stripe = (off_y + bottom - 2*ch) * width * 3
            old_edge, new_edge = stripe + (right - 1) * 3, stripe + (right + 2) * 3
            assert before[old_edge:old_edge+3] != before[new_edge:new_edge+3]
            assert after[new_edge:new_edge+3] == before[old_edge:old_edge+3]
            assert after[old_edge:old_edge+3] != before[old_edge:old_edge+3]
            print(f"PASS {width}×{height} VBE desktop, USB input, and three-pixel resize")


with tempfile.TemporaryDirectory() as directory:
    work = Path(directory)
    image = Path(sys.argv[1])/"q9-usb.img"
    fallback = "--fallback" in sys.argv[2:]
    adapter = "VGA,vgamem_mb=4" if fallback else "VGA"
    args = ["qemu-system-x86_64", "-cpu", "max", "-m", "8192", "-nodefaults",
            "-device", adapter, "-usb", "-drive", f"file={image},if=none,id=u,format=raw,snapshot=on",
            "-device", "usb-storage,drive=u,bootindex=1", "-device", "qemu-xhci,id=xhci",
            "-device", "usb-kbd,bus=xhci.0", "-device", "usb-mouse,bus=xhci.0",
            "-qmp", f"unix:{work}/qmp,server,nowait", "-display", "none",
            "-serial", "stdio", "-nic", "none", "-no-reboot"]
    with subprocess.Popen(args, stdin=subprocess.PIPE, stdout=subprocess.PIPE) as proc:
        try:
            exercise(proc, work, (1024, 768) if fallback else (1920, 1080))
        finally:
            proc.kill()
