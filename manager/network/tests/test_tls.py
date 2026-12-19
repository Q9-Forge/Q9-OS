"""TLS interoperability without network access or persistent keys."""
from pathlib import Path
import socket
import ssl
import subprocess as sp
import sys
import tempfile

def test(exe,work):
    def openssl(*args):
        sp.run(['openssl',*args],cwd=work,capture_output=True,check=True)
    for ca in ('issuer','other'):
        openssl('req','-newkey','rsa:2048','-nodes','-x509','-days','1','-keyout',ca+'.key',
                '-out',ca+'.pem','-subj','/CN='+ca,'-addext','basicConstraints=critical,CA:TRUE')
        der=ssl.PEM_cert_to_DER_cert((work/(ca+'.pem')).read_text())
        (work/(ca+'.bin')).write_bytes(len(der).to_bytes(2,'big')+der)
    (work/'ext').write_text('subjectAltName=DNS:peer.test\nbasicConstraints=critical,CA:FALSE\n')
    openssl('req','-newkey','rsa:2048','-nodes','-keyout','peer.key','-out','peer.csr','-subj','/CN=peer.test')
    for days in ('1','-1'):
        openssl('x509','-req','-in','peer.csr','-CA','issuer.pem','-CAkey','issuer.key',
                '-set_serial','2',*(['-days','1'] if days=='1' else ['-not_before','200101000000Z','-not_after','200102000000Z']),'-out','peer'+days+'.pem','-extfile','ext')
    expired=ssl.PEM_cert_to_DER_cert((work/'peer-1.pem').read_text())
    (work/'mixed.bin').write_bytes(len(expired).to_bytes(2,'big')+expired+
                                   (work/'issuer.bin').read_bytes())
    def attempt(version,host='peer.test',ca='issuer',days='1',ok=True):
        ctx=ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        ctx.minimum_version=ctx.maximum_version=version
        ctx.load_cert_chain(work/('peer'+days+'.pem'),work/'peer.key')
        names=[]
        ctx.set_servername_callback(lambda sock,name,ctx:names.append(name))
        a,b=socket.socketpair()
        with a,b:
            a.settimeout(6)
            with sp.Popen([exe,work/(ca+'.bin'),host],stdin=b) as child:
                b.close()
                try:
                    with ctx.wrap_socket(a,server_side=True) as conn:
                        assert ok and conn.recv(2)==b'hi'
                        header = (b'HTTP/1.0 200 OK\r\nX-Long: ' + b'x'*1984 +
                                  b'\r\nContent-Length: 65539\r\n\r\n')
                        conn.sendall(header + bytes(range(256))*256 + bytes(range(3)))
                except (ssl.SSLError,ConnectionError):
                    assert not ok
                finally:
                    a.close()
                    code=child.wait(timeout=6)
                assert names==[host] and code==(0 if ok else 1),(version,names,code)
    for version in (ssl.TLSVersion.TLSv1_2,ssl.TLSVersion.TLSv1_3):
        attempt(version)
        attempt(version,ca='mixed')
        attempt(version,host='wrong.test',ok=False)
        attempt(version,ca='other',ok=False)
        attempt(version,days='-1',ok=False)
    print('PASS TLS 1.2/1.3, 65539-byte response with long header, SNI, wrong hostname, untrusted issuer and expired leaf')

if __name__=='__main__':
    with tempfile.TemporaryDirectory() as tmp:
        test(Path(sys.argv[1]).resolve(),Path(tmp))
