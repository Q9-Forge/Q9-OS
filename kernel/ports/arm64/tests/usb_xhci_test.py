#!/usr/bin/env python3
"""Run the actual USB/xHCI implementation against an emulated PCI host controller."""
from pathlib import Path
import os,shutil,socket,subprocess,tempfile,time
root=Path(__file__).resolve().parents[1];repo=root.parents[2]
out=root/'build/usb-xhci-test';out.mkdir(parents=True,exist_ok=True)
binary=out/'check'
subprocess.run([os.environ.get('Q9A_HOST_CC','cc'),'-std=c11','-Wall','-Wextra','-Werror','-fsanitize=address,undefined','-g',
 '-I'+str(repo),str(root/'tests/usb/xhci_qtest.c'),str(repo/'driver/usb/xhci/xhci.c'),str(repo/'driver/usb/host/bus.c'),
 str(repo/'driver/usb/host/keyboard.c'),'-o',str(binary)],check=True)
for hub in [False,True]:
 with tempfile.TemporaryDirectory(prefix='q9usb-') as tmp:
  folder=Path(tmp);ram=folder/'ram';ram.touch();ram.open('r+b').truncate(128*1024*1024)
  qt,qmp=folder/'qt',folder/'qmp'
  cmd=[shutil.which('qemu-system-aarch64') or 'qemu-system-aarch64','-machine','virt,memory-backend=ram','-cpu','cortex-a72','-m','128M',
   '-object',f'memory-backend-file,id=ram,size=128M,mem-path={ram},share=on','-S','-display','none','-serial','none','-monitor','none',
   '-device','loader,addr=0x40000000,data=0xd503207f,data-len=4,cpu-num=0','-qtest',f'unix:{qt},server=on,wait=off','-qmp',f'unix:{qmp},server=on,wait=off','-device','qemu-xhci,id=xhci']
  if hub:cmd+=['-device','usb-hub,bus=xhci.0,port=1']
  cmd+=['-device',f'usb-kbd,id=keyboard,bus=xhci.0,port={"1.1" if hub else "1"}']
  cmd+=['-device',f'usb-mouse,id=mouse,bus=xhci.0,port={"1.2" if hub else "2"}']
  with (out/('hub-qemu.log' if hub else 'direct-qemu.log')).open('wb') as log:
   qemu=subprocess.Popen(cmd,stdout=log,stderr=subprocess.STDOUT)
   try:
    end=time.monotonic()+5
    while not qt.exists() or not qmp.exists():
     assert qemu.poll() is None and time.monotonic()<end;time.sleep(.01)
    subprocess.run([str(binary),str(qt),str(qmp),str(ram),'hub' if hub else 'direct'],check=True,timeout=45)
   finally:
    qemu.terminate();qemu.wait(timeout=5)
