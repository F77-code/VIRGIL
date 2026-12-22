"""Run with Python 3 in Windows. No MIDI devices or FL session required."""
from pathlib import Path
import os
import runpy
import sys
from tempfile import TemporaryDirectory
from types import SimpleNamespace
from unittest.mock import patch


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
    midi = SimpleNamespace(SONGLENGTH_MS=0, CT_AudioClip=4, CT_Sampler=0)
    channels = SimpleNamespace()
    ui = SimpleNamespace(launchAudioEditor=lambda *args: calls.append(args),
                         setHintMsg=lambda msg: calls.append('hint'))
    sys.modules.update(midi=midi, mixer=mixer, channels=channels, ui=ui,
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

    def encoded(value):
        return [(value >> i) & 127 for i in (0, 7, 14, 21)]

    def insert(token, expected=(), host=os.getpid()):
        send(data=packet[:6] + encoded(host) + [5] + encoded(token) + [247], expected=expected)

    slots.clear()
    mixer.getTrackCount = lambda: 5
    names = {3: 'Bus'}
    mixer.getTrackName = lambda i: names.get(i, 'Insert ' + str(i))
    routes = [0, 2, 1]
    channels.channelCount = lambda all_channels: len(routes)
    channels.channelNumber = lambda global_index: 1
    channels.getChannelType = lambda i, global_index: midi.CT_AudioClip
    channels.getTargetFxTrack = lambda i, global_index: routes[i]
    transport.getLoopMode = lambda: 0
    transport.isPlaying = lambda: False
    with TemporaryDirectory() as tmp, patch.dict(os.environ, TEMP=tmp), patch.object(sys, 'path', sys.path.copy()):
        root = Path(tmp) / 'Профиль FL'
        midi.__file__ = str(root / 'Shared/Python/Lib/midi.py')
        sys.path.append(str(root / 'Settings/Hardware/VIRGIL'))
        fst = root / 'Presets/Plugin database/Installed/Effects/VST3/VIRGIL.fst'
        relative = os.path.relpath(fst, root / 'Data/System')

        def loaded(track):
            return [(False, '', track, relative, '')]

        insert(1)
        for token in range(1, 13):
            (Path(tmp) / ('VIRGIL-%d-%d.request' % (os.getpid(), token))).touch()
        insert(1, host=os.getpid() + 1)
        transport.isRecording = lambda: True
        insert(1)
        transport.isRecording = lambda: False
        transport.isPlaying = lambda: True
        insert(1)
        transport.isPlaying = lambda: False
        insert(1, ['hint'])
        fst.parent.mkdir(parents=True)
        fst.touch()
        insert(2, loaded(2))
        insert(2)
        slots[2, 4] = ('Reverb',)
        insert(3, loaded(4))
        routes.append(2)
        slots.clear()
        insert(4, loaded(4))
        routes[1] = 0
        slots[4, 24] = ('EQ',)
        insert(5, loaded(5))
        slots[5, 0] = ('Delay',)
        insert(6, ['hint'])
        slots.clear()
        channels.channelNumber = lambda global_index: -1
        insert(7, loaded(4))

        def small_track(t, s):
            if t == 4 or s >= 10:
                raise RuntimeError()
            return False

        plugins.isValid = small_track
        insert(8, loaded(5))
        del midi.__file__
        insert(9, ['hint'])
        del os.environ['TEMP']
        insert(10)
        assert routes == [0, 0, 1, 2]
    print("PASS  FL insert ticket, preset, playback guards, channel routing and free slots")


if __name__ == '__main__':
    check()
