"""Run with Python 3 in Windows. No MIDI devices or FL session required."""
from pathlib import Path
import runpy
import sys
from types import SimpleNamespace


def check():
    calls = []
    slots = {}
    mixer = SimpleNamespace(trackCount=lambda: 12)
    plugins = SimpleNamespace(
        isValid=lambda t, s: (t, s) in slots,
        getPluginName=lambda t, s: slots[t, s][0],
        getParamCount=lambda t, s: len(slots[t, s]) - 1,
        getParamName=lambda i, t, s: slots[t, s][i + 1])
    transport = SimpleNamespace(
        isRecording=lambda: False, isPlaying=lambda: False,
        getLoopMode=lambda: 1, getSongLength=lambda unit: 10000,
        setSongPos=lambda pos, unit: calls.append((pos, unit)),
        start=lambda: calls.append("start"), stop=lambda: calls.append("stop"))
    sys.modules.update(midi=SimpleNamespace(SONGLENGTH_MS=0), mixer=mixer,
                       plugins=plugins, transport=transport)
    script = Path(__file__).resolve().parents[1] / 'scripts/VIRGIL/device_VIRGIL.py'
    receive = runpy.run_path(str(script))['OnSysEx']

    # Same captured packet as the WinMM unit test. The destination is at 2 s.
    packet = [240, 125, 86, 82, 71, 1, 60, 63, 82, 82, 2, 80, 15, 0, 0, 247]

    def send(command=2, expected=(), data=None, handled=True):
        message = packet.copy() if data is None else data
        if data is None:
            message[10] = command
        event = SimpleNamespace(sysex=message, handled=False)
        calls.clear()
        receive(event)
        assert event.handled == handled and calls == list(expected), (message, calls)

    send(data=[], handled=False)
    for i in (0, 1, 5, 15):
        bad = packet.copy()
        bad[i] -= 1
        send(data=bad, handled=False)
    slots[1, 1] = ('Different plugin', 'VLink 173318076')
    slots[2, 2] = ('VIRGIL',)
    slots[3, 0] = ('VIRGIL', 'VLink 3')
    send()
    slots[6, 0] = ('VIRGIL', 'VLink 173318076')
    seek = (2000, 0)
    send(2, (seek, 'start'))
    send(1, (seek,))
    send(3)
    send(4, (seek,))
    transport.isPlaying = lambda: True
    send(2, (seek,))
    send(3, ('stop',))
    send(4, ('stop', seek))
    slots[8, 9] = slots.pop((6, 0))
    send(1, (seek,))
    mixer.trackCount = lambda: 5
    send()
    mixer.trackCount = lambda: 12
    send(0)
    send(5)
    for byte in (128, 255):
        bad = packet.copy()
        bad[7] = byte
        send(data=bad)
    send(data=packet[:11] + [127] * 4 + [247])
    transport.getLoopMode = lambda: 0
    send(3)
    transport.getLoopMode = lambda: 1
    transport.isRecording = lambda: True
    for cmd in range(1, 5):
        send(cmd)
    transport.isRecording = lambda: False
    transport.getSongLength = lambda unit: 2000
    send(2)
    send(4, ('stop',))
    transport.getSongLength = lambda unit: 94400001
    send(data=packet[:11] + [0] * 4 + [247], expected=((0, 0),))
    pos = 94400000
    send(data=packet[:11] + [(pos >> i) & 127 for i in (0, 7, 14, 21)] + [247],
         expected=((pos, 0),))
    print("PASS  FL script, sender identity, bounds, recording and PAT guards")


if __name__ == '__main__':
    check()
