"""Explicit hardware test: reset board, write test files, reset and verify.
Close the terminal and set Q9E_PORT to the board's serial port before running.
Requires pyserial. Does not flash firmware. Uses bootcheck/persist1..3/runtime-check.
"""
import os
import serial,time
from pathlib import Path
log=bytearray()
with serial.Serial(os.environ['Q9E_PORT'],115200,timeout=.2) as uart:
 def prompt(command=None):
  if command:uart.write(command.encode()+b'\r')
  data=bytearray();end=time.monotonic()+25
  while b'q9$ ' not in data and time.monotonic()<end:data.extend(uart.read(4096))
  log.extend(data);(Path(__file__).resolve().parents[1]/'build/hardware-storage-test.log').write_bytes(log)
  text=data.decode(errors='replace');print(text,flush=True)
  assert b'q9$ ' in data and b'PANIC' not in data,text
  if command!='porttest':assert b'ended with status' not in data,text
  return text
 def reset():
  uart.dtr=False;uart.rts=True;time.sleep(.15);uart.reset_input_buffer();uart.rts=False
  return prompt()
 boot=reset();assert '17 module(s)' in boot and 'kernel call0 entry/return passed' in boot
 assert 'Q9Boot' in prompt('dir /dd')
 before=prompt('mdir -u');assert '\nident\r' not in before
 assert 'Good CRC' in prompt('ident /dd/CMDS/ident')
 assert '\nident\r' in prompt('mdir -u')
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
 prompt('del /dd/bootcheck')
 prompt('dir /dd/CMDS');prompt('mfree -e')
 print('PASS physical ESP32: Q9Boot, demand loading, >32KB writes, reset persistence, runtime and processes')
