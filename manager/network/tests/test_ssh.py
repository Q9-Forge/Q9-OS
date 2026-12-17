"""OpenSSH interoperability against one isolated loopback connection per case."""
from pathlib import Path
import base64
import socket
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
    def attempt(target=None,key='client',ok=True):
        with socket.socket() as listener:
            listener.bind(('127.0.0.1',0))
            listener.listen(1)
            listener.settimeout(5)
            port=listener.getsockname()[1]
            args=['scp' if target else 'ssh','-F','/dev/null','-o','BatchMode=yes',
                  '-o','IdentitiesOnly=yes','-i',key,'-o','HostKeyAlias=q9-test',
                  '-o','UserKnownHostsFile=known','-o','StrictHostKeyChecking=yes',
                  '-o',f'Port={port}']
            args+=['sample','q9@127.0.0.1:'+target] if target else ['-T','q9@127.0.0.1']
            with sp.Popen(args,cwd=root,stdin=sp.PIPE,stdout=sp.PIPE,stderr=sp.PIPE) as client:
                with listener.accept()[0] as conn:
                    with sp.Popen([exe],cwd=root,stdin=conn,stderr=sp.PIPE) as server:
                        conn.close()
                        try:
                            out,err=client.communicate(None if target else b'ping\n',timeout=10)
                            status=server.wait(timeout=3)
                        finally:
                            if client.poll() is None: client.kill()
                            if server.poll() is None: server.kill()
                        assert (status==0)==ok and (client.returncode==0)==ok, (status,client.returncode,err,server.stderr.read())
                        if ok and not target: assert out==b'pong\n'
    attempt(key='wrong',ok=False)
    attempt()
    attempt('netip')
    (root/'sample').write_bytes(b'X'*65539)
    attempt('netip',ok=False)
    (root/'sample').write_bytes(b'X'*65540)
    attempt('netip',ok=False)
    attempt('other',ok=False)
    attempt('../netip',ok=False)
    print('PASS OpenSSH shell channel, wrong key rejection, scp binary upload and destination restrictions')

if __name__=='__main__':
    with tempfile.TemporaryDirectory() as tmp:
        test(Path(tmp),Path(sys.argv[1]).resolve())
