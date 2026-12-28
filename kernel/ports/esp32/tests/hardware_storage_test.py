"""Explicit hardware test: reset board, write test files, reset and verify.
Close the terminal and set Q9E_PORT to the board's serial port before running.
Requires pyserial. Does not flash firmware. Uses bootcheck/persist1..3/runtime-check/movecheck.
"""
import os
import re,serial,time
from pathlib import Path
from boot_inventory import check_boot_inventory
log=bytearray()
with serial.Serial(os.environ['Q9E_PORT'],115200,timeout=.2) as uart:
 def prompt(command=None):
  if command:uart.write(command.encode()+b'\r')
  data=bytearray();end=time.monotonic()+25
  while b'q9$ ' not in data and time.monotonic()<end:data.extend(uart.read(4096))
  log.extend(data);(Path(__file__).resolve().parents[1]/'build/hardware-storage-test.log').write_bytes(log)
  text=data.decode(errors='replace');print(text,flush=True)
  assert b'q9$ ' in data and b'PANIC' not in data,text
  assert 'Error #' not in text,text
  if command!='porttest':assert b'ended with status' not in data,text
  return text
 def reset():
  uart.dtr=False;uart.rts=True;time.sleep(.15);uart.reset_input_buffer();uart.rts=False
  return prompt()
 boot=reset();assert 'Q9-OS/ESP32 0.1' in boot,boot
 assert 'Q9Boot' in prompt('dir /dd')
 before=prompt('mdir -u');assert '\nident\r' not in before
 assert 'Good CRC' in prompt('ident /dd/CMDS/ident')
 assert '\nident\r' not in prompt('mdir -u')
 check_boot_inventory(prompt('ident /dd/Q9Boot'))
 prompt('copy -v /dd/CMDS/echo /dd/movecheck')
 assert 'MOVED_HARDWARE_OK' in prompt('/dd/movecheck MOVED_HARDWARE_OK').splitlines()
 prompt('echo HARDWARE_PERSISTENCE_OK >/dd/bootcheck')
 for name in ['persist1','persist2','persist3']:prompt('copy -v /dd/CMDS/ident /dd/'+name)
 assert 'RUNTIME_OK 4294967298 7' in prompt('runtimecheck')
 assert 'PREEMPT_WAIT_OK' in prompt('porttest')
 reset()
 assert 'HARDWARE_PERSISTENCE_OK' in prompt('list /dd/bootcheck')
 for name in ['persist1','persist2','persist3']:
  assert 'Good CRC' in prompt('ident /dd/'+name)
  prompt('del /dd/'+name)
 prompt('del /dd/runtime-check')
 assert 'MOVED_AFTER_RESET' in prompt('/dd/movecheck MOVED_AFTER_RESET').splitlines()
 prompt('del /dd/movecheck')
 prompt('del /dd/bootcheck')
 prompt('dir /dd/CMDS')
 memory=prompt('mfree -e')
 assert float(re.search(r'Current total free RAM:\s+([0-9.]+) KB',memory)[1]) > 150
 print('PASS physical ESP32: Q9Boot, demand loading, >32KB writes, reset persistence, runtime and processes')
