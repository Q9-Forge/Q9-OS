#!/usr/bin/env python3
"""Exercise the ARM64 console through QEMU's UART, including editing and reset."""
import os
import json
import re
from pathlib import Path
import selectors
import shutil
import subprocess
import time

root = Path(__file__).resolve().parents[1]
out = root / 'build/console-test'
# These scheduler/accounting checks deliberately exercise a shell as PID 1.
out.mkdir(parents=True, exist_ok=True)
config = json.loads((root / 'init/default.json').read_text())
config['initial_program'] = 'q9sh'
config_path = out / 'direct-shell.json'
config_path.write_text(json.dumps(config))
subprocess.run(['sh', str(root / 'build.sh'), str(out)], check=True,
               env={**os.environ, 'Q9A_VARIANT': 'console', 'Q9A_RESIDENT_COMMANDS': 'all', 'Q9A_INIT_CONFIG': str(config_path)})
qemu = shutil.which('qemu-system-aarch64') or '/opt/homebrew/bin/qemu-system-aarch64'
log = bytearray()
process = subprocess.Popen([qemu, '-machine', 'virt,gic-version=2', '-accel', 'tcg', '-cpu', 'cortex-a72',
    '-smp', '1', '-m', '128M', '-kernel', str(out / 'q9boot.elf'),
    '-display', 'none', '-monitor', 'none', '-serial', 'stdio'],
    stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
selector = selectors.DefaultSelector()
selector.register(process.stdout, selectors.EVENT_READ)


def expect(marker, start=0):
    deadline = time.monotonic() + 10
    while marker not in log[start:]:
        remaining = deadline - time.monotonic()
        if remaining <= 0:
            raise AssertionError(f'timed out waiting for {marker!r}; console tail: {bytes(log[-2000:])!r}')
        for key, _ in selector.select(remaining):
            data = os.read(key.fileobj.fileno(), 4096)
            if not data:
                raise AssertionError(f'QEMU exited waiting for {marker!r}')
            log.extend(data)


def command(text, reply):
    start = len(log)
    process.stdin.write(text)
    process.stdin.flush()
    reply_start = start
    # Completion notifications may redraw a prompt before this command finishes.
    plain = text.rstrip(b'\r\n')
    if text.endswith((b'\r', b'\n')) and len(plain) < 128 and all(32 <= c <= 126 for c in plain):
        echoed = plain + b'\r\n'
        expect(echoed, start)
        reply_start = log.index(echoed, start) + len(echoed)
    if reply == b'\r\nq9$ ': reply = b'q9$ '
    expect(reply, reply_start)
    position = log.index(reply, reply_start)
    expect(b'q9$ ', position if b'q9$ ' in reply else position + len(reply))
    return bytes(log[start:])


def module_rows(output):
    result = {}
    for line in output.splitlines():
        fields = line.split()
        if len(fields) == 9 and re.fullmatch(rb'[0-9a-f]{16}', fields[0]):
            result[fields[-1]] = fields
    return result


def check_columns(output, kind, extended=False):
    lines = [line.rstrip(b'\r') for line in output.split(b'\n')]
    if kind == 'mdir':
        header = next(line for line in lines if line.startswith(b'Addr '))
        labels = [b'Addr', b'Size', b'Owner', b'Perm', b'Lang' if b'Lang' in header else b'Type', b'Revs', b'Ed #', b'Lnk', b'Module name']
        rows = list(module_rows(output).values())
        assert rows, output
        for fields in rows:
            row = next(line for line in lines if line.split() == fields)
            matches = list(re.finditer(rb'\S+', row))
            for i, (field, label) in enumerate(zip(matches, labels)):
                start = header.index(label)
                assert (field.start() == start if i in {0,4,8} else field.end() == start + len(label)), (header,row,i)
        return
    alternate = any(b'F$calls' in line for line in lines)
    header = next(line for line in lines if (b'F$calls' in line if alternate else b'CPU Time' in line))
    labels = ([b'Id', b'PId', b'Aging', b'F$calls', b'I$calls', b'Last', b'Read', b'Written', b'Module & I/O']
              if alternate else [b'Id', b'PId', b'Grp.Usr', b'Prior', b'MemSiz', b'Sig', b'S', b'CPU Time', b'Age', b'Module & I/O'])
    rows = []
    for line in lines:
        fields = list(re.finditer(rb'\S+', line))
        if len(fields) == len(labels) and fields[0][0].isdigit() and fields[1][0].isdigit(): rows.append(fields)
    assert rows, output
    for fields in rows:
        for i, (field, label) in enumerate(zip(fields, labels)):
            start = header.index(label, header.index(b'Sig') + 3) if label == b'S' else header.index(label)
            assert (field.start() == start if i == len(labels)-1 or (alternate and i == 5) or (not alternate and i == 6)
                    else field.end() == start + len(label)), (header, fields, i)


def regular_processes(output):
    result = {}
    for line in output.splitlines():
        fields = line.split()
        if len(fields) == 10 and fields[0].isdigit() and fields[1].isdigit() and fields[4].endswith(b'k'):
            result[int(fields[0])] = {'state': fields[6], 'name': fields[9], 'fields': fields}
    return result


def alternate_processes(output):
    result = {}
    for line in output.splitlines():
        fields = line.split()
        if len(fields) == 9 and fields[0].isdigit() and fields[1].isdigit() and fields[3].isdigit():
            result[int(fields[0])] = {'calls': int(fields[3]), 'io': int(fields[4]),
                'last': fields[5], 'read': int(fields[6]), 'written': int(fields[7]), 'name': fields[8]}
    return result


def process_details(output):
    result = regular_processes(output)
    for pid, row in alternate_processes(output).items(): result[pid].update(row)
    for match in re.finditer(rb'Id (\d+) User ticks (\d+) System ticks (\d+) Preemptions (\d+)', output):
        result[int(match[1])].update(ticks=int(match[2]), preemptions=int(match[4]))
    return result


def memory_map(output):
    return [(int(a, 16), int(n, 16)) for a, n in re.findall(rb'^\$([0-9a-f]{16}) \$([0-9a-f]{16})', output, re.M)]


def assert_free(expected):
    output = command(b'mfree -e\r', b'Free memory map:')
    assert sum(size for _, size in memory_map(output)) == expected, output


try:
    expect(b'q9$ ')
    assert b'Q9 boot:' not in log and b'Q9 ARM64:' not in log
    command(b'help\r', b'shell: command & | wait | kill pid | exit')
    command(b'version\r\n', b'Q9 ARM64 0.2')
    baseline = command(b'  mem  \r', b'Current total free RAM:')
    assert b' MB' in baseline and b'Total RAM at startup:' not in baseline
    baseline = command(b'mfree -e\r', b'Free memory map:')
    initial_free = sum(size for _, size in memory_map(baseline))
    assert initial_free > 100*1024*1024, baseline
    names = command(b'mdir\r', b'Module Directory')
    assert b'Addr ' not in names and all(name in names for name in [b'kernel', b'tkvirt', b'q9sh', b'term'])
    directory = command(b'mdir -e\r', b'Module name')
    check_columns(directory, 'mdir')
    rows = module_rows(directory)
    assert list(rows)[:11] == [b'kernel', b'platform', b'tkvirt', b'init', b'ioman', b'scf', b'scpl011', b'term', b'rfm', b'dwio', b'dw0'], list(rows)
    assert all(row[4] == {b'rtvirt':b'Sys',b'pipeman':b'Fman',b'pipe':b'Desc'}.get(name,b'Prog') for name, row in list(rows.items())[11:])
    assert b'q9kernel' not in rows
    assert rows[b'kernel'][4:] == [b'Sys', b'a000', b'1', b'1', b'kernel']
    assert rows[b'tkvirt'][4:] == [b'Sys', b'a000', b'1', b'1', b'tkvirt']
    assert rows[b'init'][4:] == [b'Sys', b'a000', b'1', b'1', b'init']
    assert rows[b'q9sh'][4:] == [b'Prog', b'8000', b'1', b'1', b'q9sh']
    assert rows[b'mdir'][7] == b'1' and rows[b'sleep'][7] == b'0'
    init_bytes = (out/'modules/init.mod').read_bytes()
    assert b'Init' not in rows and b'init' in rows
    dumped = command(b'dump -m init\r', b'00000000  ')
    def dump_rows(output):
        result = {}
        for line in output.splitlines():
            match = re.match(rb'^([0-9a-f]{8})  ((?:[0-9a-f]{2} ){1,16})', line)
            if match: result[int(match[1], 16)] = bytes.fromhex(match[2].decode())
        return result
    assert dump_rows(dumped)[0] == init_bytes[:16]
    expanded = command(b'dump -c -m init\r', b'00000000  ')
    assert b''.join(dump_rows(expanded).values()) == init_bytes
    partial = command(b'dump -m init 0x58\r', b'00000058  ')
    assert dump_rows(partial)[88] == init_bytes[88:104]
    sector = command(b'dump -m -s kernel 1\r', b'00000100  ')
    assert dump_rows(sector)[256] == (out/'kernel.mod').read_bytes()[256:272]
    command(b'dump -m absent\r', b"module 'absent' not found")
    command(b'dump -m init 99999\r', b'offset outside module')
    command(b'dump -m init garbage\r', b'invalid starting offset')
    command(b'dump /dd/test\r', b'unable to open')
    # First /dd use lazily allocates the resident RFM and DWIO workspaces.
    # Check the exact one-time cost, then keep testing for per-process leaks.
    attached_free = sum(size for _, size in memory_map(command(b'mfree -e\r', b'Free memory map:')))
    assert initial_free-attached_free == 4*(24576+16384), (initial_free, attached_free)
    initial_free = attached_free
    command(b'dump /dd/test\r', b'unable to open')
    assert_free(initial_free)
    after_dump = module_rows(command(b'mdir -e\r', b'Module name'))
    assert after_dump[b'init'][7] == b'1' and after_dump[b'dump'][7] == b'0'
    descriptor = command(b'ident -m term\r', b'Descriptor off:')
    assert b'Desc mod' in descriptor and b'Exec. off:' not in descriptor
    command(b'term\r', b'Cannot fork command:')
    identified = command(b'ident -m init\r', b'Header for:      init')
    labels = [b'Header for:', b'Module size:', b'Owner:', b'Module CRC:', b'Header parity:',
              b'Edition:', b'Ty/La At/Rev:', b'Permission:']
    positions = [identified.index(label) for label in labels]
    assert positions == sorted(positions), identified
    assert b'Good CRC' in identified and b'Good parity' in identified
    crc_text = b'$' + init_bytes[-3:].hex().upper().encode()
    assert crc_text in identified and b'Sys mod, AArch64 obj, Sharable, System state' in identified
    assert b'Exec. off:       $58 #88' in identified
    assert b'$111 -------r---r---r' in identified
    program_ident = command(b'ident ident -m\r', b'Header for:      ident')
    assert all(label in program_ident for label in [b'Exec. off:', b'Data size:', b'Stack size:', b'Init. data off:', b'Data ref. off:'])
    assert b'$555 -----e-r-e-r-e-r' in program_ident
    quick = command(b'ident -mq init ident\r', b' . ident')
    assert b' . init' in quick and b'Header for:' not in quick
    silent = command(b'ident -ms init\r', b'q9$ ')
    assert b'Header for:' not in silent and b'Good CRC' not in silent and b'Exit status' not in silent
    hexadecimal = command(b'ident -mh init\r', b'Header for:      init')
    assert b'#' not in hexadecimal
    command(b'ident -m absent\r', b"module 'absent' not found")
    command(b'ident init\r', b'unable to open')
    command(b'ident -m\r', b'missing module names')
    command(b'ident -qa -m init\r', b'unsupported option')
    command(b'ident -?\r', b'Usage:    ident')
    ident_links = module_rows(command(b'mdir -e\r', b'Module name'))
    assert ident_links[b'ident'][7] == b'0' and ident_links[b'init'][7] == b'1'
    processes = command(b'procs\r', b'Module & I/O')
    check_columns(processes, 'procs')
    regular = regular_processes(processes)
    assert regular[1]['name'] == b'q9sh' and regular[1]['state'] == b'w'
    assert any(p['name'] == b'procs' and p['state'] == b'*' for p in regular.values())
    detailed = command(b'mfree -e\r', b'Free memory map:')
    assert memory_map(detailed)
    summary = command(b'mfree -s\r', b'Number of memory segments:')
    assert b'Free memory map:' not in summary and b'Total RAM at startup:' in summary
    command(b'mfree -?\r', b'Usage:   mfree')
    command(b'mfree -x\r', b'unrecognized option')
    system_only = command(b'mdir -t=Sys\r', b'Module Directory')
    assert b'kernel' in system_only and b'tkvirt' in system_only and b'q9sh' not in system_only
    language = command(b'mdir -ea\r', b'Module name')
    check_columns(language, 'mdir')
    assert module_rows(language)[b'kernel'][4] == b'Obj'
    unformatted = command(b'mdir -u\r', b'tkvirt\r\n')
    assert b'Module Directory' not in unformatted and b'kernel\r\n' in unformatted
    single = command(b'mdir -e kernel\r', b'Module name')
    assert list(module_rows(single)) == [b'kernel']
    command(b'mdir -?\r', b'Usage:   mdir')
    counters = command(b'procs -a\r', b'F$calls')
    check_columns(counters, 'procs')
    assert any(p['calls'] > 0 for p in alternate_processes(counters).values())
    assert b'CPU Time' not in counters
    shell_stats = alternate_processes(counters)[1]
    assert shell_stats['last'] == b'Wait' and shell_stats['read'] > 0 and shell_stats['written'] > 0
    assert shell_stats['io'] > 0
    filtered = command(b'procs 1\r', b'Module & I/O')
    assert list(regular_processes(filtered)) == [1]
    command(b'procs 1junk\r', b'invalid process id')
    command(b'procs -?\r', b'Usage:   procs')
    command(b'echo -n one two\r', b'one\r\ntwo\r\n')
    command(b'echo -n "two words" tail\r', b'two words\r\ntail\r\n')
    command(b'echo -z=missing\r', b'echo: cannot open missing')
    command(b'sleep -?\r', b'Usage:   sleep')
    command(b'sleep -s 9000000\r', b'seconds value is too large')
    command(b'kernel\r', b'Cannot fork command:')
    command(b'tkvirt\r', b'Cannot fork command:')
    command(b'init\r', b'Cannot fork command:')
    command(b'echo hello ARM64\r', b'hello ARM64\r\n')
    command(b'uptime\r', b' seconds\r\n')
    command(b'versiox\x7fn\r', b'Q9 ARM64 0.2')
    command(b'versiox\x08n\r', b'Q9 ARM64 0.2')
    command(b'bad\x03', b'^C\r\nq9$ ')
    command(b'nosuch\r', b'Cannot fork command:')
    command(b'x' * 200 + b'\r', b'Command too long')
    # Exercise more forks than process slots; every foreground child must be reaped.
    for _ in range(32):
        command(b'version\r', b'Q9 ARM64 0.2')
    assert_free(initial_free)
    # An idle shell must reap without another keystroke or explicit wait.
    start = len(log)
    launched = command(b'sleep 1 &\r', b']\r\n')
    automatic = int(re.search(rb'\[(\d+)\]', launched)[1])
    expect(f'[{automatic}] Done (status 0)'.encode(), start)
    expect(b'q9$ ', log.index(f'[{automatic}] Done (status 0)'.encode(), start))
    listing = command(b'procs\r', b'Module & I/O')
    assert all(p['name'] != b'sleep' for p in regular_processes(listing).values())
    assert_free(initial_free)
    command(b'wait\r', f'Process {automatic} exited status 0'.encode())
    command(b'wait\r', b'No children.')
    # Notifications redraw the existing partial line and preserve its text.
    start = len(log)
    launched = command(b'sleep -s 1 &\r', b']\r\n')
    editing = int(re.search(rb'\[(\d+)\]', launched)[1])
    process.stdin.write(b'echo kept'); process.stdin.flush()
    expect(b'echo kept', start)
    expect(f'[{editing}] Done (status 0)'.encode(), start)
    expect(b'q9$ echo kept', log.index(f'[{editing}] Done (status 0)'.encode(), start))
    finish = len(log)
    process.stdin.write(b' text\r'); process.stdin.flush()
    expect(b'\r\nkept text\r\n', finish)
    expect(b'q9$ ', log.index(b'\r\nkept text\r\n', finish))
    command(b'wait\r', f'Process {editing} exited status 0'.encode())
    # Completion during a foreground wait must not satisfy that child's wait.
    start = len(log)
    launched = command(b'sleep 10 &\r', b']\r\n')
    background_pid = int(re.search(rb'\[(\d+)\]', launched)[1])
    before = time.monotonic()
    command(b'sleep -s 1\r', b'\r\nq9$ ')
    assert time.monotonic() - before >= 0.5
    expect(f'[{background_pid}] Done (status 0)'.encode(), start)
    command(b'wait\r', f'Process {background_pid} exited status 0'.encode())
    # More completions than process slots or status-history entries cannot leak slots/memory.
    finished = []
    for _ in range(48):
        start = len(log)
        launched = command(b'sleep 1 &\r', b']\r\n')
        child_pid = int(re.search(rb'\[(\d+)\]', launched)[1]); finished.append(child_pid)
        marker = f'[{child_pid}] Done (status 0)'.encode()
        expect(marker, start); expect(b'q9$ ', log.index(marker, start))
    listing = command(b'procs\r', b'Module & I/O')
    assert len(set(finished)) == 1  # collected descriptors/PIDs are reused
    assert all(p['name'] != b'sleep' for p in regular_processes(listing).values())
    assert_free(initial_free)
    for child_pid in finished[-32:]: command(b'wait\r', f'Process {child_pid} exited status 0'.encode())
    command(b'wait\r', b'No children.')
    child = command(b'sleep -s 20 &\r', b']\r\n')
    pid = int(re.search(rb'\[(\d+)\]', child)[1])
    listing = command(b'procs\r', b'Module & I/O')
    assert regular_processes(listing)[pid]['state'] == b's'
    linked = command(b'mdir -e\r', b'Module name')
    assert module_rows(linked)[b'sleep'][7] == b'1'
    command(b'kill 999999\r', b'Cannot signal process.')
    command(f'kill {pid}\r'.encode(), b'\r\nq9$ ')
    command(b'wait\r', f'Process {pid} exited status 4'.encode())
    command(b'wait\r', b'No children.')
    child = command(b'sleep 0 &\r', b']\r\n')
    asleep = int(re.search(rb'\[(\d+)\]', child)[1])
    listing = command(b'procs\r', b'Module & I/O')
    assert regular_processes(listing)[asleep]['state'] == b's'
    command(f'kill {asleep}\r'.encode(), b'\r\nq9$ ')
    command(b'wait\r', f'Process {asleep} exited status 4'.encode())
    child = command(b'sleep -s 1 &\r', b']\r\n')
    pid = int(re.search(rb'\[(\d+)\]', child)[1])
    started = time.monotonic()
    command(b'wait\r', f'Process {pid} exited status 0'.encode())
    assert time.monotonic() - started >= 0.5
    command(b'probe\r', b'ARM64 service and nested fork/wait checks passed.')
    command(b'fault\r', b'Exit status 128')
    assert_free(initial_free)
    listing = command(b'mdir -e\r', b'Module name')
    assert module_rows(listing)[b'sleep'][7] == b'0'
    assert module_rows(listing)[b'fault'][7] == b'0'
    # Two healthy spin modules contain no SVC in their execution loop. They
    # check every integer register and flags while the ticker preempts them.
    spinners = []
    for _ in range(2):
        output = command(b'spin &\r', b']\r\n')
        spinners.append(int(re.search(rb'\[(\d+)\]', output)[1]))
    time.sleep(0.3)
    first = process_details(command(b'procs -bx\r', b'Preemptions'))
    before = time.monotonic()
    command(b'echo responsive\r', b'responsive\r\n')
    assert time.monotonic() - before < 1.0
    before = time.monotonic()
    command(b'sleep -s 1\r', b'\r\nq9$ ')
    assert 0.5 < time.monotonic() - before < 2.5
    second = process_details(command(b'procs -bx\r', b'Preemptions'))
    for pid in spinners:
        assert first[pid]['name'] == b'spin' and first[pid]['state'] == b'a'
        assert first[pid]['calls'] == first[pid]['io'] == 0
        assert first[pid]['preemptions'] > 0 and first[pid]['ticks'] > 0
        assert second[pid]['preemptions'] > first[pid]['preemptions']
        assert second[pid]['ticks'] > first[pid]['ticks']
        assert second[pid]['calls'] == second[pid]['io'] == 0
        command(f'kill {pid}\r'.encode(), b'\r\nq9$ ')
        command(b'wait\r', f'Process {pid} exited status 4'.encode())
    assert_free(initial_free)
    # Both kernel and IOMan PID tables must grow beyond the old 16-slot limit.
    # Descriptor/path storage is returned; the grown pointer tables stay reusable.
    steady_free=None
    for cycle in range(2):
        pids=[]
        for _ in range(20):
            child=command(b'sleep -s 20 &\r',b']\r\n')
            pids.append(int(re.search(rb'\[(\d+)\]',child)[1]))
        assert len(set(pids))==20 and max(pids)>16
        command(b'version\r',b'Q9')
        for pid in pids:
            command(f'kill {pid}\r'.encode(),b'\r\nq9$ ')
            command(b'wait\r',f'Process {pid} exited status 4'.encode())
        free=sum(size for _,size in memory_map(command(b'mfree -e\r',b'Free memory map:')))
        if steady_free is None:
            assert 0<initial_free-free<=1024,(initial_free,free)
            steady_free=free
        else: assert free==steady_free,(steady_free,free)
    command(b'reboot\r', b'Q9 ARM64 shell (EL0).')
    command(b'procs\r', b'q9sh')
    process.stdin.write(b'halt\r')
    process.stdin.flush()
    expect(b'Shutting down.')
    assert process.wait(timeout=10) == 0
    print('ARM64 tkvirt preemption, OS-9 mdir layouts, EL0 processes, register preservation, cleanup and reboot passed.')
finally:
    if process.poll() is None:
        process.terminate()
        try:
            process.wait(timeout=3)
        except subprocess.TimeoutExpired:
            process.kill()
            process.wait()
    selector.close()
    (out / 'serial.log').write_bytes(log)
