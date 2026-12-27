"""Local UART helper for the ESP32 radio test. Never print raw serial data."""
import argparse
import getpass
import re
import sys
import time
import warnings

import serial
from serial.tools.list_ports import comports

def status(link, timeout):
    end = time.monotonic()+timeout
    while time.monotonic()<end:
        line = link.read_until(b'\n',256).strip()
        if re.fullmatch(rb'Q9 (INIT -?\d+|SCAN -?\d+ \d+ \d+|TASK ERROR|JOIN (ERROR|TIMEOUT)|ASSOCIATED|MAC ERROR|DHCP OK|PING (ERROR|OK)|ROUTE ERROR|NETWORK TIMEOUT|END)',line):
            print(line.decode(),flush=True)
            yield line

def hidden(prompt, low, high):
    warnings.simplefilter('error', getpass.GetPassWarning)
    while True:
        value=getpass.getpass(prompt).encode()
        if low<=len(value)<=high:
            return value
        print(f'Expected {low} to {high} bytes.')

def main():
    parser=argparse.ArgumentParser()
    parser.add_argument('port')
    parser.add_argument('--join',action='store_true')
    args=parser.parse_args()
    if not any(p.device==args.port and (p.vid,p.pid)==(0x10c4,0xea60) for p in comports()):
        sys.exit('Expected CP210x serial adapter')
    with serial.Serial(args.port,115200,timeout=.5,exclusive=True) as link:
        link.dtr=False
        link.rts=True
        time.sleep(.15)
        link.reset_input_buffer()
        link.rts=False
        for line in status(link,18):
            if line.startswith(b'Q9 SCAN 0 '):
                break
        else:
            sys.exit('Scan did not complete')
        if not args.join:
            return
        ssid=hidden('Network name (hidden): ',1,32)
        key=hidden('WPA2 passphrase (hidden): ',8,63)
        link.write(bytes([0xa9,len(ssid),len(key)])+ssid+key)
        del key,ssid
        ok=False
        for line in status(link,60):
            if line==b'Q9 PING OK':
                ok=True
            if line==b'Q9 END':
                return 0 if ok else 1
        sys.exit('Test timed out')

if __name__=='__main__':
    sys.exit(main())
