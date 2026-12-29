# SPDX-License-Identifier: GPL-2.0-or-later
"""Unit tests that need no firmware (pytest, or run with python)."""
import json
import os
import random
import struct
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(HERE))

from elekloader import devices, elemod, link, syx         # noqa: E402
from elekloader.codec import aplib, elz, transport       # noqa: E402

FRAMING0 = bytes.fromhex('f000203c0a007f010500017200000000f7')[:15] + b'\xf7'
FRAMING1 = bytes.fromhex('f000203c0a007f020500017200000000f7')[:15] + b'\xf7'


def test_requirements_are_ticked_with_a_mod():
    from elekloader.gui import with_requirements
    d = {
        'lib/slicer.elemod': {'id': 'slicer', 'fits': True, 'requires': ['core']},
        'lib/health.elemod': {'id': 'health', 'fits': True, 'requires': ['core']},
        'app/core-2.0a.elemod': {'id': 'core', 'fits': True, 'requires': []},
        'lib/core-1.0.elemod': {'id': 'core', 'fits': False, 'requires': []},
        'lib/opts.elemod': {'id': 'opts', 'fits': True, 'requires': ['core', 'fast']},
    }
    # core comes with the first mod that needs it: the one made for this firmware
    assert with_requirements(d, set(), 'lib/slicer.elemod') == {
        'lib/slicer.elemod', 'app/core-2.0a.elemod'}
    # an enabled core is not doubled
    on = {'lib/slicer.elemod', 'app/core-2.0a.elemod'}
    assert with_requirements(d, on, 'lib/health.elemod') == on | {'lib/health.elemod'}
    # a requirement nothing provides is left for the check to report
    assert with_requirements(d, set(), 'lib/opts.elemod') == {
        'lib/opts.elemod', 'app/core-2.0a.elemod'}
    # a mod that requires nothing adds only itself
    assert with_requirements(d, set(), 'app/core-2.0a.elemod') == {'app/core-2.0a.elemod'}


def test_versions_sort_and_the_core_a_build_takes():
    order = ['', '0.13a', '0.13b', '2', '2.0', '2.0a', '2.1', '2.9', '2.10', '3.0', '10.0']
    assert sorted(reversed(order), key=elemod.version_key) == order
    # the newest, whatever the mods need: each core keeps all of the one before it
    assert elemod.pick_core(['2.1', '3.0', '2.0a']) == 1
    assert elemod.pick_core(['2.1', '3.0', '2.0a'], '2.1') == 1
    assert elemod.pick_core(['2.1', '3.0', '3.1'], '3.0') == 2
    assert elemod.pick_core(['2.1', '2.1']) == 1                 # the last of equals
    assert elemod.pick_core(['2.1', '3.0'], '3.1') is None
    assert elemod.pick_core(['2.0a', '2.2', '2.3', '3.0']) == 3
    assert elemod.pick_core(['2.0a', '2.2', '2.10', '2.3']) == 2   # versions as numbers
    assert elemod.pick_core([]) is None
    # fits: whether each core's RAM holds the mods (the Digitone's 4.0 has 1.25 MB, 2.3 and 3.2 128 KB)
    dn = ['2.3', '3.2', '4.0', '4.1']
    assert elemod.pick_core(dn, None, [True] * 4) == 3
    assert elemod.pick_core(dn, '3.2', [True] * 4) == 3
    assert elemod.pick_core(dn, None, [True, True, False, False]) == 1     # the newest that holds them
    assert elemod.pick_core(dn, '3.2', [True, False, False, False]) == 3  # none new enough holds: the newest
    assert elemod.pick_core(dn, '4.1', [True, True, False, True]) == 3
    assert elemod.pick_core(dn, '5.0', [True] * 4) is None


def test_a_selection_too_big_for_its_core_takes_one_with_more_ram():
    from elekloader.gui import one_core, with_requirements
    kb = 1024
    d = {
        'app/core-dn1-2.3.elemod': {'id': 'core', 'version': '2.3', 'fits': True, 'requires': [],
                                    'ram_bound': 4 * kb, 'ram_area': 128 * kb},
        'app/core-dn1-3.2.elemod': {'id': 'core', 'version': '3.2', 'fits': True, 'requires': [],
                                    'ram_bound': 6 * kb, 'ram_area': 128 * kb},
        'app/core-dn1-4.0.elemod': {'id': 'core', 'version': '4.0', 'fits': True, 'requires': [],
                                    'ram_bound': 6 * kb, 'ram_area': 1280 * kb},
        'lib/tiny.elemod': {'id': 'tiny', 'fits': True, 'requires': ['core'], 'ram_bound': kb},
        'lib/whole.elemod': {'id': 'whole', 'fits': True, 'format': 1},
        'lib/huge.elemod': {'id': 'huge', 'fits': True, 'requires': ['core'], 'needs_core': '3.2',
                            'ram_bound': 2000 * kb},
    }
    for i in range(1, 6):                          # five pedals of 30 KB that need core 3.2
        d['lib/pedal%d.elemod' % i] = {'id': 'pedal%d' % i, 'fits': True, 'requires': ['core'],
                                       'needs_core': '3.2', 'ram_bound': 30 * kb}
    c23, c32, c40 = 'app/core-dn1-2.3.elemod', 'app/core-dn1-3.2.elemod', 'app/core-dn1-4.0.elemod'
    pedals = ['lib/pedal%d.elemod' % i for i in range(1, 6)]
    # a build takes the newest core, 4.0, for a small selection too
    on = set()
    for k, p in enumerate(pedals):
        on = with_requirements(d, on, p)
        assert on == set(pedals[:k + 1]) | {c40}, on
    assert with_requirements(d, set(), 'lib/tiny.elemod') == {'lib/tiny.elemod', c40}
    # a core chosen by hand that will do is kept
    assert with_requirements(d, {c32}, pedals[0]) == {c32, pedals[0]}
    assert with_requirements(d, {c23}, 'lib/tiny.elemod') == {c23, 'lib/tiny.elemod'}
    # with 3.2 chosen by hand: up to 120 KB + 3.2's 6 KB, 3.2 holds them; 150 KB, 4.0 in its place
    on = {c32}
    for k, p in enumerate(pedals[:4]):
        on = with_requirements(d, on, p)
        assert on == set(pedals[:k + 1]) | {c32}, on
    assert with_requirements(d, on, pedals[4]) == set(pedals) | {c40}
    # exactly 3.2's area: 3.2 is kept; a byte more: 4.0
    d['lib/edge.elemod'] = {'id': 'edge', 'fits': True, 'requires': ['core'], 'needs_core': '3.2',
                            'ram_bound': 122 * kb}
    assert with_requirements(d, {c32}, 'lib/edge.elemod') == {'lib/edge.elemod', c32}
    d['lib/edge.elemod']['ram_bound'] += 1
    assert with_requirements(d, {c32}, 'lib/edge.elemod') == {'lib/edge.elemod', c40}
    # held by no core: the newest, or the one chosen by hand, for the check to say how much RAM is over
    assert with_requirements(d, set(), 'lib/huge.elemod') == {'lib/huge.elemod', c40}
    assert with_requirements(d, {c32}, 'lib/huge.elemod') == {'lib/huge.elemod', c32}
    # a file with no ram_bound (a whole build, an unreadable file) counts as nothing
    assert with_requirements(d, {'lib/whole.elemod', c23}, 'lib/tiny.elemod') == {
        'lib/whole.elemod', 'lib/tiny.elemod', c23}
    # the first run's ticks: one core, the newest
    assert one_core(d, {c23, c32, c40} | set(pedals)) == set(pedals) | {c40}
    assert one_core(d, {c23, c32, c40, 'lib/tiny.elemod'}) == {c40, 'lib/tiny.elemod'}


def test_a_mod_that_needs_core_3_ticks_core_3():
    from elekloader.gui import one_core, with_requirements
    d = {
        'app/core-2.1.elemod': {'id': 'core', 'version': '2.1', 'fits': True, 'requires': []},
        'app/core-3.0.elemod': {'id': 'core', 'version': '3.0', 'fits': True, 'requires': []},
        'lib/health.elemod': {'id': 'health', 'fits': True, 'requires': ['core']},
        'lib/pages.elemod': {'id': 'pages', 'fits': True, 'requires': ['core'],
                             'needs_core': '3.0'},
        'lib/nb.elemod': {'id': 'nb', 'fits': True, 'requires': ['core', 'pages'],
                          'needs_core': '3.0'},
        'lib/later.elemod': {'id': 'later', 'fits': True, 'requires': ['core'],
                             'needs_core': '4.0'},
    }
    c21, c30 = 'app/core-2.1.elemod', 'app/core-3.0.elemod'
    # what needs nothing from 3.0 builds on 3.0 too: the newest core
    assert with_requirements(d, set(), 'lib/health.elemod') == {'lib/health.elemod', c30}
    # a core chosen by hand that will do is kept
    assert with_requirements(d, {c21}, 'lib/health.elemod') == {c21, 'lib/health.elemod'}
    assert with_requirements(d, {c30}, 'lib/health.elemod') == {c30, 'lib/health.elemod'}
    # what needs 3.0 brings it, through its requirements too, in place of 2.1 chosen by hand
    assert with_requirements(d, {'lib/health.elemod', c21}, 'lib/nb.elemod') == {
        'lib/health.elemod', 'lib/nb.elemod', 'lib/pages.elemod', c30}
    # none new enough: the newest, for the check to say why
    assert with_requirements(d, set(), 'lib/later.elemod') == {'lib/later.elemod', c30}
    assert with_requirements(d, {c21}, 'lib/later.elemod') == {'lib/later.elemod', c21}
    # the first run's ticks: one core, the newest
    assert one_core(d, {c21, c30, 'lib/health.elemod'}) == {c30, 'lib/health.elemod'}
    assert one_core(d, {c21, c30, 'lib/pages.elemod'}) == {c30, 'lib/pages.elemod'}


def test_a_digitone_machine_ticks_machines_and_its_core():
    """The shop's machines-dn1 (id machines, needs core-dn1 3.1) comes with a
    machine mod that requires it, and the core the shop lists that will do
    (3.2, not 2.3) with them."""
    from elekloader.gui import with_requirements
    d = {
        'app/core-dn1-2.3.elemod': {'id': 'core', 'version': '2.3', 'fits': True, 'requires': []},
        'app/core-dn1-3.2.elemod': {'id': 'core', 'version': '3.2', 'fits': True, 'requires': []},
        'lib/machines-0.1.elemod': {'id': 'machines', 'fits': True, 'requires': ['core'],
                                    'needs_core': '3.1'},
        'lib/dnsine-1.0.elemod': {'id': 'dnsine', 'fits': True, 'requires': ['core', 'machines']},
        'lib/tables.elemod': {'id': 'tables', 'fits': True, 'requires': ['core']},
    }
    c23, c32 = 'app/core-dn1-2.3.elemod', 'app/core-dn1-3.2.elemod'
    assert with_requirements(d, set(), 'lib/dnsine-1.0.elemod') == {
        'lib/dnsine-1.0.elemod', 'lib/machines-0.1.elemod', c32}
    # beside 2.3 chosen by hand, the machine brings machines and moves the build to 3.2
    assert with_requirements(d, {'lib/tables.elemod', c23}, 'lib/dnsine-1.0.elemod') == {
        'lib/tables.elemod', 'lib/dnsine-1.0.elemod', 'lib/machines-0.1.elemod', c32}


def test_8in7_round_trip():
    rnd = random.Random(1)
    for n in (0, 1, 6, 7, 8, 13, 14, 101, 250):
        data = bytes(rnd.getrandbits(8) for _ in range(n))
        enc = transport.encode_8in7(data)
        out, k = bytearray(), 0
        while k < len(enc):
            ms = enc[k]
            k += 1
            for m in range(7):
                if k >= len(enc):
                    break
                out.append(enc[k] | (0x80 if (ms >> (6 - m)) & 1 else 0))
                k += 1
        assert bytes(out) == data and all(b < 0x80 for b in enc)


def test_packer_round_trip():
    rnd = random.Random(2)
    cases = [b'', b'A', bytes(range(256)) * 3, b'\x00' * 5000,
             bytes(rnd.getrandbits(8) for _ in range(3000)),
             (b'ColdFire' * 400 + bytes(rnd.getrandbits(8) for _ in range(700))) * 3]
    for data in cases:
        packed = aplib.pack_section(data)
        assert syx.classify(packed) == 'packed'
        assert elz.depack_section(packed) == data


def _container(sections):
    """[(id, dest, stored)] -> a container laid out like the mk1 files."""
    cont = bytearray(0x80)
    cont[:4] = b'ELE3'
    cont[0x14:0x18] = b'1.00'
    struct.pack_into('>I', cont, 0x1C, len(sections))
    for i, (sid, dest, data) in enumerate(sections):
        struct.pack_into('>IIII', cont, 0x20 + 16 * i, sid, len(cont), len(data), dest)
        cont += data
        cont += bytes(-len(cont) % 16)
    return bytes(cont)


def test_transport_and_parser_round_trip():
    body = b'main os image ' * 300
    cont = _container([(5, 0, b'meta'), (3, 0x40000400, aplib.pack_section(body)),
                       (4, 0x80000400, struct.pack('>II', 16, 0) + bytes(range(1, 17)))])
    stream = struct.pack('>II', len(cont), transport.content_checksum(cont)) + cont
    raw = transport.encode_syx(stream, 0x0A, FRAMING0, FRAMING1)
    s = syx.Syx(raw)
    assert s.container == cont and not any(s.tail)
    assert [t[0] for t in s.table] == [5, 3, 4]
    assert s.section(3) == body and s.section(4) == bytes(range(1, 17)) and s.version == '1.00'
    for m in s.data:
        assert transport.packet_checksum(m[1:-1], s.k) == m[-2]
    n = (s.framing[0][12] << 14) | (s.framing[0][13] << 7) | s.framing[0][14]
    assert n == len(s.data)


def test_a_longer_section_table_moves_the_data_start():
    """Seven sections (the Digitone mk1's) end the table at 0x90, and the data
    starts at 0xA0: the reader finds it there and the writer keeps it."""
    body = b'another main os ' * 300
    secs = [(5, 0, b'meta'), (2, 0x02000802, b'boot' * 10), (3, 0x40000400, aplib.pack_section(body)),
            (4, 0x80000400, b'upd' * 7), (6, 0, b'six'), (7, 0, b'dsp' * 40), (8, 0, b'eight')]
    cont = bytearray(0xA0)
    cont[:4] = b'ELE3'
    cont[0x14:0x18] = b'1.43'
    struct.pack_into('>I', cont, 0x1C, len(secs))
    for i, (sid, dest, data) in enumerate(secs):
        struct.pack_into('>IIII', cont, 0x20 + 16 * i, sid, len(cont), len(data), dest)
        cont += data
        cont += bytes(-len(cont) % 16)
    cont = bytes(cont)
    stream = struct.pack('>II', len(cont), transport.content_checksum(cont)) + cont
    raw = transport.encode_syx(stream, 0x0A, FRAMING0, FRAMING1)     # the framing's device byte
    s = syx.Syx(raw)
    assert s.data_start == 0xA0 and s.section(3) == body and [t[0] for t in s.table] == [5, 2, 3, 4, 6, 7, 8]
    dev = devices.devices()[0]
    assert syx.write(s, s.stored[3], dev) == raw
    out = syx.write(s, aplib.pack_section(body + b'!'), dev, 'ABCD')
    o = syx.Syx(out)
    assert o.data_start == 0xA0 and o.section(3) == body + b'!' and o.version == 'ABCD'
    assert all(o.stored[k] == s.stored[k] for k in (5, 2, 4, 6, 7, 8))


def test_the_main_os_is_stored_padded_to_4():
    """Elektron stores a packed section as its header and stream, then zeros
    to a multiple of 4; the table's length counts them, the header's does not
    (issue #59). pack_main pads the same way; the Octatrack's family does not
    pad, and write() keeps whatever stream it is given."""
    from elekloader import elek, formats
    body = b'main os image ' * 300
    s = syx.Syx(transport.encode_syx(
        (lambda c: struct.pack('>II', len(c), transport.content_checksum(c)) + c)(
            _container([(5, 0, b'meta'), (3, 0x40000400, aplib.pack_section(body))])),
        0x0A, FRAMING0, FRAMING1))
    dev = devices.devices()[0]
    seen = set()
    for extra in range(8):
        img = body + b'!' * extra
        packed = aplib.pack_section(img)
        seen.add(len(packed) % 4)
        stored = syx.pack_main(img)
        assert formats.pack_main(img, dev) == stored
        assert len(stored) % 4 == 0 and stored[:len(packed)] == packed
        assert stored[len(packed):] == bytes(len(stored) - len(packed))
        o = syx.Syx(syx.write(s, stored, dev))
        assert o.stored[3] == stored and o.section(3) == img
        assert elek.pack_main(img) == packed
    assert len(seen) > 1, 'the cases do not reach an unaligned stream'


def test_syntakt_terminal_zero_packet():
    """An exact-boundary stock stream needs one zero packet, not zero or two.
    Other devices retain their existing transport convention.
    """
    from dataclasses import replace
    from elekloader.devices.syntakt import DEVICE
    body = b'synthetic UI image ' * 40
    packed = syx.pack_main(body)
    padding = 800 - 0x80 - ((len(packed) + 15) & ~15)
    framing = tuple(f[:4] + b'\x16' + f[5:] for f in (FRAMING0, FRAMING1))
    for extra in (0, 16):
        cont = _container([(5, 0, b'\xaa' * (padding + extra)),
                           (3, DEVICE.main_load, packed)])
        assert len(cont) == 800 + extra
        stream = struct.pack('>II', len(cont), transport.content_checksum(cont)) + cont
        tail = bytes(101 - len(stream) % 101)
        raw = transport.encode_syx(stream + tail, 0x16, *framing)
        stock = syx.Syx(raw)
        assert syx.write(stock, packed, DEVICE) == raw
        syx.verify(raw, stock, body, DEVICE)
        for bad_tail in (tail + bytes(101), b'\x01' + tail[1:]):
            invalid = transport.encode_syx(stream + bad_tail, 0x16, *framing)
            try:
                syx.verify(invalid, stock, body, DEVICE)
            except syx.SyxError as e:
                assert 'after the container' in str(e)
            else:
                raise AssertionError('accepted invalid terminal padding')
        if extra == 0:
            invalid = transport.encode_syx(stream, 0x16, *framing)
            try:
                syx.verify(invalid, stock, body, DEVICE)
            except syx.SyxError as e:
                assert 'after the container' in str(e)
            else:
                raise AssertionError('accepted missing zero packet')
            other = replace(DEVICE, terminal_zero_packet=False)
            assert syx.write(stock, packed, other) == invalid
        small = replace(DEVICE, flash_limit=DEVICE.flash_at + len(cont) - 1)
        try:
            syx.verify(raw, stock, body, small)
        except syx.SyxError as e:
            assert 'ends at flash' in str(e)
        else:
            raise AssertionError('accepted a container beyond the profile budget')


def test_elek_transport_and_card_file_round_trip():
    from elekloader import elek
    body = b'octatrack main os ' * 400
    sec = aplib.pack_section(body)
    for extra in (0, 1, 2, 62, 63, 64):                 # every short-final-message shape
        cont = elek.MAGIC + b'0178' + b'     1.00X' + sec + bytes(extra)
        raw = elek.encode_syx(cont, 0x05)
        dev_id, back = elek.decode_syx(raw)
        assert dev_id == 5 and back == cont
        seed, padded = elek.decode_bin(elek.encode_bin(cont, 0x12345678))
        assert seed == 0x12345678 and padded == cont + bytes(-len(cont) % 4)
    f = elek.ElekFile(elek.encode_syx(elek.MAGIC + b'0178' + b'     1.00X' + sec, 5))
    assert f.section(3) == body and f.version == '1.00X' and f.build == '0178'


def test_a_zip_without_a_known_os_is_refused():
    import io
    import zipfile
    from elekloader import formats
    buf = io.BytesIO()
    with zipfile.ZipFile(buf, 'w') as z:
        z.writestr('dist/Some_OS.syx', b'\xf0\x00\x20\x3c\xf7')
        z.writestr('dist/readme.txt', b'hello')
    try:
        formats.load(buf.getvalue())
    except devices.UnknownFirmware as e:
        assert 'holds no stock firmware' in str(e) and 'dist/Some_OS.syx' in str(e)
    else:
        raise AssertionError('accepted a zip with no known OS file')
    try:
        formats.load(b'PK\x03\x04' + bytes(100))
    except formats.FormatError as e:
        assert 'zip' in str(e)
    else:
        raise AssertionError('accepted a broken zip')


def test_inplace_depack_gap():
    body = bytes(random.Random(3).getrandbits(8) for _ in range(20000))
    dev = devices.devices()[0]
    img, gap = syx.inplace_depack(aplib.pack_section(body), dev)
    assert img == body and gap > 0


def test_overlaps():
    spans = [(0, 100, 'a'), (10, 20, 'b'), (50, 60, 'c'), (100, 110, 'd')]
    pairs = {(a[2], b[2]) for a, b in elemod.overlaps(spans)}
    assert pairs == {('a', 'b'), ('a', 'c')}


def test_bytes_site_relocs():
    """A `bytes` site's relocs: well-formed ones pass, anything else is a
    BuildError naming the site, not a crash."""
    from elekloader.sdk import build
    new = bytes(12)
    ok = [[0, 'abs32', 'sym:a', 0], [8, 'abs32', 'abs', 0x10]]
    assert build.bytes_relocs(0x40001000, new, ok) == ok
    for bad in ([[0, 'abs32', 'sym:a']], [['0', 'abs32', 'sym:a', 0]], [[0, 'abs32', 'sym:a', '1']],
                [[True, 'abs32', 'sym:a', 0]], [[9, 'abs32', 'sym:a', 0]], [[-1, 'abs32', 'sym:a', 0]],
                [[0, 'pc32', 'sym:a', 0]], [[0, 'abs32', 'absfoo', 0]], [[0, 'abs32', 'sym:', 0]],
                [[0, 'abs32', 3, 0]], [[0, 'abs32', 'sym:a', 0], [2, 'abs32', 'sym:b', 0]],
                ['x'], {'0': 1}):
        try:
            build.bytes_relocs(0x40001000, new, bad)
        except build.BuildError as e:
            assert '0x40001000' in str(e), e
        else:
            raise AssertionError('accepted %r' % (bad,))


def test_devices():
    d, r = devices.identify(devices.devices()[0].releases['1.53'].syx_sha256)
    assert d.key == 'digitakt-mk1' and r.version == '1.53'
    assert d.image_end(r) == 0x4025CA40
    assert devices.for_target(devices.target_of(d, r)) == (d, r)
    for bad in ('0' * 64, ''):
        try:
            devices.identify(bad)
        except devices.UnknownFirmware:
            pass
        else:
            raise AssertionError('accepted an unknown firmware')
    try:
        devices.for_target({'syx_sha256': '0' * 64})
    except devices.UnknownFirmware:
        pass
    else:
        raise AssertionError('accepted an unknown target')


def test_dsp_payload_walk():
    """dsp.records on a made-up payload: records, two-word directives anywhere, the end; and
    the profiles' DSP areas lie inside their payloads' tags."""
    import dataclasses
    from elekloader import dsp
    from elekloader.elemod import ModError

    def w(*ws):
        return b''.join(bytes((x & 0xFF, (x >> 8) & 0xFF, x >> 16)) for x in ws)
    ot = [d for d in devices.devices() if d.key == 'octatrack'][0]
    body = w(3, 0x3000, 4, 0, 0, 0x10, 2, 0x111111, 0x222222, 1, 0x20, 1, 0x333333, 3, 0x3000)
    lo = ot.main_load + 0x10
    image = bytes(0x10) + body + w(0x123456)
    dev = dataclasses.replace(ot, dsp_payloads={'T': (lo, len(body))})
    assert dsp.records(image, dev, 'T') == [(0, 0x10, 2, lo + 6 * 2 + 9), (1, 0x20, 1, lo + 27 + 9)]
    assert dsp.p_span(image, dev, 'T', 0x11, 0x12) == lo + 21 + 3
    for bad, what in ((w(0, 0x10, 5, 1), 'does not parse at +0x0'), (w(3, 1, 0), 'at +0x6')):
        d = dataclasses.replace(ot, dsp_payloads={'T': (lo, len(bad))})
        try:
            dsp.records(bytes(0x10) + bad, d, 'T')
        except ModError as e:
            assert what in str(e), str(e)
        else:
            raise AssertionError('parsed %s' % bad.hex())
    early = w(0, 0x10, 1, 7, 5, 0xFFFFFF)                   # a word above 4 ends it
    d = dataclasses.replace(ot, dsp_payloads={'T': (lo, len(early))})
    assert dsp.records(bytes(0x10) + early, d, 'T') == [(0, 0x10, 1, lo + 9)]
    for d in devices.devices():
        for tag, a, b, nm, _what in d.dsp_areas:
            assert tag in d.dsp_payloads and a < b and nm.startswith('dsp:'), (d.key, nm)
    assert [d.key for d in devices.devices() if d.dsp_payloads] == ['octatrack']


def test_each_release_is_known_by_its_own_hash():
    """Every release of every profile is identified as itself, and its .elemod
    target names it alone."""
    seen = set()
    for d in devices.devices():
        for v, r in d.releases.items():
            assert r.version == v and r.syx_sha256 not in seen
            seen.add(r.syx_sha256)
            assert devices.identify(r.syx_sha256) == (d, r)
            assert devices.for_target(devices.target_of(d, r)) == (d, r)
    dt = devices.devices()[0]
    assert sorted(dt.releases) == ['1.53', '1.54']
    assert dt.image_end(dt.releases['1.54']) == 0x4025DA40


def test_a_mod_json_port_is_built_for_its_os():
    from elekloader.sdk import build
    dt = [d for d in devices.devices() if d.key == 'digitakt-mk1'][0]
    dn = [d for d in devices.devices() if d.key == 'digitone-mk1'][0]
    mod = {'id': 'm', 'version': '1', 'device': 'digitakt-mk1', 'os': '1.53',
           'defsym': {'X': '0x1'}, 'sites': ['a'],
           'ports': {'1.54': {'defsym': {'X': '0x2'}}}}
    got, ported = build.for_release(mod, dt, dt.releases['1.53'])
    assert got is mod and not ported
    got, ported = build.for_release(mod, dt, dt.releases['1.54'])
    assert ported and got['os'] == '1.54' and got['defsym'] == {'X': '0x2'}
    assert got['sites'] == ['a'] and mod['defsym'] == {'X': '0x1'}   # the rest kept, mod unchanged

    def refused(m, d, r, *words):
        try:
            build.for_release(m, d, r)
        except build.BuildError as e:
            assert all(w in str(e) for w in words), e
        else:
            raise AssertionError('built')
    refused(mod, dn, dn.releases['1.43'], 'digitakt-mk1 1.53 (ports: 1.54)', 'digitone-mk1 1.43')
    refused(dict(mod, ports={}), dt, dt.releases['1.54'], 'is for digitakt-mk1 1.53;')
    refused(dict(mod, ports={'1.54': {'id': 'other'}}), dt, dt.releases['1.54'], 'changes id')
    refused(dict(mod, ports={'1.54': ['defsym']}), dt, dt.releases['1.54'], '"ports"')


def test_section_alignment():
    """A section's alignment is a power of two up to 4,096 (USB descriptors want 32)."""
    d, r = devices.identify(devices.devices()[0].releases['1.53'].syx_sha256)

    def mod(align):
        return {'elemod': 2, 'id': 'a', 'version': '1', 'target': devices.target_of(d, r),
                'sections': {'.run': {'align': align, 'len': 4, 'parts': [['hex', '4e714e71']]}}}
    for ok in (1, 2, 4, 8, 16, 32, 4096):
        assert link.Mod2(mod(ok), 'a').sections['.run']['align'] == ok
    for bad in (0, 3, 24, 8192):
        try:
            link.Mod2(mod(bad), 'a')
        except elemod.ModError as e:
            assert 'alignment' in str(e)
            continue
        raise AssertionError('accepted alignment %d' % bad)


def test_a_parameter_slot_claims_its_sound_slot():
    """On the Digitone a mod that adds a parameter slot (core-dn1's core_params) claims the sound
    slot its descriptor names at +8, as soundslot:<n>, so two mods that store in one of a
    sound's slots never link together, whether their files say so or not (digitables 1.3's
    does not). The descriptor's bytes may be stock parts, read from the image."""
    dn = [d for d in devices.devices() if d.key == 'digitone-mk1'][0]
    r = dn.releases['1.43']
    image = bytearray(r.main_len)
    image[0x100:0x104] = (65).to_bytes(4, 'big')        # a long a descriptor shares with the stock

    def mod(i, parts, names=(), relocs=()):
        return link.Mod2({'elemod': 2, 'id': i, 'version': '1', 'target': devices.target_of(dn, r),
                          'sections': {'.run': {'align': 4, 'parts': parts}},
                          'symbols': {'p': ['.run', 0]}, 'relocs': [list(x) for x in relocs],
                          'contribute': [{'to': 'core_params', 'data': '00000000',
                                          'relocs': [[0, 'abs32', 'sym:p', 0]]}],
                          'resources': {'names': list(names)}}, i)

    def desc(slot):                                     # id 182, group 1, the slot, 56 more bytes
        return [['hex', '000000b6' + '00000001' + '%08x' % slot + '00' * 56]]
    a, b = mod('a', desc(26)), mod('b', desc(26))
    assert a.implied_names(bytes(image)) == ['soundslot:26'] and a.names == []
    problems = link.check([a, b], bytes(image))
    assert 'a 1 and b 1 both claim soundslot:26' in problems, problems
    assert a.names == ['soundslot:26']                  # check() adds it
    # a slot another mod claims itself (machines: soundslot:0)
    problems = link.check([mod('p', desc(0)), mod('m', desc(26), names=['soundslot:0'])], bytes(image))
    assert 'p 1 and m 1 both claim soundslot:0' in problems, problems
    # the descriptor's slot in a stock part
    c = mod('c', [['hex', '000000b7' + '00000001'], ['stock', '0x%08x' % (dn.main_load + 0x100), 4],
                  ['hex', '00' * 56]])
    assert c.implied_names(bytes(image)) == ['soundslot:65']
    # not a slot: past the 79, or a long the linker relocates
    assert mod('d', desc(79)).implied_names(bytes(image)) == []
    assert mod('e', desc(26), relocs=[('.run', 8, 'abs32', 'abs', 26)]).implied_names(bytes(image)) == []
    # the Digitakt mk1's profile names no such table
    dt = devices.devices()[0]
    t = link.Mod2({'elemod': 2, 'id': 't', 'version': '1', 'target': devices.target_of(dt, dt.releases['1.53']),
                   'sections': {'.run': {'align': 4, 'parts': desc(26)}}, 'symbols': {'p': ['.run', 0]},
                   'contribute': [{'to': 'core_params', 'data': '00000000',
                                   'relocs': [[0, 'abs32', 'sym:p', 0]]}]}, 't')
    assert t.implied_names(b'') == []


def test_mod_info_table_lists_each_linked_mod():
    """A core that declares core_mod_info gets one 40-byte record per linked mod, its id (24
    bytes) and version (16), the core's first and zero-terminated: core-st's SETTINGS rows
    read it. A mod whose id or version does not fit is refused by name; a core whose entries
    are another size is refused. The stock image is replaced by zeros (link checks its hash)."""
    syn = [d for d in devices.devices() if d.key == 'syntakt'][0]
    r = syn.releases['1.41']
    image = bytes(r.main_len)

    def mod(i, version, tables=None):
        sec = {'align': 4, 'parts': [['hex', '4e714e71']]}
        return link.Mod2({'elemod': 2, 'id': i, 'version': version, 'target': devices.target_of(syn, r),
                          'sections': {'.boot': sec, '.run': sec} if i == 'core' else {'.run': sec},
                          'collections': tables or {}}, i)

    def refused(fn, word):
        try:
            fn()
        except elemod.ModError as e:
            assert word in str(e), str(e)
            return
        raise AssertionError('not refused: ' + word)
    core = mod('core', '1.0', {'core_mod_info': {'entry': 40}})
    arp = mod('arp-st', '1.1')
    real_sha, link.sha = link.sha, lambda b: r.main_sha256
    try:
        out = link.link([arp, core], image)
        at, count, entry = out.tables['core_mod_info']
        assert (count, entry) == (2, 40)
        ddr_at, ddr_end = out.layout['ddr']              # the DDR part ends the linked image
        off = len(out.image) - (ddr_end - ddr_at) + at - ddr_at
        raw = out.image[off:off + 3 * entry]
        rec = [raw[k * entry:(k + 1) * entry] for k in range(3)]
        assert rec[0] == b'core'.ljust(24, b'\0') + b'1.0'.ljust(16, b'\0')     # the core first
        assert rec[1] == b'arp-st'.ljust(24, b'\0') + b'1.1'.ljust(16, b'\0')
        assert rec[2] == bytes(40)                                              # the zero entry
        assert link.mod_info_record(arp) == rec[1]
        refused(lambda: link.mod_info_record(mod('x' * 24, '1')), 'mod-info table')
        refused(lambda: link.mod_info_record(mod('a', 'vérsion')), 'mod-info table')
        refused(lambda: link.mod_info_record(mod('a', '')), 'mod-info table')
        refused(lambda: link.link([mod('core', '1.0', {'core_mod_info': {'entry': 36}})], image),
                'entries, not 40')
        # without the table nothing is added
        assert 'core_mod_info' not in link.link([mod('core', '1.0', {})], image).tables
    finally:
        link.sha = real_sha


def test_smz_mod_info_directory():
    """The bank's mod-info directory (SMZ4.md, feature 8): one 40-byte record per mod, its id in
    24 bytes and version in 16, NUL-padded, and a zero record after the last. A record that does
    not fit, or more than 48 mods (core 2.6.1: 16 machine and 32 module folders), is refused."""
    from elekloader.sdk.syntakt import smz
    d = smz.mod_info_directory([('arp-st', '1.1'), ('lfo3-st', '1.0')])
    assert len(d) == 3 * 40
    assert d[:6] == b'arp-st' and d[6:24] == bytes(18) and d[24:27] == b'1.1' and d[27:40] == bytes(13)
    assert d[40:46] == b'lfo3-s' and d[80:] == bytes(40)
    assert len(smz.mod_info_directory([('a', '1')] * 48)) == 49 * 40
    for bad in ([('x' * 24, '1')], [('a', '')], [('a', 'vé')], [('a', '1')] * 49, []):
        try:
            smz.mod_info_directory(bad)
        except ValueError:
            continue
        raise AssertionError('accepted %r' % (bad,))


def test_smz_runtime_relocations_stay_inside_the_image():
    from elekloader.sdk.syntakt import smz
    section=b'SMA3'+bytes(28)
    good=struct.pack('>II',4,0)
    assert smz.pack(good,[0],[],section,module_count=1)[:4]==b'SAFE'
    for image,relocs in ((struct.pack('>II',0x800743fa,0),[0]),
                         (good,[1]),(good,[6])):
        try:smz.pack(image,relocs,[],section,module_count=1)
        except ValueError as error:
            assert 'runtime relocation' in str(error)
        else:raise AssertionError('accepted invalid runtime relocation')


def test_parts_stay_in_the_image():
    d, r = devices.identify(devices.devices()[0].releases['1.53'].syx_sha256)
    ok = elemod.parse_parts([['hex', '00ff'], ['stock', '0x40000400', 8]], 't', d, r)
    assert ok == [('hex', b'\x00\xff'), ('stock', 0x40000400, 8)]
    for bad in (['stock', '0x40000000', 8], ['stock', '0x%08x' % (d.image_end(r) - 4), 8],
                ['stock', '0x40000400', 0], ['nope']):
        try:
            elemod.parse_parts([bad], 't', d, r)
        except elemod.ModError:
            continue
        raise AssertionError('accepted %r' % bad)



def test_lint_notes_the_code_sites_a_mod_hooks_itself():
    from elekloader.lint import core_candidates

    def mod2(mod_id, sites):
        m = link.Mod2.__new__(link.Mod2)
        m.id, m.sites = mod_id, sites
        return m
    sites = [{'addr': 0x400ea1a8, 'len': 6, 'kind': 'code'},
             {'addr': 0x401ab9b0, 'len': 4, 'kind': 'data'}]
    assert core_candidates(mod2('my-mod', sites)) == [
        {'mod': 'my-mod', 'site': '0x400ea1a8', 'len': 6}]
    # the core and its companions own their sites; data sites are not events
    assert core_candidates(mod2('core', sites)) == []
    assert core_candidates(mod2('machine-pages', sites)) == []
    assert core_candidates(mod2('my-mod', sites[1:])) == []


def test_coresites_groups_the_sites_mods_share():
    from elekloader.sdk.coresites import routine_test, shared_sites
    sites = [('health', '1.0', 0x4007814a, 6), ('neighbor', '0.6', 0x40078142, 6),
             ('slicer', '2.0', 0x40074df2, 6), ('slicer', '2.0', 0x40074e00, 6),
             ('fm', '1.2', 0x40074df2, 6), ('fm', '1.2', 0x40090000, 6)]
    g = shared_sites(sites)
    assert [(x['kind'], x['overlap'], x['lo'], x['hi'], sorted(y['mod'] for y in x['sites']))
            for x in g] == [
        ('near', True, 0x40074df2, 0x40074e06, ['fm', 'slicer', 'slicer']),
        ('near', False, 0x40078142, 0x40078150, ['health', 'neighbor'])]
    assert shared_sites(sites[2:5:2])[0]['kind'] == 'same bytes'
    # one mod's own sites close together are not shared
    assert shared_sites([('a', '1', 0x100, 6), ('a', '1', 0x106, 6)]) == []
    assert [(x['lo'], x['hi']) for x in shared_sites(sites, window=0)] == [(0x40074df2, 0x40074df8)]
    # by routine: an rts between two sites parts them, however close
    code = bytes.fromhex('4e714e714e714e714e754e714e714e71')       # nop x4, rts, nop x3
    dev = type('Dev', (), {'main_load': 0x1000, 'decoder': lambda self: __import__(
        'elekloader.isa.coldfire', fromlist=['x'])})()
    same = routine_test(code, dev)
    assert same((0x1000, 2), (0x1006, 2)) and not same((0x1000, 2), (0x100a, 2))
    two = [('a', '1', 0x1000, 2), ('b', '1', 0x1006, 2), ('c', '1', 0x100c, 2)]
    assert [sorted(y['mod'] for y in x['sites']) for x in shared_sites(two, same)] == [['a', 'b']]
    assert shared_sites(two, same)[0]['kind'] == 'same routine'


def test_the_decoder_tells_extb_from_lea():
    """extb.l Dn (0x49C0 + n) shares its slot with lea Dn,A4, which is no instruction:
    GCC emits extb.l, and the bank audit must accept it while lea keeps its checks."""
    from elekloader.isa import coldfire as cf
    def one(*words):
        return cf.decode(lambda o: words[o // 2] if o // 2 < len(words) else 0, 0)
    for n in range(8):
        i = one(0x49C0 + n)
        assert (i.op, i.size, i.length, i.flags & cf.ILLEGAL) == ('extb', 4, 2, 0), (n, i)
    assert one(0x49D0).op == 'lea' and one(0x41D0).op == 'lea'      # lea (a0),a4 / lea (a0),a0
    for w in (0x41C0, 0x43C1, 0x4BC2, 0x49C8):                       # lea Dn,An / lea An,A4
        assert one(w).flags & cf.ILLEGAL, hex(w)


def test_bounties_count_only_the_newest_version_of_each_mod():
    """The to-do list counts each mod's newest version, for each device and OS on its own: an
    older file beside it adds nothing (a converted 363861e-intercepts outranks 363861e)."""
    from elekloader.sdk import bounties
    dev = type('Dev', (), {'key': 'dt', 'name': 'DT'})()
    made = {}

    def fake(path):
        mid, ver, os_ = os.path.basename(path)[:-len('.elemod')].split('_')
        m = link.Mod2.__new__(link.Mod2)
        m.id, m.version, m.dev, m.sites = mid, ver, dev, []
        m.rel = type('Rel', (), {'version': os_})()
        return m
    with tempfile.TemporaryDirectory() as d:
        for n in ('slicer_2.1_1.53', 'slicer_2.2_1.53', 'slicer_2.1_1.54',
                  'quant_363861e_1.40C', 'quant_363861e-intercepts_1.40C', 'mono_0.13_1.53', 'mono_0.13b_1.53',
                  'eq_2.9_1.53', 'eq_2.10_1.53'):
            open(os.path.join(d, n + '.elemod'), 'w').close()
        was, bounties.elemod.load_any = bounties.elemod.load_any, fake
        try:
            got = sorted((m.id, m.version, m.rel.version) for m in bounties.newest([d]))
        finally:
            bounties.elemod.load_any = was
    assert got == [('eq', '2.10', '1.53'), ('mono', '0.13b', '1.53'), ('quant', '363861e-intercepts', '1.40C'),
                   ('slicer', '2.1', '1.54'), ('slicer', '2.2', '1.53')], got


def test_bounties_lists_each_routine_once_across_oses():
    from elekloader.sdk.bounties import bounties
    dev = type('Dev', (), {'key': 'dt', 'name': 'DT'})()

    def mod2(mod_id, os_, *sites):
        m = link.Mod2.__new__(link.Mod2)
        m.id, m.version, m.dev = mod_id, '1.0', dev
        m.rel = type('Rel', (), {'version': os_})()
        m.sites = [{'addr': a, 'len': 6, 'kind': 'code', 'relocs': [(2, 'abs32', 'sym:' + s, 0)]}
                   for a, s in sites]
        return m
    mods = [mod2('a', '1.53', (0x100, 'a1'), (0x400, 'a2')),
            mod2('a', '1.54', (0x200, 'a1'), (0x500, 'a2')),      # the same mod, moved on 1.54
            mod2('b', '1.53', (0x10c, 'b1')),                      # near a1: one routine
            mod2('c', '1.53', (0x800, 'c1')),
            mod2('c', '1.54'),                                     # its 1.54 build lacks c1
            mod2('d', '1.53'),                                     # hooks nothing itself
            mod2('f', '1.53', (0xc00, 'f1'), (0xc10, 'f2')),       # one site covered, one not
            mod2('f', '1.54', (0xd00, 'f1'), (0xd10, 'f2')),
            mod2('machine-pages', '1.53', (0x402, 'mp'), (0xc00, 'mp2')),   # a companion is core
            mod2('machine-pages', '1.54', (0x502, 'mp'), (0xd00, 'mp2')),
            mod2('core', '1.53', (0x900, 'x'))]
    [r] = bounties(mods)
    assert r['oses'] == ['1.53', '1.54']
    assert r['score'] == {'mods': 5, 'no_own_code': 1, 'pure': ['d']}
    assert [(e['id'], e['kind'], e['mods'], e['missing_os']) for e in r['entries']] == [
        ('dt@1.53:0x00000100', 'core', ['a', 'b'], []),
        ('dt@1.53:0x00000800', 'core', ['c'], ['1.54']),
        ('dt@1.53:0x00000c00', 'partly', ['f'], []),
        ('dt@1.53:0x00000400', 'migration', ['a'], [])]
    assert [x['covered'] for x in r['entries'][2]['at']['1.54']['sites']] == [True, False]
    first = r['entries'][0]['at']
    assert (first['1.53']['lo'], first['1.53']['hi'], first['1.54']['lo']) == (
        '0x00000100', '0x00000112', '0x00000200')
    assert [s['label'] for s in first['1.53']['sites']] == ['a1', 'b1']
    assert (r['routines'], r['shared']) == (4, 1)
    # without the window, a and b are two routines, and so are f's sites
    assert bounties(mods, window=0)[0]['routines'] == 6
    # the Markdown, written between the markers of a page
    from elekloader.sdk.bounties import START, END, markdown, update
    md = markdown([r])
    assert md.startswith(START) and md.rstrip().endswith(END)
    assert '| `dt@1.53:0x00000800` | a core event (no address on 1.54) | 1 | c: c1 |' in md
    with tempfile.TemporaryDirectory() as d:
        page = os.path.join(d, 'page.md')
        with open(page, 'w') as fh:
            fh.write('# Page\n\n%s\nold\n%s\n\nafter\n' % (START, END))
        update(page, md)
        with open(page) as fh:
            text = fh.read()
        assert text.startswith('# Page\n\n' + START) and text.endswith(END + '\n\nafter\n')
        assert 'old' not in text and 'c: c1' in text


def test_the_site_names_its_files_with_its_version_and_lists_the_devices():
    pack = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'packaging')
    if not os.path.exists(os.path.join(pack, 'build_web.py')):
        return      # under Pyodide (tests/test_web.mjs) the site has the package only: nothing to build
    sys.path.insert(0, pack)
    import build_web
    with open(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'web', 'index.html'),
              encoding='utf-8') as fh:
        html = fh.read()
    out = build_web.stamp(html, 'abc123')
    assert 'src="app.js?v=abc123"' in out and 'href="style.css?v=abc123"' in out
    assert out.replace('?v=abc123', '') == html
    try:
        build_web.stamp(html.replace('src="app.js"', 'src="main.js"'), 'x')
    except SystemExit:
        pass
    else:
        raise AssertionError('a page without app.js was stamped')
    # the same list the engine gives the page (bridge.info: key, name, releases), every device
    ds = build_web.device_list()
    assert [d['key'] for d in ds] == [d.key for d in devices.devices()]
    assert all(set(d) == {'key', 'name', 'releases'} and d['releases'] == sorted(d['releases']) for d in ds)


def test_the_shop_lists_what_each_file_may_not_share():
    """The page greys out a card that cannot go in the build (app.js, clash) from each shop file's footprint: what
    the link check refuses two mods sharing, without a stock file."""
    pack = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'packaging')
    if not os.path.exists(os.path.join(pack, 'build_web.py')):
        return      # under Pyodide (tests/test_web.mjs): no packaging/
    sys.path.insert(0, pack)
    import build_web
    dt = devices.devices()[0]
    m = link.Mod2({'elemod': 2, 'id': 'a', 'version': '1', 'target': devices.target_of(dt, dt.releases['1.53']),
                   'sections': {'.run': {'align': 4, 'parts': [['hex', '00' * 8]]}},
                   'symbols': {'p': ['.run', 0], 'q': ['.run', 4]}, 'exports': ['q'],
                   'collections': {'ev_b': {'entry': 8}, 'ev_a': {'entry': 4}},
                   'contribute': [{'to': 'ev_a', 'data': '00000000', 'relocs': [[0, 'abs32', 'sym:p', 0]],
                                   'claims': [[0x40001000, 0x40001006]]}],
                   'conflicts': ['b'], 'resources': {'names': ['soundslot:3']}}, 'a')
    f = build_web.footprint(m)
    assert f == {'format': 2, 'conflicts': ['b'], 'names': ['soundslot:3'], 'exports': ['q'],
                 'tables': ['ev_a', 'ev_b'], 'spans': [[0x40001000, 0x40001006]], 'regions': []}, f
    assert json.loads(json.dumps(f)) == f                  # it goes in shop/index.json as it is


def test_merged_pull_requests_claim_entries_for_the_leaderboard():
    pack = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'packaging')
    if not os.path.exists(os.path.join(pack, 'build_web.py')):
        return      # under Pyodide (tests/test_web.mjs): no packaging/
    sys.path.insert(0, pack)
    import build_web

    def pr(n, when, who, body):
        return {'number': n, 'mergedAt': when, 'url': 'https://github.com/o/r/pull/%d' % n,
                'title': 't', 'author': {'login': who} if who else None, 'body': body}
    r = build_web.claims([
        pr(6, '2026-10-21T00:00:00Z', 'bob', '- **Claims:** digitakt-mk1@1.53:0x400d553e\n'
                                            'claims: digitone-mk1@1.43:0x40000438'),
        pr(5, '2026-10-20T00:00:00Z', 'ann', 'The live note.\n\nClaims: digitakt-mk1@1.53:0x400D553E, '
                                            'octatrack@1.40C:0x4000d99a'),
        pr(7, None, 'eve', 'Claims: digitakt-mk1@1.53:0x40077d72'),              # not merged
        pr(8, '2026-10-22T00:00:00Z', 'eve', 'mentions digitakt-mk1@1.53:0x40077d72'),   # no Claims: line
        pr(9, '2026-10-23T00:00:00Z', None, 'Claims: digitakt-mk1@1.53:0x40000438'),     # no author
    ])
    # the first merged claim takes an entry (ann's, though bob's is listed first); the address in
    # lower case as sdk.bounties writes it, the OS as it is ("1.40C")
    assert [(c['id'], c['login'], c['pr']) for c in r['claims']] == [
        ('digitakt-mk1@1.53:0x400d553e', 'ann', 5), ('octatrack@1.40C:0x4000d99a', 'ann', 5),
        ('digitone-mk1@1.43:0x40000438', 'bob', 6)]
    assert [(b['login'], b['points'], [c['pr'] for c in b['claims']]) for b in r['board']] == [
        ('ann', 2, [5, 5]), ('bob', 1, [6])]
    assert build_web.claims([]) == {'claims': [], 'board': []}
    # a Claims: line shown as an example claims nothing: in a code block, a comment or a quote
    # (#126's own description showed one in a code block, and scored it)
    shown = build_web.claims([
        pr(10, '2026-10-24T00:00:00Z', 'dan', 'How to claim:\n\n```\nClaims: digitakt-mk1@1.53:0x400d553e\n```\n'
                                            '~~~md\nClaims: digitakt-mk1@1.53:0x40000438\n~~~\n'
                                            '<!-- Claims: digitakt-mk1@1.53:0x40008904 -->\n'
                                            '> Claims: digitakt-mk1@1.53:0x40008d40\n'
                                            '```\nClaims: digitakt-mk1@1.53:0x40025338 (a block never closed)'),
        pr(11, '2026-10-25T00:00:00Z', 'dan', '```\nexample\n```\n\nClaims: `digitakt-mk1@1.53:0x40025344`'),
    ])
    assert [(c['id'], c['pr']) for c in shown['claims']] == [('digitakt-mk1@1.53:0x40025344', 11)]


def test_a_donor_recipe_copies_fills_and_keeps_our_bytes():
    from elekloader.sdk.syntakt import donor
    rng = random.Random(7)
    a, b = bytes(rng.randrange(256) for _ in range(4000)), bytes(rng.randrange(256) for _ in range(3000))
    sources = {'audio': a, 'ui': b}
    ours = bytes(rng.randrange(256) for _ in range(40))
    target = a[100:600] + ours + b'\x4e\x71' * 40 + b[5:9] + a[3990:] + bytes(100) + ours[:3]
    ops = donor.ops(target, sources)
    assert donor.apply(ops, sources) == target
    assert [op[0] for op in ops][:4] == ['copy', 'data', 'fill', 'copy']
    assert ['fill', '4e71', 40] in ops and ['fill', '00', 100] in ops
    assert donor.literal_runs(ops, sources) == []
    assert sum(len(op[1]) // 2 for op in ops if op[0] == 'data') <= len(ours) + 3
    # the text form reads back as the same recipe
    recipe = {'format': donor.FORMAT, 'schema': 1, 'title': 'T', 'device': 'digitone-mk1', 'versions': ['1.44'],
              'minimum': 4, 'regions': [], 'outputs': [{'name': 'x', 'length': len(target),
                                                        'sha256': donor.sha(target), 'ops': ops}]}
    assert json.loads(donor.dumps(recipe)) == recipe
    for bad in (['copy', 'audio', 3990, 11], ['copy', 'main', 0, 4], ['copy', 'audio', -1, 4], ['copy', 'audio', 0, 0],
                ['fill', '000000', 2], ['fill', '00', 0], ['move', 'audio', 0, 4], 'data'):
        try:
            donor.apply([bad], sources)
        except donor.DonorError:
            continue
        raise AssertionError(bad)


def test_donor_fills_blank_a_section_and_put_it_back():
    from elekloader.sdk.syntakt import donor
    rng = random.Random(11)
    src = bytes(rng.randrange(256) for _ in range(2000))
    sources = {'audio': src}
    data = b'\x01\x02' + src[40:140] + bytes(8) + src[500:504] + b'\xaa\x55'
    blanked, copies = donor.fills(data, sources)
    assert copies == [[2, 'audio', 40, 100], [110, 'audio', 500, 4]]
    assert blanked == b'\x01\x02' + bytes(112) + b'\xaa\x55'
    assert donor.unfill(blanked, copies, sources) == data
    for bad in ([[0, 'audio', 0, 4]], [[2, 'audio', 1999, 4]], [[2, 'main', 0, 4]], [[2, 'audio', 0]], [[120, 'audio', 0, 4]]):
        try:
            donor.unfill(blanked, bad, sources)
        except donor.DonorError:
            continue
        raise AssertionError(bad)


def test_a_donor_recipe_wants_its_own_os_file():
    from elekloader.sdk.syntakt import donor
    recipe = {'format': donor.FORMAT, 'schema': 1, 'title': 'FM TONE', 'device': 'digitone-mk1',
              'versions': ['1.44'], 'regions': [], 'outputs': []}
    try:
        donor.rebuild(recipe, b'not an OS file')
    except donor.DonorError as e:
        assert 'FM TONE needs the Digitone mk1 OS 1.44 file' in str(e)
    else:
        raise AssertionError('accepted a file that is no OS')
    try:
        donor.rebuild(dict(recipe, schema=3), b'')
    except donor.DonorError as e:
        assert 'schema 2' in str(e)
    else:
        raise AssertionError('accepted another schema')


def test_the_fm_tone_recipe_matches_its_skeletons():
    import re
    folder = os.path.join(os.path.dirname(HERE), 'mods', 'fm-tone-st')
    recipe = json.load(open(os.path.join(folder, 'digitone.json')))
    outputs = {o['name']: o for o in recipe['outputs']}
    assert recipe['device'] == 'digitone-mk1' and recipe['versions'] == ['1.44']
    assert all(re.fullmatch(r'[0-9a-f]{64}', r['sha256']) for r in recipe['regions'])
    assert [r['section'] for r in recipe['regions']] == [7, 3]
    for name in ('dsp.s', 'tables.s'):
        text = open(os.path.join(folder, name)).read()
        for path, at, n in re.findall(r'^\.incbin "([^"]+)",0x([0-9a-f]+),0x([0-9a-f]+)$', text, re.M):
            assert int(at, 16) + int(n, 16) <= outputs[path]['length'], (name, path)
        # no bytes of their own: labels, relocations, alignment and .incbin only
        for line in text.splitlines():
            assert re.fullmatch(r'\|.*|\.text|\.section \.\w+,"\w+"|\.balign \d+|[.\w]+:|\.globl \w+|'
                                r'\.incbin .*|\.long [.\w]+([+-]0x[0-9a-f]+)?|\.type \w+,@function|\.size \w+,0x[0-9a-f]+',
                                line), (name, line)
    template = open(os.path.join(folder, 'ui-data.h.in')).read()
    size = 0
    for kind, shape in re.findall(r'@(u32|u8):([\d,]+)@', template):
        n = 1
        for d in shape.split(','):
            n *= int(d)
        size += n * (4 if kind == 'u32' else 1)
    assert size == outputs['imported/ui-data.bin']['length']


def test_adapting_lists_every_machine_type_in_use():
    import glob
    import re
    root = os.path.dirname(HERE)
    used = {}
    for path in glob.glob(os.path.join(root, 'mods', '*', '*.c')) + glob.glob(os.path.join(root, 'examples', '*', '*.c')):
        text = open(path, encoding='utf-8').read()
        for m in re.finditer(r'core_machine_def \w+=(?:\{\s*|D\()(\d+),\s*(?:\d+,\s*)?"([^"]+)"', text):
            used[int(m[1])] = m[2]
    doc = open(os.path.join(root, 'docs', 'ADAPTING.md'), encoding='utf-8').read()
    rows = {int(t): name for t, name in re.findall(r'^\| (\d+) \| ([^|]+?) \|', doc, re.M)}
    reserved = {t for t, name in rows.items() if name.endswith(' (reserved)')}
    table = {t: name for t, name in rows.items() if t not in reserved}
    assert used and table == used, (table, used)
    assert not reserved.intersection(used), (reserved, used)
    assert all(64 <= t < 80 for t in rows)
    free = [t for t in range(64, 80) if t not in used and t not in reserved]
    assert '**Free: %d to %d.**' % (free[0], free[-1]) in doc and free == list(range(free[0], 80)), free


def test_optional_machine_composition_keeps_exact_directory_checks():
    import hashlib
    import struct
    from pathlib import Path
    from st_bank_modules import check_bank_machines
    manifest=Path(HERE).parent/'mods/digimono-st/mod.json'
    def fixture(types,include):
        raw=bytearray(80+40*len(types))
        struct.pack_into('>II',raw,40,0,len(types))
        for i,t in enumerate(types):struct.pack_into('>I',raw,80+40*i,t)
        report={'machines':list(types),'source_sha256':{str(manifest):hashlib.sha256(manifest.read_bytes()).hexdigest()} if include else {}}
        return report,raw
    baseline=[66,67,68,69,65]
    check_bank_machines(*fixture(baseline,False))
    check_bank_machines(*fixture(baseline+[71],True))
    for types,include in [(baseline,True),(baseline+[71],False),(baseline+[72],True),
                          (baseline+[71,71],True),(baseline[1:]+[71],True),
                          (list(reversed(baseline))+[71],True)]:
        try:check_bank_machines(*fixture(types,include))
        except AssertionError:pass
        else:raise AssertionError(('accepted wrong composition',types,include))
    report,raw=fixture(baseline+[71],True)
    struct.pack_into('>I',raw,80+40*5,72)
    try:check_bank_machines(report,raw)
    except AssertionError:pass
    else:raise AssertionError('accepted lying machine report')


def test_normal_web_catalog_lists_every_smz_eligible_mod():
    # Every mods/*/mod.json with a top-level "smz" (a machine) or "smz_module"
    # (a module) key can be built into a bank. js/tools/smz_release.py reads
    # js/config/syntakt-normal.json to decide what a web release offers; a mod
    # left out of that list is never built, audited or shown on the site, even
    # though the native build/test commands in SYNTAKT-BUILD.md and the mod's
    # own README describe it as available (this is exactly how filter-st went
    # unnoticed: its mod.json and docs were complete, only the catalog entry
    # was missing).
    root = os.path.dirname(HERE)
    catalog = json.load(open(os.path.join(root, 'js/config/syntakt-normal.json'), encoding='utf-8'))
    cataloged = {m['id']: m['kind'] for m in catalog['modules']}
    eligible = {}
    for name in sorted(os.listdir(os.path.join(root, 'mods'))):
        mod_json = os.path.join(root, 'mods', name, 'mod.json')
        if not os.path.isfile(mod_json):
            continue
        doc = json.load(open(mod_json, encoding='utf-8-sig'))
        if 'smz' in doc:
            eligible[doc['id']] = 'machine'
        elif 'smz_module' in doc:
            eligible[doc['id']] = 'module'
    missing = sorted(set(eligible) - set(cataloged))
    assert not missing, (
        'js/config/syntakt-normal.json is missing %s; add each with the path '
        'and ordering SYNTAKT-BUILD.md documents for it' % missing)
    wrong_kind = sorted(mid for mid in eligible if mid in cataloged and cataloged[mid] != eligible[mid])
    assert not wrong_kind, (
        'js/config/syntakt-normal.json disagrees with mod.json on "kind" for %s' % wrong_kind)


def test_os142_bank_allows_only_declared_optional_modules():
    from copy import deepcopy
    from test_st_os142 import check_module_composition
    old={'machines':[66,67,68,69,65], 'source_sha256':{}, 'modules':[
        'sp_sampler_input_module','st_stereo_module','fm_tone_module',
        'recorder_module','lfo3_module','arp_module','poly_module',
        'system_info_module','sample_manager_module','chorus_module',
        'playhead_module','modulation_skip_module']}
    check_module_composition(old)
    new=deepcopy(old);new['machines'].append(71);new['modules'].append('st_subtype_module')
    check_module_composition(new)
    fast=deepcopy(new);fast['modules']+=['mix_fast_module','icache_lock_module']
    check_module_composition(fast)
    with_state=deepcopy(fast);with_state['modules'].insert(3,'state_service_module')
    check_module_composition(with_state)
    repeat=deepcopy(with_state)
    repeat['modules'].append('perffx_module')
    repeat['source_sha256']={'mods/perffx-st/mod.json':'perffx'}
    check_module_composition(repeat)
    bad=[]
    for module in ('recorder_module','st_subtype_module','sp_sampler_input_module'):
        report=deepcopy(new);report['modules'].remove(module);bad.append(report)
    for module in ('unknown_module','st_subtype_module'):
        report=deepcopy(new);report['modules'].append(module);bad.append(report)
    report=deepcopy(old);report['modules'].append('st_subtype_module');bad.append(report)
    report=deepcopy(fast);report['modules'].append('state_service_module');bad.append(report)
    report=deepcopy(repeat);del report['source_sha256']['mods/perffx-st/mod.json'];bad.append(report)
    report=deepcopy(repeat);report['modules'].remove('perffx_module');bad.append(report)
    report=deepcopy(repeat);report['modules'].append('br_module')
    report['source_sha256']['mods/beat-repeat-st/mod.json']='legacy';bad.append(report)
    for report in bad:
        try:check_module_composition(report)
        except AssertionError:pass
        else:raise AssertionError('accepted unexpected OS 1.42 module composition')


def test_subtype_module_has_only_the_declared_ui_events():
    import hashlib,struct
    from pathlib import Path
    from st_bank_modules import check_subtype_module
    picker=Path(HERE).parent/'mods/digimono-st/picker.c'
    md=Path(HERE).parent/'mods/md-st/main.c'
    raw=bytearray(256);raw[32:32+17]=b'SUBTYPE SELECTOR\0'
    report={'main_bytes':256,'machines':[66,71],
            'source_sha256':{str(picker):hashlib.sha256(picker.read_bytes()).hexdigest()}}
    struct.pack_into('>4I',raw,0,32,100,128,6)
    for i,e in enumerate((0x103,0,2,3,0x101,1)):struct.pack_into('>II',raw,128+8*i,e,200+2*i)
    check_subtype_module(report,raw,0,0)
    both=dict(report,machines=[70,71],source_sha256=dict(report['source_sha256'],
              **{str(md):hashlib.sha256(md.read_bytes()).hexdigest()}))
    check_subtype_module(both,raw,0,0)
    for offset,value in ((12,0),(12,5),(128,0x102),(136,5),(140,201),(152,0),(132,256)):
        bad=bytearray(raw);struct.pack_into('>I',bad,offset,value)
        try:check_subtype_module(report,bad,0,0)
        except AssertionError:pass
        else:raise AssertionError('accepted unexpected selector event/ABI')
    bad=bytearray(raw);bad[32]=ord('X')
    try:check_subtype_module(report,bad,0,0)
    except AssertionError:pass
    else:raise AssertionError('accepted unknown selector')
    for r in (dict(report,source_sha256={}),dict(report,machines=[70,71]),dict(report,machines=[66])):
        try:check_subtype_module(r,raw,0,0)
        except AssertionError:pass
        else:raise AssertionError('accepted a selector without its pickers pinned')


def test_smz_audio_sram_windows():
    """audio.windows (SMZ4.md): aligned, inside the AUDIO SRAM, apart; .hot.NN.name sections
    go in by priority, then link order, each in the first window with room, the rest nowhere."""
    from types import SimpleNamespace as N
    from elekloader.sdk.syntakt import smz
    assert smz.hot_windows([['0x80000200', 16], ['0x80000100', 32]]) == [(0x80000200, 16), (0x80000100, 32)]
    for bad in ([], [['0x80000104', 32]], [['0x80000100', 30]], [['0x80000100', 0]], [['0x7ffffff0', 32]],
                [['0x8000fff0', 32]], [['0x80000100', 32], ['0x80000110', 32]]):
        try:
            smz.hot_windows(bad)
        except ValueError:
            continue
        raise AssertionError('accepted %r' % (bad,))
    sec = lambda i, name, size, align=2: N(idx=i, name=name, size=size, align=align)
    files = {'a': [sec(1, '.text', 99), sec(2, '.hot.20.late', 10), sec(3, '.hot.10.big', 24)],
             'b': [sec(1, '.hot.10.other', 8), sec(2, '.hot.30.none', 32), sec(3, '.hot.40.wide', 4, 32)]}
    real = smz.elf.Elf.load
    smz.elf.Elf.load = lambda path: N(sections=files[path])
    try:
        placed = smz.place_hot(['a', 'b'], [(0x80000100, 32), (0x80000200, 16)])
        assert placed == [[(0, '.hot.10.big'), (1, '.hot.10.other')], [(0, '.hot.20.late')]]
        files['a'].append(sec(4, '.hot.big', 4))
        try:
            smz.place_hot(['a', 'b'], [(0x80000100, 32)])
        except ValueError as error:
            assert '.hot.big' in str(error)
        else:
            raise AssertionError('accepted a hot section without a priority')
    finally:
        smz.elf.Elf.load = real


def test_smz_builder_lists_a_shared_module_once():
    import inspect
    from elekloader.sdk.syntakt import smz
    source=inspect.getsource(smz.build)
    assert "modules.extend(m for m in config.get('modules',[]) if m not in modules)" in source


def test_digimono_audio_change_keeps_every_other_engine_identical():
    from copy import deepcopy
    from test_st_common_regressions import check_digimono_audio_change
    old={'machines':[66,67,68,69,65,71],'modules':['a','st_subtype_module'],
         'source_sha256':{},'object_sha256':{f'audio{m}-{n}.o':f'{m}-{n}' for m in range(3) for n in range(3)}}
    new=deepcopy(old)
    new['object_sha256']['audio2-0.o']='changed adapter'
    new['object_sha256']['audio2-3.o']='new mono2k'
    new['source_sha256']['/mods/digimono-st/mono2k.c']='source'
    check_digimono_audio_change(new,old)
    bad=[]
    for name in ('audio0-0.o','audio1-1.o','audio2-1.o','audio2-2.o','audio9-0.o'):
        report=deepcopy(new);report['object_sha256'][name]='unexpected';bad.append(report)
    report=deepcopy(new);del report['object_sha256']['audio0-1.o'];bad.append(report)
    report=deepcopy(new);report['modules'].reverse();bad.append(report)
    report=deepcopy(new);report['machines'][-1]=72;bad.append(report)
    report=deepcopy(new);report['source_sha256'].clear();bad.append(report)
    for report in bad:
        try:check_digimono_audio_change(report,old)
        except AssertionError:pass
        else:raise AssertionError('accepted unrelated AUDIO change')


def test_digimono_ens_change_is_limited_to_two_existing_objects():
    from copy import deepcopy
    from test_st_common_regressions import check_digimono_ens_change
    old={'machines':[66,67,68,69,65,71],'modules':['st_stereo_module','st_subtype_module'],
         'source_sha256':{},'object_sha256':{f'audio{m}-{n}.o':f'{m}-{n}' for m in range(3) for n in range(4)}}
    new=deepcopy(old)
    for n in (0,3):new['object_sha256'][f'audio2-{n}.o']='ENS '+str(n)
    new['source_sha256']['/mods/digimono-st/mono2k/ens.inc']='source'
    check_digimono_ens_change(new,old)
    bad=[]
    for name in ('audio0-0.o','audio1-1.o','audio2-1.o','audio2-2.o','audio9-0.o'):
        report=deepcopy(new);report['object_sha256'][name]='unexpected';bad.append(report)
    for name in ('audio0-1.o','audio2-0.o','audio2-3.o'):
        report=deepcopy(new);del report['object_sha256'][name];bad.append(report)
    report=deepcopy(new);report['modules'].reverse();bad.append(report)
    report=deepcopy(new);report['machines'][-1]=72;bad.append(report)
    report=deepcopy(new);report['source_sha256'].clear();bad.append(report)
    for n in (0,3):
        report=deepcopy(new);report['object_sha256'][f'audio2-{n}.o']=old['object_sha256'][f'audio2-{n}.o'];bad.append(report)
    for report in bad:
        try:check_digimono_ens_change(report,old)
        except AssertionError:pass
        else:raise AssertionError('accepted unrelated or incomplete ENS AUDIO change')


def test_digimono_fm_replacement_is_limited_to_its_adapter_and_new_engine():
    from copy import deepcopy
    from test_st_common_regressions import check_digimono_fm_change
    old={'machines':[66,67,68,69,65,71],'modules':['st_subtype_module'],
         'source_sha256':{},'object_sha256':{f'audio{m}-{n}.o':f'{m}-{n}' for m in range(3) for n in range(4)}}
    new=deepcopy(old)
    for n in (0,3):new['object_sha256'][f'audio2-{n}.o']='FM '+str(n)
    new['object_sha256']['audio2-4.o']='new FM'
    new['source_sha256']['/mods/digimono-st/fmplus.c']='source'
    check_digimono_fm_change(new,old)
    bad=[]
    for name in ('audio0-0.o','audio1-1.o','audio2-1.o','audio2-2.o','audio9-0.o'):
        report=deepcopy(new);report['object_sha256'][name]='unexpected';bad.append(report)
    for name in ('audio0-1.o','audio2-0.o','audio2-3.o','audio2-4.o'):
        report=deepcopy(new);del report['object_sha256'][name];bad.append(report)
    report=deepcopy(new);report['source_sha256'].clear();bad.append(report)
    report=deepcopy(new);report['modules'].append('unexpected');bad.append(report)
    for report in bad:
        try:check_digimono_fm_change(report,old)
        except AssertionError:pass
        else:raise AssertionError('accepted unrelated or incomplete FM+ replacement')


def test_wavetable_added_to_a_bank_changes_nothing_else():
    from copy import deepcopy
    from test_st_common_regressions import check_wavetable_added
    old={'machines':[66,67,68,69,65],'modules':['a','fm_tone_module','b'],
         'source_sha256':{},'object_sha256':{f'audio{m}-{n}.o':f'{m}-{n}' for m in range(2) for n in range(4)}}
    new=deepcopy(old)
    new['machines'].append(72)
    new['modules']=['a','fm_tone_module','wt_slot_module','b']
    for n in range(2):new['object_sha256'][f'audio2-{n}.o']='wt'+str(n)
    new['source_sha256']['/mods/wavetable-st/engine.c']='source'
    check_wavetable_added(new,old)
    for change in ('object','machine','module','folder'):
        bad=deepcopy(new)
        if change=='object':bad['object_sha256']['audio1-3.o']='changed'
        elif change=='machine':bad['machines']=[66,67,68,69,72,65]
        elif change=='module':bad['modules']=['a','fm_tone_module','b','wt_slot_module']
        else:bad['object_sha256']['audio3-0.o']='elsewhere'
        try:check_wavetable_added(bad,old)
        except AssertionError:continue
        raise AssertionError(change+' accepted')
    # With the samplers' change: their objects may move, nothing else may.
    moved=deepcopy(new);moved['object_sha256']['audio0-1.o']='playhead'
    check_wavetable_added(moved,old,True)
    for name in ('audio1-3.o',):
        bad=deepcopy(moved);bad['object_sha256'][name]='changed'
        try:check_wavetable_added(bad,old,True)
        except AssertionError:continue
        raise AssertionError(name+' accepted')
    try:check_wavetable_added(new,old,True)
    except AssertionError:pass
    else:raise AssertionError('samplers said changed but identical')


def test_grain_added_to_a_bank_changes_nothing_else():
    from copy import deepcopy
    from test_st_common_regressions import check_grain_added
    old={'machines':[66,67,68,69,65,72],'modules':['sp_sampler_input_module','fm_tone_module','wt_slot_module','b'],
         'source_sha256':{},'object_sha256':{f'audio{m}-{n}.o':f'{m}-{n}' for m in range(3) for n in range(3)}}
    new=deepcopy(old)
    new['machines'].append(73)
    new['modules']=['sp_sampler_input_module','fm_tone_module','wt_slot_module','grain_input_module','b']
    for n in range(2):new['object_sha256'][f'audio3-{n}.o']='grain'+str(n)
    new['source_sha256']['/mods/grain-st/engine.c']='source'
    check_grain_added(new,old)
    for change in ('object','machine','module','folder'):
        bad=deepcopy(new)
        if change=='object':bad['object_sha256']['audio1-2.o']='changed'
        elif change=='machine':bad['machines']=[66,67,68,69,73,65,72]
        elif change=='module':bad['modules']=['sp_sampler_input_module','fm_tone_module','wt_slot_module','b','grain_input_module']
        else:bad['object_sha256']['audio4-0.o']='elsewhere'
        try:check_grain_added(bad,old)
        except AssertionError:continue
        raise AssertionError(change+' accepted')


def test_digimono_added_to_a_bank_changes_nothing_else():
    from copy import deepcopy
    from test_st_common_regressions import check_digimono_added
    old={'machines':[66,67,68,69,65],'modules':['a','fm_tone_module','b'],
         'source_sha256':{},'object_sha256':{f'audio{m}-{n}.o':f'{m}-{n}' for m in range(2) for n in range(4)}}
    new=deepcopy(old)
    new['machines'].append(71)
    new['modules']=['a','fm_tone_module','st_subtype_module','b']
    for n in range(6):new['object_sha256'][f'audio2-{n}.o']='mnm'+str(n)
    new['source_sha256']['/mods/digimono-st/dpro.c']='source'
    check_digimono_added(new,old)
    bad=[]
    for name in ('audio0-0.o','audio1-3.o'):
        report=deepcopy(new);report['object_sha256'][name]='unexpected';bad.append(report)
    report=deepcopy(new);report['object_sha256']['audio3-0.o']='unexpected';bad.append(report)
    report=deepcopy(new);del report['object_sha256']['audio1-1.o'];bad.append(report)
    report=deepcopy(new);report['modules']=['a','fm_tone_module','b','st_subtype_module'];bad.append(report)
    report=deepcopy(new);report['machines']=[66,67,68,69,65,70];bad.append(report)
    report=deepcopy(new);report['source_sha256'].clear();bad.append(report)
    for report in bad:
        try:check_digimono_added(report,old)
        except AssertionError:pass
        else:raise AssertionError('accepted more than SY MnM added')
    try:check_digimono_added(new,new)
    except AssertionError:pass
    else:raise AssertionError('accepted a baseline that already has SY MnM')


def test_digimono_dpro_addition_is_limited_to_its_adapter_and_new_engine():
    from copy import deepcopy
    from test_st_common_regressions import check_digimono_dpro_change
    old={'machines':[66,67,68,69,65,71],'modules':['st_subtype_module'],
         'source_sha256':{},'object_sha256':{f'audio{m}-{n}.o':f'{m}-{n}' for m in range(3) for n in range(5)}}
    new=deepcopy(old)
    for n in (0,3):new['object_sha256'][f'audio2-{n}.o']='DPRO '+str(n)
    new['object_sha256']['audio2-5.o']='new DigiPRO'
    new['source_sha256']['/mods/digimono-st/dpro.c']='source'
    check_digimono_dpro_change(new,old)
    bad=[]
    for name in ('audio0-0.o','audio1-1.o','audio2-1.o','audio2-2.o','audio2-4.o','audio9-0.o'):
        report=deepcopy(new);report['object_sha256'][name]='unexpected';bad.append(report)
    for name in ('audio0-1.o','audio2-0.o','audio2-3.o','audio2-5.o'):
        report=deepcopy(new);del report['object_sha256'][name];bad.append(report)
    for n in (0,3):
        report=deepcopy(new);report['object_sha256'][f'audio2-{n}.o']=old['object_sha256'][f'audio2-{n}.o'];bad.append(report)
    report=deepcopy(new);report['source_sha256'].clear();bad.append(report)
    report=deepcopy(new);report['modules'].append('unexpected');bad.append(report)
    report=deepcopy(new);report['machines'][-1]=72;bad.append(report)
    for report in bad:
        try:check_digimono_dpro_change(report,old)
        except AssertionError:pass
        else:raise AssertionError('accepted unrelated or incomplete DigiPRO addition')


def test_an_smz_source_pins_what_it_incbins():
    from elekloader.sdk.syntakt.smz import source_inputs
    with tempfile.TemporaryDirectory() as tmp:
        open(os.path.join(tmp, 'blob.bin'), 'wb').write(bytes(range(256)))
        open(os.path.join(tmp, 'part.s'), 'w').write('.long 1\n')
        src = os.path.join(tmp, 'main.s')
        open(src, 'w').write('.include "part.s"\n.incbin "blob.bin",0x0,0x10\n')
        inputs = {}
        source_inputs(src, tmp, inputs)
        assert sorted(os.path.basename(k) for k in inputs) == ['blob.bin', 'main.s', 'part.s']


def test_internal_smz_services_are_explicit_acyclic_and_included_once():
    from pathlib import Path
    from elekloader.sdk.syntakt.smz import service_modules
    with tempfile.TemporaryDirectory() as tmp:
        root=Path(tmp).resolve()
        def mod(name,services=(),internal=False):
            p=root/name;p.mkdir(exist_ok=True)
            (p/'mod.json').write_text(json.dumps(dict(id=name,internal_service=internal,smz_module=dict(services=list(services)))))
            return p
        state=mod('state-st',internal=True);arp=mod('arp-st',['state-st']);lfo=mod('lfo3-st',['state-st'])
        assert service_modules([arp,lfo,state,arp])==[state,arp,lfo]
        mod('state-st',['arp-st'],True);mod('arp-st',['state-st'],True)
        try:service_modules([arp])
        except ValueError as e:assert 'cyclic' in str(e)
        else:raise AssertionError('accepted a cyclic service graph')
        mod('state-st',internal=False);mod('arp-st',['state-st'])
        try:service_modules([arp])
        except ValueError as e:assert 'not an internal' in str(e)
        else:raise AssertionError('accepted a user module as an internal service')
        mod('arp-st',['../state-st'])
        try:service_modules([arp])
        except ValueError as e:assert 'invalid' in str(e)
        else:raise AssertionError('accepted an escaping service path')


def test_high_ram_windows_stay_in_the_retired_blob():
    """<syntakt/high-ram.h>: windows inside the blob the core streams, clear
    of the resident core, and the core still replaces every stock blob path."""
    import re
    root = os.path.dirname(HERE)
    text = open(os.path.join(root, 'elekloader/sdk/include/syntakt/high-ram.h'), encoding='utf-8').read()
    v = {k: int(n, 16) for k, n in re.findall(r'#define ST_HIGH_RAM(\w*) (0x[0-9a-f]+)u', text)}
    from elekloader.devices.syntakt import DEVICE
    assert DEVICE.ddr_for('2.12.3') == (0x46000000, 0x46010000)
    core = DEVICE.ddr_for('2.13.0')
    assert core == (0x46000000, 0x46020000)
    assert (v[''], v['_END']) == (0x4584f2c0, 0x4784f2c0)
    assert (v['_CORE'], v['_UPPER']) == core
    assert v['_UPPER'] < v['_END']
    assert v[''] <= v['_RECORDER'] < v['_RECORDER_END'] <= v['_CORE'] and not v['_RECORDER'] & 0xffff
    assert v['_RECORDER_END'] - v['_RECORDER'] == 2 * 60 * 48000
    assert v['_RECORDER_END'] <= v['_SEQ128'] and v['_SEQ128'] + 3 * 0x2138c <= v['_CORE']
    assert v['_SEQ128'] + 3 * 0x2138c <= v['_SEQ128_FILE'] and v['_SEQ128_FILE_END'] - v['_SEQ128_FILE'] == 0xa0000
    assert v['_SEQ128_FILE_END'] <= v['_SEQ128_MORE'] and v['_SEQ128_MORE'] + 26 * 0xb000 <= v['_CORE']
    assert 0x40000 + 5 * 0xb000 <= v['_SEQ128_FILE_END'] - v['_SEQ128_FILE']
    assert v['_UPPER'] <= v['_PERFFX'] < v['_PERFFX_TAKE'] < v['_PERFFX_END'] <= v['_END']
    assert v['_PERFFX_END'] <= v['_SEQ128_SLOTS'] and v['_SEQ128_SLOTS'] + 97 * 0xb000 <= v['_END']
    assert v['_PERFFX_TAKE'] - v['_PERFFX'] == v['_PERFFX_END'] - v['_PERFFX_TAKE'] == 10 * 1024**2
    assert (v['_PERFFX_TAKE'] - v['_PERFFX']) // 8 >= 3 * 4 * 96000  # two bars plus phase at 30 BPM
    sites = {int(s['addr'], 16): s.get('target') for s in
             json.load(open(os.path.join(root, 'mods/core-st/mod.json')))['sites'] if 'addr' in s}
    assert sites.get(0x4008287a) == 'core_pool_blob'      # the builder's only call
    assert sites.get(0x40082fb6) == 'core_pool_count'     # the sender's blob reads
    assert sites.get(0x40082fce) == 'core_pool_map'
    rec = os.path.join(root, 'mods/recorder-st')
    assert '#define REC_PCM ((short *)ST_HIGH_RAM_RECORDER)' in open(os.path.join(rec, 'main.c')).read()
    assert 'MALLOC(2u*SAM_MAX_FRAMES)' not in open(os.path.join(rec, 'recorder.c')).read()


if __name__ == '__main__':
    import traceback
    ok = failed = 0
    for n in sorted(k for k in globals() if k.startswith('test_')):
        try:
            globals()[n]()
            print('ok      %s' % n)
            ok += 1
        except Exception:
            print('FAIL    %s' % n)
            traceback.print_exc()
            failed += 1
    print('%d passed, %d failed' % (ok, failed))
    sys.exit(1 if failed else 0)
