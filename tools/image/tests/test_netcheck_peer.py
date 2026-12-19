"""Loopback transport test. No LAN interface or physical board is used."""
from pathlib import Path
import socket
import struct
import sys
import threading
import time
sys.path.insert(0,str(Path(__file__).resolve().parents[1]))
import netcheck_peer as peer

def test(packet):
    local='127.0.0.1'
    with socket.socket(socket.AF_INET,socket.SOCK_DGRAM) as udp, socket.socket() as tcp, \
         socket.socket(socket.AF_INET,socket.SOCK_DGRAM) as client:
        if sys.platform == 'darwin':
            for sock in (tcp,udp):
                peer.bind_interface(sock,'lo0')
        tcp.bind((local,0))
        addr=tcp.getsockname()
        tcp.listen(1)
        udp.bind(addr)
        client.settimeout(2)
        worker=threading.Thread(target=peer.serve,args=(packet,udp,tcp,local,time.monotonic()+3))
        worker.start()
        try:
            client.connect(addr)
            client.send(peer.CHECK)
            assert client.recv(64)==peer.READY
            with socket.create_connection(addr,timeout=2) as stream:
                stream.sendall(peer.CHECK[:3])
                stream.sendall(peer.CHECK[3:])
                data=bytearray()
                while block:=stream.recv(8):
                    data.extend(block)
                assert data==peer.READY
            copy=bytearray()
            while len(copy)<len(packet):
                length=min(448,len(packet)-len(copy))
                request=struct.pack('!IH',len(copy),length)
                client.send(request)
                reply=client.recv(512)
                assert reply[:4]==request[:4] and len(reply)==length+4
                copy.extend(reply[4:])
            assert copy==packet
            for at,n in [(0,449),(0,0),(len(packet),1),(2**32-1,448)]:
                assert peer.respond(packet,struct.pack('!IH',at,n)) is None
        finally:
            worker.join()
        print('PASS loopback TCP, UDP and byte-exact package retrieval')
if __name__=='__main__':
    test(peer.load(Path(sys.argv[1])))
