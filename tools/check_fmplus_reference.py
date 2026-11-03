#!/usr/bin/env python3
"""Compare the C++ fixed-point port with the user's local Python reference.

The reference tables remain in the separate research workspace, never copied
into source or generated test fixtures. Runs without an audio device.
"""
import argparse
import ctypes
import importlib.util
from pathlib import Path
import struct
import subprocess
import sys

sys.dont_write_bytecode = True
ROOT = Path(__file__).resolve().parents[1]
DEFAULT_RESEARCH = Path.home() / 'Documents/ChatGPT/dn2/research/fmplus-reference'


def load_module(path):
    spec = importlib.util.spec_from_file_location('soundboy_fmplus_reference', path)
    module = importlib.util.module_from_spec(spec)
    sys.modules[spec.name] = module
    spec.loader.exec_module(module)
    return module


def load_packaged_tables(path):
    """Read the private Soundboy bundle without copying extracted captures."""
    data = path.read_bytes()
    if data[:4] != b'FMP2':
        raise ValueError('Invalid private table bundle')
    offset, tables = 4, {}
    for name, size in [('wave',8192),('pitch',2048),('tone',128),('decay',129),
                       ('kernel',0x221),('filter',0x841),('detune',512)]:
        if offset + 12 > len(data):
            raise ValueError('Truncated private table bundle')
        actual = data[offset:offset+8].rstrip(b'\0').decode('ascii')
        count = struct.unpack_from('<I',data,offset+8)[0]
        offset += 12
        end = offset + 3*size
        if actual != name or count != size or end+8 > len(data):
            raise ValueError(f'Invalid private table entry: {name}')
        raw = data[offset:end]
        checksum = 14695981039346656037
        for byte in raw:
            checksum = ((checksum ^ byte) * 1099511628211) & ((1 << 64) - 1)
        if checksum != struct.unpack_from('<Q',data,end)[0]:
            raise ValueError(f'Corrupt private table entry: {name}')
        tables[name] = [int.from_bytes(raw[i:i+3],'little') for i in range(0,len(raw),3)]
        offset = end+8
    if offset != len(data):
        raise ValueError('Trailing data in private table bundle')
    return tables


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--research', type=Path, default=DEFAULT_RESEARCH)
    parser.add_argument('--bundle', type=Path,
                        help='use the private Soundboy table bundle instead of research captures')
    parser.add_argument('--optimization', choices=('2','3'), default='2',
                        help='C++ optimization level for the comparison bridge')
    parser.add_argument('--native', action='store_true',
                        help='also use native CPU instructions, as in the Pi build')
    parser.add_argument('--blocks', type=int, default=144,
                        help='blocks per case (2800 also covers a held note over one second)')
    args = parser.parse_args()
    if args.blocks < 112:
        parser.error('--blocks must be at least 112 to include retrigger cases')
    ref = load_module(args.research / 'fmstatic-faithful/model.py')
    parallel = load_module(args.research / 'fmparallel-faithful/model.py')
    dynamic = load_module(args.research / 'fmdynamic-faithful/model.py')
    saw = load_module(args.research / 'saw-faithful/model.py')
    if args.bundle:
        tables = load_packaged_tables(args.bundle)
    else:
        tables = ref.load_local_tables(args.research / 'fmstatic-faithful/local-tables.bin')
        tables['decay'] = dynamic.load_decay(args.research / 'fmdynamic-faithful/local-decay.bin')
        saw_tables = saw.load_saw_tables()
        for name in ('kernel', 'filter', 'detune'):
            tables[name] = saw_tables[name]
    build = ROOT / 'build/fmplus-reference-check'
    build.mkdir(parents=True, exist_ok=True)
    library = build / ('bridge.dylib' if sys.platform == 'darwin' else 'bridge.so')
    flags = ['c++', '-std=c++17', '-O'+args.optimization, '-fPIC', '-shared']
    if args.native:
        flags += ['-march=native', '-fno-math-errno']
    subprocess.run(flags + [str(ROOT / 'tools/fmplus_reference_bridge.cpp'),
                            '-o', str(library)], check=True)
    lib = ctypes.CDLL(str(library))
    ptr = ctypes.c_void_p
    u32p = ctypes.POINTER(ctypes.c_uint32)
    lib.fm_tables_new.restype = ptr
    lib.fm_tables_free.argtypes = [ptr]
    lib.fm_tables_set.argtypes = [ptr, ctypes.c_int, u32p, ctypes.c_int]
    for label in ('static', 'parallel', 'dynamic'):
        getattr(lib, f'fm_{label}_new').argtypes = [ctypes.c_int32]
        getattr(lib, f'fm_{label}_new').restype = ptr
        getattr(lib, f'fm_{label}_free').argtypes = [ptr]
        getattr(lib, f'fm_{label}_block').argtypes = [ptr, ptr, u32p, ctypes.c_int32, ctypes.c_int, u32p, u32p]
    lib.fm_saw_new.argtypes = [ctypes.c_int32]
    lib.fm_saw_new.restype = ptr
    lib.fm_saw_free.argtypes = [ptr]
    u64p = ctypes.POINTER(ctypes.c_uint64)
    lib.fm_saw_block.argtypes = [ptr, ptr, u32p, ctypes.c_int32, u32p, u32p, u32p, u32p, u64p]
    lib.fm_player_new.restype = ptr
    lib.fm_player_free.argtypes = [ptr]
    lib.fm_player_block.argtypes = [ptr, ptr, ctypes.c_int, ctypes.POINTER(ctypes.c_int),
                                    ctypes.c_int, ctypes.c_int, u32p]
    native_tables = lib.fm_tables_new()
    try:
        for i, name in enumerate(('wave', 'pitch', 'tone', 'decay', 'kernel', 'filter', 'detune')):
            values = (ctypes.c_uint32 * len(tables[name]))(*tables[name])
            assert lib.fm_tables_set(native_tables, i, values, len(values))
        cases = [
            ([60,64,80,30,80,64,98,64],60),
            ([0]*8,36), ([64]*8,60), ([127]*8,96),
            ([82,64,100,127,82,60,80,64],48),
            ([60,64,127,112,80,127,98,64],72),
        ]
        for machine, (label, cls, state_end) in enumerate([('static', ref.FMStaticVoice, 0x2b),
                                      ('parallel', parallel.FMParallelVoice, 0x35),
                                      ('dynamic', dynamic.FMDynamicVoice, 0x2f)]):
            blocks = 0
            for knobs, note in cases:
                host = ref.ReferenceHost(knobs)
                initial = (60 << 11) // 12
                python_voice = cls(tables, initial)
                native_voice = getattr(lib, f'fm_{label}_new')(initial)
                player = lib.fm_player_new()
                host.note_on(note)
                try:
                    for block in range(args.blocks):
                        if block == 32:
                            for i in range(8): host.set_knob(i, 127-knobs[i])
                        if block == 67: host.note_on(96 if note < 90 else 36)
                        if block == 103: host.note_off()
                        if block == 111: host.note_on(note)
                        controls, note_word, trigger = host.next()
                        expected = python_voice.process(controls, note_word, trigger)
                        out = (ctypes.c_uint32 * 16)()
                        state = (ctypes.c_uint32 * 64)()
                        params = (ctypes.c_uint32 * 8)(*controls)
                        getattr(lib, f'fm_{label}_block')(native_voice, native_tables, params, note_word, trigger, out, state)
                        actual = list(out)
                        if actual != expected:
                            i = next(i for i in range(16) if actual[i] != expected[i])
                            raise AssertionError(f'{label} {knobs} block {block} sample {i}: {actual[i]:06x} != {expected[i]:06x}')
                        played = (ctypes.c_uint32 * 16)()
                        targets = (ctypes.c_int * 8)(*host.target)
                        lib.fm_player_block(player,native_tables,machine,targets,host.visible_note,trigger,played)
                        if list(played) != expected:
                            i = next(i for i in range(16) if played[i] != expected[i])
                            raise AssertionError(f'{label} player {knobs} block {block} sample {i}: {played[i]:06x} != {expected[i]:06x}')
                        for i in range(0x10, state_end):
                            if state[i] != python_voice.voice[i]:
                                raise AssertionError(f'{label} {knobs} block {block} state {i:02x}: {state[i]:06x} != {python_voice.voice[i]:06x}')
                        blocks += 1
                finally:
                    getattr(lib, f'fm_{label}_free')(native_voice)
                    lib.fm_player_free(player)
            print(f'PASS: FM {label}: {blocks} blocks, {blocks*16} samples, player and {state_end-0x10} state words match the local reference')
        blocks = 0
        for knobs, note in cases + [([0]*8, 0), ([127]*8, 127)]:
            host = ref.ReferenceHost(knobs)
            initial = (60 << 11) // 12
            python_voice = saw.SawVoice(tables, initial)
            native_voice = lib.fm_saw_new(initial)
            player = lib.fm_player_new()
            host.note_on(note)
            try:
                for block in range(args.blocks):
                    if block == 32:
                        for i in range(8): host.set_knob(i, 127-knobs[i])
                    if block == 67: host.note_on(96 if note < 90 else 36)
                    if block == 103: host.note_off()
                    if block == 111: host.note_on(note)
                    controls, note_word, trigger = host.next()
                    expected = python_voice.process(controls, note_word, trigger)
                    out = (ctypes.c_uint32 * 16)()
                    xs = (ctypes.c_uint32 * 64)(); ys = (ctypes.c_uint32 * 64)()
                    ring = (ctypes.c_uint32 * 64)(); state = (ctypes.c_uint64 * 17)()
                    params = (ctypes.c_uint32 * 8)(*controls)
                    lib.fm_saw_block(native_voice, native_tables, params, note_word, out, xs, ys, ring, state)
                    if list(out) != expected:
                        i = next(i for i in range(16) if out[i] != expected[i])
                        raise AssertionError(f'saw {knobs} block {block} sample {i}: {out[i]:06x} != {expected[i]:06x}')
                    played = (ctypes.c_uint32 * 16)()
                    targets = (ctypes.c_int * 8)(*host.target)
                    lib.fm_player_block(player,native_tables,3,targets,host.visible_note,trigger,played)
                    if list(played) != expected:
                        i = next(i for i in range(16) if played[i] != expected[i])
                        raise AssertionError(f'saw player {knobs} block {block} sample {i}: {played[i]:06x} != {expected[i]:06x}')
                    for label, actual, expected_words in [('x', list(xs), python_voice.x),
                                                          ('y', list(ys), python_voice.y),
                                                          ('ring', list(ring), python_voice.ring)]:
                        if actual != expected_words:
                            i = next(i for i in range(64) if actual[i] != expected_words[i])
                            raise AssertionError(f'saw {knobs} block {block} {label}[{i}]: {actual[i]:06x} != {expected_words[i]:06x}')
                    expected_state = (python_voice.countdowns + python_voice.previous_inverse +
                                      [python_voice.position, python_voice.r7, python_voice.integrator,
                                       python_voice.filter_a, python_voice.filter_prev & ref.MASK24,
                                       python_voice.old_filter_index, python_voice.old_decay])
                    if list(state) != expected_state:
                        i = next(i for i in range(17) if state[i] != expected_state[i])
                        raise AssertionError(f'saw {knobs} block {block} state[{i}]: {state[i]:x} != {expected_state[i]:x}')
                    blocks += 1
            finally:
                lib.fm_saw_free(native_voice)
                lib.fm_player_free(player)
        print(f'PASS: SAW: {blocks} blocks, {blocks*16} samples, player and event, ring, sub and filter state match the local reference')
    finally:
        lib.fm_tables_free(native_tables)


if __name__ == '__main__':
    main()
