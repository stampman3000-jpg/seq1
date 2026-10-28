#!/usr/bin/env python3
"""ASan-check real sample/pattern/project/preset loads in a temporary folder.

No audio device is opened. Sampler DSP and the test are address-sanitized;
other objects are from the ordinary application build.
"""
import shlex
import tempfile
from pathlib import Path
from run_perc_dsp_test import ROOT, cmake_flags, run


def main():
    build = ROOT / 'build'
    print(run(['cmake', '--build', str(build), '--parallel', '3']))
    flags = sum((list(x) for x in cmake_flags(build / 'CMakeFiles/seq1.dir/flags.make')), [])
    link = shlex.split((build / 'CMakeFiles/seq1.dir/link.txt').read_text())
    with tempfile.TemporaryDirectory(prefix='soundboy-sampler-lifetime-') as td:
        tmp = Path(td)
        for src, name in [('tools/test_sampler_asset_lifetime.cpp', 'test.o'),
                          ('src/Sampler_Engine.cpp', 'sampler.o')]:
            run([link[0], *flags, '-UNDEBUG', '-fsanitize=address',
                 '-fno-omit-frame-pointer', '-c', str(ROOT / src), '-o', str(tmp / name)])
        cmd = link.copy()
        for i, arg in enumerate(cmd):
            if arg.endswith('/src/main.cpp.o'):
                cmd[i] = str(tmp / 'test.o')
            elif arg.endswith('/src/Sampler_Engine.cpp.o'):
                cmd[i] = str(tmp / 'sampler.o')
            elif arg == '-o':
                cmd[i+1] = str(tmp / 'test')
        cmd.insert(1, '-fsanitize=address')
        run(cmd, cwd=build)
        slots = tmp / 'slots'
        slots.mkdir()
        print(run([str(tmp / 'test'), str(slots)], cwd=slots))


if __name__ == '__main__':
    main()
