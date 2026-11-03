#!/usr/bin/env python3
"""Offline Soundboy integration checks; never opens audio or user slots."""
import argparse
import re
import shlex
import shutil
import subprocess
import tempfile
from pathlib import Path
import run_perc_dsp_test as dsp
from run_perc_dsp_test import ROOT, cmake_flags, run


def main():
    parser=argparse.ArgumentParser()
    parser.add_argument('--baseline',type=Path,help='optional pre-change Audio_Engine.cpp for protected-engine comparison')
    parser.add_argument('--quick',action='store_true',
                        help='run focused engine, screen and storage checks (useful on a Pi)')
    parser.add_argument('--keep-audio-fixture',action='store_true',
                        help='keep the compiled fixture for an explicitly requested device probe')
    options=parser.parse_args()
    build=ROOT/'build'
    print(run(['cmake','--build',str(build),'--parallel','3']))
    flags=sum((list(x) for x in cmake_flags(build/'CMakeFiles/seq1.dir/flags.make')),[])
    link=shlex.split((build/'CMakeFiles/seq1.dir/link.txt').read_text())
    with tempfile.TemporaryDirectory(prefix='soundboy-fmplus-test-') as directory:
        tmp=Path(directory)
        names=('test_engine_navigation','test_engine_screen','test_fmplus_ratio_display','test_lfo_routing_ui',
               'test_fmplus_storage','test_track_fx_storage','test_grain_persistence','render_synth_previews')
        if options.quick:
            names=('test_engine_screen','test_fmplus_ratio_display','test_fmplus_storage')
        for name in names:
            obj=tmp/(name+'.o');exe=tmp/name
            run([link[0],*flags,'-UNDEBUG','-c',str(ROOT/'tools'/(name+'.cpp')),'-o',str(obj)])
            cmd=link.copy()
            for i,arg in enumerate(cmd):
                if arg.endswith('/src/main.cpp.o'): cmd[i]=str(obj)
                elif arg=='-o': cmd[i+1]=str(exe)
            run(cmd,cwd=build)
            if name in ('test_fmplus_storage','test_track_fx_storage','test_grain_persistence'):
                folder=tmp/(name+'_slots');folder.mkdir()
                command=[str(exe),str(folder)]
            elif name=='test_lfo_routing_ui':
                command=[str(exe),str(tmp/'ui')]
            elif name=='render_synth_previews':
                command=[str(exe),str(tmp/'ui-previews')]
            else: command=[str(exe)]
            output=run(command,cwd=tmp).strip()
            print('\n'.join(output.splitlines()[-2:]) if name=='render_synth_previews' else output)
        dsp.TEST_SOURCE=ROOT/'tools/test_fmplus_audio.cpp'
        if options.quick:
            # Optimising the full audio fixture can take several minutes on a
            # Pi. The parent SSH session remains interruptible during that time.
            def run_slow(command,cwd=ROOT):
                result=subprocess.run(command,cwd=cwd,text=True,capture_output=True,timeout=600)
                if result.returncode:
                    raise RuntimeError(f"Command failed ({result.returncode}): {shlex.join(command)}\n{result.stdout}{result.stderr}")
                return result.stdout
            dsp.run=run_slow
        structured=cmake_flags(build/'CMakeFiles/seq1.dir/flags.make')
        checked_flags=(structured[0],structured[1],structured[2]+['-UNDEBUG'])
        exe=tmp/'fmplus_audio'
        dsp.compile_and_link(ROOT/'src/Audio_Engine.cpp',exe,tmp,checked_flags,link,build)
        print(run([str(exe),str(ROOT/'private/fmplus/tables.bin'),str(tmp),str(build/'fmplus-integration-ui')],cwd=tmp).strip())
        if options.keep_audio_fixture:
            shutil.copy2(exe,build/'fmplus-audio-fixture')
        if options.baseline:
            original=options.baseline.resolve()
            baseline=tmp/'baseline/src/Audio_Engine.cpp';baseline.parent.mkdir(parents=True)
            baseline.write_text(original.read_text()+'\nbool FMPlusTablesReady() { return false; }\n')
            (tmp/'baseline/miniaudio.h').symlink_to(ROOT/'miniaudio.h')
            dsp.TEST_SOURCE=ROOT/'tools/test_engine_lfo_dsp.cpp'
            hashes=[]
            for label,source in [('baseline',baseline),('current',ROOT/'src/Audio_Engine.cpp')]:
                test=tmp/('protected_'+label)
                dsp.compile_and_link(source,test,tmp,checked_flags,link,build)
                result=run([str(test)],cwd=tmp)
                hashes.append(dict(re.findall(r'^BASE (\w+) (\d+)',result,re.M)))
            assert len(hashes[0])==7 and hashes[0]==hashes[1], 'Existing engine audio changed'
            print('PASS: seven existing synth voices match the pre-change audio hashes')


if __name__=='__main__': main()
