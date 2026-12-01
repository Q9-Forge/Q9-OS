#!/usr/bin/env python3
"""Gate real server replies while verifying scheduling, FIFO and cancellation."""
import json,os,re,selectors,shutil,socket,subprocess,tempfile,threading,time
from pathlib import Path
root=Path(__file__).resolve().parents[1]
out=root/'build/async-io-test';out.mkdir(parents=True,exist_ok=True)
config=json.loads((root/'init/default.json').read_text());config['initial_program']='q9sh'
init=out/'init.json';init.write_text(json.dumps(config))
dd=json.loads((root.parents[1]/'driver/remote/dwio/desc/dd.json').read_text());dd['timeout_ms']=1500
remote=out/'dd.json';remote.write_text(json.dumps(dd))
subprocess.run(['sh',str(root/'build.sh'),str(out)],check=True,env={**os.environ,'Q9A_INIT_CONFIG':str(init),'Q9A_DD_CONFIG':str(remote),'Q9A_RFM_TEST':'1','Q9A_RESIDENT_COMMANDS':'all'})
server_binary=os.environ.get('Q9A_DRIVEWIRE_SERVER',str(root.parents[2]/'DriveWire/swift/.build/release/drivewire-server'))
def port():
 with socket.socket() as s:s.bind(('127.0.0.1',0));return s.getsockname()[1]
class Gate:
 def __init__(self,target):
  self.server=socket.socket();self.server.bind(('127.0.0.1',0));self.server.listen()
  self.port=self.server.getsockname()[1];self.pass_replies=threading.Event();self.pass_replies.set()
  self.held=threading.Event();self.stop=threading.Event();self.requests=bytearray();self.failure=None
  self.target=target;self.thread=threading.Thread(target=self.run,daemon=True);self.thread.start()
 def pause(self):self.held.clear();self.pass_replies.clear()
 def run(self):
  try:
   self.server.settimeout(.1)
   while not self.stop.is_set():
    try:guest,_=self.server.accept();break
    except socket.timeout:continue
   else:return
   with guest,socket.create_connection(('127.0.0.1',self.target)) as host:
    for s in (guest,host):s.setsockopt(socket.IPPROTO_TCP,socket.TCP_NODELAY,1);s.setblocking(False)
    pending=bytearray();sel=selectors.DefaultSelector();sel.register(guest,selectors.EVENT_READ);sel.register(host,selectors.EVENT_READ)
    while not self.stop.is_set():
     for key,_ in sel.select(.005):
      data=key.fileobj.recv(65536)
      if not data:return
      if key.fileobj is guest:
       self.requests.extend(data);host.setblocking(True);host.sendall(data);host.setblocking(False)
      else:
       pending.extend(data)
       if not self.pass_replies.is_set():self.held.set()
     if pending and self.pass_replies.is_set():
      guest.setblocking(True);guest.sendall(pending);guest.setblocking(False);pending.clear()
  except Exception as e:
   if not self.stop.is_set():self.failure=e
 def close(self):self.stop.set();self.thread.join(timeout=2);self.server.close()
def run(timeout):
 with tempfile.TemporaryDirectory() as tmp:
  share=Path(tmp);(share/'DD').mkdir();(share/'DD/empty').touch()
  target=port();serverlog=(out/('timeout-server.log' if timeout else 'server.log')).open('wb')
  server=subprocess.Popen([server_binary,'--tcp-port',str(target),'--rfm-root',str(share)],stdout=serverlog,stderr=subprocess.STDOUT)
  gate=None;p=None;log=bytearray()
  try:
   end=time.monotonic()+10
   while True:
    try:
     with socket.create_connection(('127.0.0.1',target),timeout=.1):pass
     break
    except OSError:
     assert time.monotonic()<end;time.sleep(.02)
   time.sleep(.05);gate=Gate(target)
   p=subprocess.Popen([shutil.which('qemu-system-aarch64') or '/opt/homebrew/bin/qemu-system-aarch64','-machine','virt,gic-version=2','-cpu','cortex-a72','-m','128M','-kernel',str(out/'q9boot.elf'),'-display','none','-monitor','none','-serial','stdio','-global','virtio-mmio.force-legacy=false','-device','virtio-serial-device','-chardev',f'socket,id=dw,host=127.0.0.1,port={gate.port}','-device','virtconsole,chardev=dw'],stdin=subprocess.PIPE,stdout=subprocess.PIPE,stderr=subprocess.STDOUT)
   selector=selectors.DefaultSelector();selector.register(p.stdout,selectors.EVENT_READ)
   def expect(marker,start=0,seconds=8):
    end=time.monotonic()+seconds
    while marker not in log[start:]:
     assert time.monotonic()<end,(marker,bytes(log[-4000:]))
     for key,_ in selector.select(.02):
      data=os.read(key.fd,65536);assert data,bytes(log);log.extend(data)
   def command(text,marker=None):
    start=len(log);p.stdin.write(text.encode()+b'\r');p.stdin.flush()
    echo=text.encode()+b'\r\n';expect(echo,start);begin=log.index(echo,start)+len(echo)
    if marker:expect(marker,begin)
    expect(b'q9> ',log.index(marker,begin)+len(marker) if marker else begin)
    return bytes(log[begin:])
   def launch(name):
    result=command(name+' &',b']\r\n');return int(re.search(rb'\[(\d+)\]',result)[1])
   def stats(pid):
    report=command('procs -bx',b'Preemptions')
    found=re.search(rb'Id '+str(pid).encode()+rb' User ticks (\d+) System ticks (\d+) Preemptions (\d+)',report)
    assert found,report;return tuple(map(int,found.groups()))
   expect(b'q9> ');command('dump -c /dd/empty')
   gate.pause();begin=len(log);a=launch('rfmcheck async-a');assert gate.held.wait(1)
   spinner=launch('spin');before=stats(spinner)
   start=time.monotonic();assert b'console responsive\r\n' in command('echo console responsive',b'console responsive\r\n')
   assert time.monotonic()-start<.5
   command('sleep 20');after=stats(spinner)
   assert after[0]>before[0] and after[2]>before[2],(before,after)
   if timeout:
    expect(b'async failed A\r\n',begin,seconds=4);gate.pass_replies.set()
    assert b'after timeout\r\n' in command('echo after timeout',b'after timeout\r\n')
    command(f'kill {spinner}');command('wait');command('wait')
    assert b'unable to open' in command('dump /dd/empty')
    print('PASS timeout wakes requester; console and CPU-bound processes run throughout',flush=True)
   else:
    b=launch('rfmcheck async-b')
    assert b'/DD/async-b\r' not in gate.requests
    gate.pass_replies.set();expect(b'async done A\r\n',begin);expect(b'async done B\r\n',begin)
    assert (share/'DD/async-a').read_bytes()==b'A'*4096
    assert (share/'DD/async-b').read_bytes()==b'B'*4096
    assert gate.requests.count(b'/DD/async-a\r')==1 and gate.requests.count(b'/DD/async-b\r')==1
    command(f'kill {spinner}');command('wait');command('wait');command('wait')
    # Cancel a queued request without disrupting the active transaction.
    gate.pause();begin=len(log);a=launch('rfmcheck async-a');assert gate.held.wait(1)
    old=gate.requests.count(b'/DD/async-b\r');b=launch('rfmcheck async-b');command(f'kill {b}')
    assert gate.requests.count(b'/DD/async-b\r')==old
    gate.pass_replies.set();expect(b'async done A\r\n',begin);command('wait');command('wait')
    # Cancel an on-wire request; retire that stream and keep the console healthy.
    gate.pause();a=launch('rfmcheck async-a');assert gate.held.wait(1)
    command(f'kill {a}');command('wait');gate.pass_replies.set()
    assert b'after cancel\r\n' in command('echo after cancel',b'after cancel\r\n')
    assert b'unable to open' in command('dump /dd/empty')
    print('PASS delayed replies: console/CPU progress, FIFO/no replay, queued cancel and active cancel',flush=True)
   assert gate.failure is None,gate.failure
   p.stdin.write(b'halt\r');p.stdin.flush();p.wait(timeout=5)
  finally:
   if p and p.poll() is None:p.terminate();p.wait(timeout=5)
   if gate:gate.close()
   server.terminate();server.wait(timeout=5);serverlog.close()
   (out/('timeout-console.log' if timeout else 'console.log')).write_bytes(log)
run(False);run(True)
