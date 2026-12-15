"""Synchronous QEMU monitor commands for console tests."""
import json


def qmp(stream):
    assert 'QMP' in json.loads(stream.readline())

    def execute(name, **arguments):
        stream.write(json.dumps(dict(execute=name, arguments=arguments)).encode() + b'\n')
        stream.flush()
        while True:
            reply = json.loads(stream.readline())
            if 'event' not in reply:
                assert 'return' in reply, reply
                return reply['return']

    execute('qmp_capabilities')
    return execute


def mouse_controls(execute, window):
    import time
    def move(dx, dy, expected):
        execute('human-monitor-command', **{'command-line': f'mouse_move {dx} {dy}'})
        time.sleep(.15)
        window('/w1 mouse', expected)

    def button(down):
        execute('input-send-event', events=[
            {'type':'btn', 'data':{'button':'left', 'down':down}}])
        time.sleep(.15)
        window('/w1 mouse', b'buttons 1' if down else b'buttons 0')

    return move, button
