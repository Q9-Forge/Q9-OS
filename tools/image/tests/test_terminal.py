"""No radio or serial connection required. Exercise fragmenting the wire
protocol, transferring the open sockets and keeping the session counters."""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import contextlib
import hmac
import secrets
import socket
import sys

sys.path.insert(0,str(Path(__file__).resolve().parents[1]))
import q9term as q


def peer(sock,key,unit):
    def read(kind,seq):
        header=q.receive(sock,8)
        u,k,i,n=q.HEADER.unpack(header)
        assert (u,k,i)==(unit,kind,seq)
        data=q.receive(sock,n)
        assert q.receive(sock,32)==hmac.digest(key,header+data,'sha256')
        return data

    def send(kind,seq,data):
        block=q.HEADER.pack(unit+128,kind,seq,len(data))+data
        block+=hmac.digest(key,block,'sha256')
        for pos in range(0,len(block),7):
            sock.sendall(block[pos:pos+7])

    with sock:
        sock.settimeout(5)
        read(q.OPEN,0)
        send(q.OPEN,0,b'')
        send(q.DATA,1,b'q9$ ')
        message=read(q.DATA,1)
        send(q.DATA,2,message+b'\n'+message[5:]+b'\nq9$ ')
        assert read(q.DATA,2)==b'exit\r'
        send(q.CLOSE,3,b'')


def test_handoff():
    with ThreadPoolExecutor(2) as workers, contextlib.ExitStack() as stack:
        key=secrets.token_bytes(32)
        sessions=[]
        tasks=[]
        for unit in range(2):
            a,b=socket.socketpair()
            tasks.append(workers.submit(peer,b,key,unit))
            sessions.append(q.Session(stack.enter_context(a),key,unit))
        q.verify(sessions)
        for session in sessions:
            a,b=socket.socketpair()
            with a,b:
                state=q.HANDOFF.pack(session.key,session.unit,session.tx,session.rx)
                assert socket.send_fds(a,[state],[session.sock.fileno()])==len(state)
                msg,fds,_,_=socket.recv_fds(b,len(state),1)
                with socket.socket(fileno=fds[0]) as client:
                    client.settimeout(5)
                    moved=q.Session(client,*q.HANDOFF.unpack(msg))
                    moved.send(q.DATA,b'exit\r')
                    assert moved.read()[0]==q.CLOSE
        for task in tasks:
            task.result()
    print('PASS local descriptor transfer and fragmented terminal records')


if __name__=='__main__':
    test_handoff()
