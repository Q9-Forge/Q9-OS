"""OpenSSH interoperability against one isolated loopback connection per case."""
from pathlib import Path
import base64
import socket
import struct
import subprocess as sp
import sys
import tempfile

def test(root,exe):
    def run(*args):
        return sp.run(args,cwd=root,check=True,capture_output=True).stdout
    for key in ('client','wrong','host'):
        run('ssh-keygen','-q','-t','ecdsa','-b','256','-m','PEM','-N','','-f',key)
    run('openssl','ec','-param_enc','named_curve','-in','host','-outform','DER','-out','host.der')
    (root/'blob').write_bytes(base64.b64decode((root/'client.pub').read_bytes().split()[1]))
    (root/'known').write_bytes(b'q9-test '+(root/'host.pub').read_bytes())
    (root/'sample').write_bytes(bytes(i%256 for i in range(65539)))
    def attempt(target=None,key='client',ok=True,download=False,raw=None,command=None):
        with socket.socket() as listener:
            listener.bind(('127.0.0.1',0))
            listener.listen(1)
            listener.settimeout(5)
            port=listener.getsockname()[1]
            args=['scp' if target else 'ssh','-F','/dev/null','-o','BatchMode=yes',
                  '-o','IdentitiesOnly=yes','-i',key,'-o','HostKeyAlias=q9-test',
                  '-o','UserKnownHostsFile=known','-o','StrictHostKeyChecking=yes',
                  '-o',f'Port={port}']
            remote='q9@127.0.0.1:'+(target or '')
            args+=(['-X','nrequests=1','-X','buffer=16384']+([remote,'copy'] if download else ['sample',remote])
                   if target else ['-T','q9@127.0.0.1'])
            if command: args.append(command)
            if raw: args=[*args[:-1],"-s",args[-1],"sftp"]
            with sp.Popen(args,cwd=root,stdin=sp.PIPE,stdout=sp.PIPE,stderr=sp.PIPE) as client:
                with listener.accept()[0] as conn:
                    with sp.Popen([exe],cwd=root,stdin=conn,stderr=sp.PIPE) as server:
                        conn.close()
                        try:
                            out,err=client.communicate(raw or (None if target else b'ping\n'),timeout=10)
                            status=server.wait(timeout=3)
                        finally:
                            if client.poll() is None: client.kill()
                            if server.poll() is None: server.kill()
                        if command and ok:
                            assert status==0 and client.returncode==37 and out==b'ok', (status,client.returncode,out,err)
                            return
                        assert (status==0)==ok and (client.returncode==0)==ok, (status,client.returncode,err,server.stderr.read())
                        if raw: assert b'Q' in out and not (root/'stage').exists() and not (root/'result').exists()
                        if ok and not target: assert out==b'pong\n'
    attempt(key='wrong',ok=False)
    attempt()
    attempt(command='sample -x foo')
    attempt(command='sample -x foo',key='wrong',ok=False)
    for bad in ['sample | foo','sample >foo','../sample','sample\rfoo','sample;foo','x'*512]:
        attempt(command=bad,ok=False)
    attempt('netip')
    (root/'sample').write_bytes(b'X'*65539)
    attempt('netip',ok=False)
    (root/'sample').write_bytes(b'X'*65540)
    attempt('netip',ok=False)
    attempt('other',ok=False)
    attempt('../netip',ok=False)
    for bad in ['/dd/SYS/sshhost.der','/dd/scripts/../SYS/key','/dd/scripts//file',
                '/dd/q9boot','/dd/MODULES/netip','/dd/scripts/a.']:
        attempt(bad,ok=False)
    path='/dd/scripts/test.bin'
    def packet(kind,seq,body=b''):
        return struct.pack('>IBI',5+len(body),kind,seq)+body
    def string(data):
        return struct.pack('>I',len(data))+data
    start=packet(1,3)+packet(3,1,string(path.encode())+struct.pack('>II',26,0))
    write=packet(6,2,string(b'Q')+struct.pack('>Q',0)+string(b'partial'))
    attempt(raw=start+write,ok=False)
    attempt(raw=start+write+write,ok=False)
    for data in [b'', bytes(range(256))*4100+b'end']:
        (root/'sample').write_bytes(data)
        attempt(path)
        attempt(path,ok=False)
        assert (root/'result').read_bytes()==data
        attempt(path,download=True)
        assert (root/'copy').read_bytes()==data
        (root/'result').unlink()
        (root/'copy').unlink()
    print('PASS OpenSSH shell channel, wrong key rejection, scp round trips, interrupted writes and destination restrictions')

if __name__=='__main__':
    with tempfile.TemporaryDirectory() as tmp:
        test(Path(tmp),Path(sys.argv[1]).resolve())
