#!/usr/bin/env python3
"""Check real sample-browser helpers without opening audio or user libraries."""
import shlex
import tempfile
from pathlib import Path
from run_perc_dsp_test import ROOT, cmake_flags, run


def main():
    build = ROOT / 'build'
    print(run(['cmake', '--build', str(build), '--parallel', '3']))
    flags = sum((list(x) for x in cmake_flags(build / 'CMakeFiles/seq1.dir/flags.make')), [])
    link = shlex.split((build / 'CMakeFiles/seq1.dir/link.txt').read_text())
    with tempfile.TemporaryDirectory(prefix='soundboy-sample-browser-') as td:
        tmp = Path(td)
        for name in ('test_sample_browser', 'test_sample_browser_screen'):
            obj = tmp / (name + '.o')
            exe = tmp / name
            run([link[0], *flags, '-UNDEBUG', '-c',
                 str(ROOT / 'tools' / (name + '.cpp')), '-o', str(obj)])
            cmd = link.copy()
            for i, arg in enumerate(cmd):
                if arg.endswith('/src/main.cpp.o'):
                    cmd[i] = str(obj)
                elif arg == '-o':
                    cmd[i + 1] = str(exe)
            run(cmd, cwd=build)
            args = [str(exe)]
            if name == 'test_sample_browser_screen':
                preview = build / 'sample-browser'
                preview.mkdir(exist_ok=True)
                args.append(str(preview / 'sample-browser.ppm'))
            print(run(args, cwd=tmp))


if __name__ == '__main__':
    main()
