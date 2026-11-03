#!/usr/bin/env python3
"""Package the user's existing private research tables for local Soundboy.

The output is deliberately git-ignored. No firmware, table data, or captures
are downloaded or checked into source control.
"""
import argparse
import hashlib
import importlib.util
from pathlib import Path
import struct
import sys

sys.dont_write_bytecode = True
ROOT = Path(__file__).resolve().parents[1]
DEFAULT_RESEARCH = Path.home() / 'Documents/ChatGPT/dn2/research/fmplus-reference'
EXPECTED = {
    'wave': 'ca8bf9567361acd9e56c5ace85bfffee3526ebe8cc6771a585faff77fcc3c0d6',
    'pitch': '38fd98da356712fd47e4c9576fa00bfeb4e6ed30e0a237f815d4a0fb8fd24871',
    'tone': '6e19dd8ee49a10237df7a863f0436c5abf4ae5ecb2335cf63b7100c84304259d',
}


def module(name, path):
    spec = importlib.util.spec_from_file_location(name, path)
    obj = importlib.util.module_from_spec(spec)
    sys.modules[spec.name] = obj
    spec.loader.exec_module(obj)
    return obj


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--research', type=Path, default=DEFAULT_RESEARCH)
    parser.add_argument('--output', type=Path, default=ROOT/'private/fmplus/tables.bin')
    args = parser.parse_args()
    root = args.research.resolve()
    static = module('soundboy_table_static', root/'fmstatic-faithful/model.py')
    dynamic = module('soundboy_table_dynamic', root/'fmdynamic-faithful/model.py')
    saw = module('soundboy_table_saw', root/'saw-faithful/model.py')
    tables = static.load_local_tables(root/'fmstatic-faithful/local-tables.bin')
    tables['decay'] = dynamic.load_decay(root/'fmdynamic-faithful/local-decay.bin')
    saw_data = saw.load_saw_tables()
    tables.update({name: saw_data[name] for name in ('kernel','filter','detune')})
    result = bytearray(b'FMP2')
    for name, size in [('wave',8192),('pitch',2048),('tone',128),('decay',129),
                       ('kernel',0x221),('filter',0x841),('detune',512)]:
        values = tables[name]
        if len(values) != size or any(not 0 <= value < 2**24 for value in values):
            raise ValueError(f'Unexpected local table: {name}')
        raw = b''.join(value.to_bytes(3,'little') for value in values)
        if name in EXPECTED and hashlib.sha256(raw).hexdigest() != EXPECTED[name]:
            raise ValueError(f'The {name} table does not match the documented reference')
        result += name.encode('ascii').ljust(8,b'\0') + struct.pack('<I',size) + raw
        checksum = 14695981039346656037
        for byte in raw:
            checksum = ((checksum ^ byte) * 1099511628211) & ((1 << 64) - 1)
        result += struct.pack('<Q',checksum)
    # Exclusive creation prevents accidentally replacing another private asset.
    args.output.parent.mkdir(parents=True,exist_ok=True)
    with args.output.open('xb') as stream:
        stream.write(result)
    print(f'Prepared private FM+/SAW tables at {args.output} ({len(result)} bytes).')
    print('Keep this file private; transfer it to another device separately from Git.')


if __name__ == '__main__':
    main()
