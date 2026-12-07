#!/usr/bin/env python3
"""Exercise terminal-generated SIGINT and interactive recovery with a PTY."""
import os
import pty
import select
import signal
import sys
import time

pid, terminal = pty.fork()
if pid == 0:
    os.execv(sys.argv[1], [sys.argv[1], '-i'])


def expect(marker):
    output = b''
    deadline = time.monotonic() + 5
    while marker not in output:
        remaining = deadline - time.monotonic()
        assert remaining > 0, output
        assert select.select([terminal], [], [], remaining)[0], output
        output += os.read(terminal, 4096)
    return output


def send(text):
    os.write(terminal, text)


try:
    expect(b'sash> ')
    send(b'x = 7\n')
    expect(b'sash> ')
    # Interrupt a loop deep in a function and roll back its global writes.
    send(b'fun spin()\n   x = 99\n   while (true) do\n   done\n   return 0\nend\n')
    expect(b'sash> ')
    send(b'(spin)\n')
    expect(b'(spin)')
    time.sleep(0.2)
    send(b'\x03')
    output = expect(b'sash> ')
    assert b'evaluation interrupted' in output, output
    send(b'(x)\n')
    assert b'\r\n7\r\n' in expect(b'sash> ')
    # Empty loops also need a cancellation check.
    send(b'while (true) do\ndone\n')
    expect(b'...> ')
    time.sleep(0.2)
    send(b'\x03')
    assert b'evaluation interrupted' in expect(b'sash> ')
    send(b'sleep 30\n')
    expect(b'sleep 30')
    time.sleep(0.2)
    send(b'\x03')
    assert b'command sleep cancelled' in expect(b'sash> ')
    # All pipeline processes receive the terminal signal. The OR operand
    # must not execute after an interrupted left operand.
    send(b'sleep 30 | cat || echo unexpected-fallback\n')
    expect(b'unexpected-fallback')  # terminal echo, before interruption
    time.sleep(0.2)
    send(b'\x03')
    output = expect(b'sash> ')
    assert b'unexpected-fallback' not in output, output
    assert b'pipeline cancelled' in output, output
    send(b'captured = "original"\n')
    expect(b'sash> ')
    send(b'captured = $(sleep 30)\n')
    expect(b'$(sleep 30)')
    time.sleep(0.2)
    send(b'\x03')
    assert b'command substitution cancelled' in expect(b'sash> ')
    send(b'echo captured\n')
    output = expect(b'sash> ')
    assert b'\r\noriginal\r\n' in output, output
    send(b'(42)\n')
    output = expect(b'sash> ')
    assert b'\r\n42\r\n' in output, output
    # At the prompt SIGINT retains its normal terminating behavior.
    send(b'\x03')
    _, status = os.waitpid(pid, 0)
    assert os.waitstatus_to_exitcode(status) == -signal.SIGINT, status
    pid = None
    print('SIGINT recovery passed')
finally:
    if pid is not None:
        try:
            os.killpg(pid, signal.SIGKILL)
        except ProcessLookupError:
            pass
        os.waitpid(pid, 0)
    os.close(terminal)
