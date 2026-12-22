#name=VIRGIL Transport
#supportedDevices=VIRGIL FL
# Dedicated input: VIRGIL FL. No path is accepted from a MIDI message.
import os
import sys
import channels
import midi
import mixer
import plugins
import transport
import ui

_last = None
_ticket = None


def _preset():
    # FL resolves the preset argument relative to its own Data/System folder.
    # Only use the installed VIRGIL entry created by FL's plugin scan.
    base = os.path.abspath(os.path.join(os.path.dirname(midi.__file__), '../../../Data/System'))
    for folder in sys.path:
        if os.path.basename(os.path.normpath(folder)).lower() != 'virgil':
            continue
        fst = os.path.abspath(os.path.join(folder, '../../../Presets/Plugin database/Installed/Effects/VST3/VIRGIL.fst'))
        if os.path.isfile(fst):
            return os.path.relpath(fst, base)
    return None


def _free(track):
    for slot in range(25):
        try:
            if plugins.isValid(track, slot):
                return False
        except RuntimeError:
            # FL 26 mixer tracks may have fewer than 25 slots.
            return slot >= 10
    return True


def _target():
    count = mixer.getTrackCount()
    routes = [channels.getTargetFxTrack(i, True) for i in range(channels.channelCount(1))]
    selected = channels.channelNumber(1)
    if 0 <= selected < len(routes) and channels.getChannelType(selected, True) in (midi.CT_AudioClip, midi.CT_Sampler):
        track = routes[selected]
        if 0 < track <= count and routes.count(track) == 1 and _free(track):
            return track
    # A separate editing insert keeps the source routing and Master intact.
    for track in range(1, count + 1):
        if track not in routes and mixer.getTrackName(track) in ('', 'Insert ' + str(track)) and _free(track):
            return track
    return None


def _insert(host, token):
    global _ticket
    if host != os.getpid() or _ticket == token or transport.isPlaying():
        return
    temp = os.getenv('TEMP')
    if not temp or not os.path.isfile(os.path.join(temp, 'VIRGIL-%d-%d.request' % (host, token))):
        return
    _ticket = token
    try:
        preset = _preset()
        track = _target()
        if preset and track:
            ui.launchAudioEditor(False, '', track, preset, '')
            return
    except (OSError, ValueError, RuntimeError, AttributeError):
        pass
    ui.setHintMsg('VIRGIL: refresh the plugin list or add the effect to a dedicated vocal insert.')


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
    if max(data[6:15]) > 127 or transport.isRecording():
        return
    command = data[10]
    ms = _value(data, 11)
    if command == 5:
        _insert(_value(data, 6), ms)
        return
    if transport.getLoopMode() != 1 or command not in (1, 2, 3, 4) or ms > 94400000 or not _local(_value(data, 6)):
        return
    if command in (3, 4) and transport.isPlaying():
        transport.stop()
    if command != 3:
        if ms >= transport.getSongLength(midi.SONGLENGTH_MS):
            return
        transport.setSongPos(ms, midi.SONGLENGTH_MS)
    if command == 2 and not transport.isPlaying():
        transport.start()
