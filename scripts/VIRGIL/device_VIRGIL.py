#name=VIRGIL Transport
#supportedDevices=VIRGIL FL
# Dedicated input: VIRGIL FL. No output, polling, filesystem or network.
import midi
import mixer
import plugins
import transport

_last = None


def _matches(track, slot, name):
    return (plugins.isValid(track, slot)
            and plugins.getPluginName(track, slot).startswith('VIRGIL')
            and plugins.getParamCount(track, slot) > 0
            and plugins.getParamName(0, track, slot) == name)


def _local(instance):
    # Windows can deliver the same SysEx to multiple FL Studio processes.
    # Require the live sender in this mixer, including on a cached slot hit.
    global _last
    name = 'VLink ' + str(instance)
    tracks = mixer.trackCount()
    if _last and _last[0] < tracks and _matches(_last[0], _last[1], name):
        return True
    for track in range(tracks):
        for slot in range(10):
            if _matches(track, slot, name):
                _last = (track, slot)
                return True
    _last = None
    return False


def _value(data, start):
    return sum(data[start + i] << (7 * i) for i in range(4))


def OnSysEx(event):
    data = bytes(event.sysex)
    if len(data) != 16 or data[:6] != b'\xf0\x7dVRG\x01' or data[-1] != 247:
        return
    event.handled = True
    if max(data[6:15]) > 127 or transport.isRecording() or transport.getLoopMode() != 1:
        return
    command = data[10]
    ms = _value(data, 11)
    if command not in (1, 2, 3, 4) or ms > 94400000 or not _local(_value(data, 6)):
        return
    if command in (3, 4) and transport.isPlaying():
        transport.stop()
    if command != 3:
        if ms >= transport.getSongLength(midi.SONGLENGTH_MS):
            return
        transport.setSongPos(ms, midi.SONGLENGTH_MS)
    if command == 2 and not transport.isPlaying():
        transport.start()
