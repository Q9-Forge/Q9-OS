"""Run Q9's read-only TPM probe through QEMU's TIS device and libtpms."""
import array
import ctypes as c
import os
from pathlib import Path
import shutil
import socket
import struct
import subprocess
import sys
import tempfile
import threading

root = Path(__file__).resolve().parents[3]
sys.path[:0] = [str(root / directory) for directory in ('packaging', 'tools/image/x86')]
from release import fat
from test_q9_volume import prepare, START
from test_usb import exchange


def read_exact(sock, size):
    data = bytearray()
    while len(data) < size:
        chunk = sock.recv(size - len(data))
        if not chunk:
            raise EOFError
        data.extend(chunk)
    return data


def words(*values):
    return struct.pack('>' + 'I' * len(values), *values)


class Emulator:
    """Small Unix control adapter. libtpms handles all TPM commands."""
    def __init__(self, library, family=0):
        self.api = c.CDLL(library)
        self.api.TPMLIB_Process.argtypes = [c.POINTER(c.c_void_p), c.POINTER(c.c_uint32),
                                           c.POINTER(c.c_uint32), c.c_void_p, c.c_uint32]
        self.api.TPM_Free.argtypes = [c.c_void_p]
        self.lock = threading.Lock()
        self.errors = []
        self.data_thread = None
        self.started = True
        assert not self.api.TPMLIB_ChooseTPMVersion(family)
        self.api.TPMLIB_SetBufferSize.argtypes = [c.c_uint32, c.POINTER(c.c_uint32), c.POINTER(c.c_uint32)]
        self.api.TPMLIB_SetBufferSize.restype = c.c_uint32
        result = self.api.TPMLIB_MainInit()
        assert not result, f'TPMLIB_MainInit returned {result:#x}'

    def commands(self, channel):
        with channel:
            reply = c.c_void_p()
            capacity = c.c_uint32()
            try:
                while True:
                    header = read_exact(channel, 10)
                    length = struct.unpack_from('>I', header, 2)[0]
                    assert 10 <= length <= 4096, header
                    request = c.create_string_buffer(bytes(header + read_exact(channel, length - 10)))
                    size = c.c_uint32()
                    with self.lock:
                        self.api.TPMLIB_Process(c.byref(reply), c.byref(size), c.byref(capacity),
                                                request, length)
                    assert reply.value and size.value
                    channel.sendall(c.string_at(reply, size.value))
            except EOFError:
                pass
            except Exception as exc:
                self.errors.append(exc)
            finally:
                self.api.TPM_Free(reply)

    def control(self, listener):
        try:
            with listener.accept()[0] as sock:
                while True:
                    data, anc, _, _ = sock.recvmsg(4, socket.CMSG_SPACE(array.array('i').itemsize))
                    if not data:
                        break
                    command = struct.unpack('>I', data + read_exact(sock, 4 - len(data)))[0]
                    if command == 16:  # Set command socket.
                        fd = array.array('i')
                        fd.frombytes(anc[0][2][:fd.itemsize])
                        self.data_thread = threading.Thread(target=self.commands,
                                                            args=(socket.socket(fileno=fd[0]),))
                        self.data_thread.start()
                        result = words(0)
                    elif command == 1:  # Control capabilities for this fixture.
                        result = words(0, 0x34bf)
                    elif command == 2:
                        read_exact(sock, 4)
                        with self.lock:
                            if self.started:
                                self.api.TPMLIB_Terminate()
                            code = self.api.TPMLIB_MainInit()
                            self.started = not code
                            result = words(code)
                    elif command == 3:
                        sock.sendall(words(0))
                        break
                    elif command == 4:
                        result = words(0, 0)
                    elif command == 5:
                        read_exact(sock, 4)
                        result = words(0)
                    elif command == 11:
                        read_exact(sock, 4)
                        result = words(0)
                    elif command == 14:
                        with self.lock:
                            if self.started:
                                self.api.TPMLIB_Terminate()
                                self.started = False
                        result = words(0)
                    elif command == 7:
                        size = struct.unpack('>I', read_exact(sock, 4))[0]
                        read_exact(sock, size)
                        result = words(0)
                    elif command in (6, 8, 9):
                        result = words(0)
                    elif command == 17:
                        size = struct.unpack('>I', read_exact(sock, 4))[0]
                        minimum, maximum = c.c_uint32(), c.c_uint32()
                        with self.lock:
                            actual = self.api.TPMLIB_SetBufferSize(size, c.byref(minimum), c.byref(maximum))
                        result = words(0, actual, minimum.value, maximum.value)
                    else:
                        raise ValueError(f'Unexpected TPM control command {command}')
                    sock.sendall(result)
        except (EOFError, BrokenPipeError):
            pass
        except Exception as exc:
            self.errors.append(exc)


def boot(out, disk, work, library, family):
    cmd = ['qemu-system-x86_64', '-cpu', 'max', '-m', '2048', '-usb',
           '-drive', f'file={out}/q9-usb.img,format=raw,if=none,id=u,readonly=on',
           '-device', 'usb-storage,drive=u,bootindex=1', '-nodefaults',
           '-device', 'ich9-ahci,id=sata', '-display', 'none', '-serial', 'stdio',
           '-drive', f'file={disk},if=none,id=d,format=raw,snapshot=on',
           '-device', 'ide-hd,drive=d,bus=sata.0', '-nic', 'none', '-no-reboot']
    if family is not None:
        # State lives only in the temporary working directory.
        old = Path.cwd()
        os.chdir(work)
        prior_tpm_path = os.environ.get('TPM_PATH')
        os.environ['TPM_PATH'] = str(work)
        emulator = Emulator(library, family)
        listener = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        path = work / f'tpm{family}.sock'
        listener.bind(str(path))
        listener.listen(1)
        thread = threading.Thread(target=emulator.control, args=(listener,))
        thread.start()
        cmd += ['-chardev', f'socket,id=tpmctl,path={path}',
                '-tpmdev', 'emulator,id=vtpm,chardev=tpmctl', '-device', 'tpm-tis,tpmdev=vtpm']
    try:
        with subprocess.Popen(cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE) as vm:
            try:
                exchange(vm, timeout=45)
                reply = exchange(vm, 'tpminfo', timeout=10)
                print(reply.decode(errors='replace'), flush=True)
                if family is None:
                    assert b'PC TPM TIS interface not visible' in reply, reply
                elif family == 0:
                    assert b'TPM DID_VID' in reply, reply
                    if b'TPM 1.2 firmware' in reply:
                        assert b'TPM enabled' in reply or b'TPM disabled' in reply, reply
                    else:
                        # SeaBIOS can leave locality zero active with no valid idle status.
                        # The read-only probe must leave that ownership alone.
                        assert b'TPM transport stage 1 access 0x000000a1' in reply, reply
                else:
                    assert b'TPM DID_VID' in reply and b'1.2 version query unavailable' in reply, reply
                assert b'console-ok' in exchange(vm, 'echo console-ok')
            finally:
                vm.terminate()
                vm.wait(timeout=10)
    finally:
        if family is not None:
            thread.join(timeout=10)
            listener.close()
            if emulator.data_thread:
                emulator.data_thread.join(timeout=10)
            if emulator.started:
                emulator.api.TPMLIB_Terminate()
            if prior_tpm_path is None:
                del os.environ['TPM_PATH']
            else:
                os.environ['TPM_PATH'] = prior_tpm_path
            os.chdir(old)
            assert not emulator.errors, emulator.errors


out = Path(sys.argv[1]).resolve()
library = Path(sys.argv[2]).resolve()
volume = out / 'rootfs/Q9X64'
files = {path.relative_to(volume.parent).as_posix(): path.read_bytes()
         for path in volume.rglob('*') if path.is_file()}
with tempfile.TemporaryDirectory(prefix='q9-tpm-', dir='/tmp') as directory:
    work = Path(directory)
    image = fat(files, work)
    disk = work / 'disk.raw'
    prepare(disk)
    with image.open('rb') as src, disk.open('r+b') as dst:
        src.seek(int.from_bytes(src.read(512)[454:458], 'little') * 512)
        dst.seek(START * 512)
        shutil.copyfileobj(src, dst)
    for family in (None, 0, 1):
        case = work / str(family)
        case.mkdir()
        boot(out, disk, case, library, family)
print('PASS QEMU TPM probe with absent, TPM 1.2, and TPM 2.0 devices')
