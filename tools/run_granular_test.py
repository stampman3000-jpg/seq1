#!/usr/bin/env python3
"""Offline Granular checks and bit-identical ordinary Sampler comparison."""
import re,shlex,tempfile
from pathlib import Path
from run_perc_dsp_test import ROOT,run,cmake_flags

def main():
    build=ROOT/'build';out=build/'grain-check';out.mkdir(exist_ok=True)
    print(run(['cmake','--build',str(build),'--parallel','3']))
    flags=sum((list(x) for x in cmake_flags(build/'CMakeFiles/seq1.dir/flags.make')),[])
    link=shlex.split((build/'CMakeFiles/seq1.dir/link.txt').read_text());cxx=link[0]
    with tempfile.TemporaryDirectory(prefix='soundboy-grain-') as td:
        temp=Path(td)
        def compile(source,obj):run([cxx,*flags,'-c',str(source),'-o',str(obj)])
        def binary(source,name,sampler=None):
            obj=temp/(name+'.o');compile(source,obj)
            cmd=link.copy()
            for i,arg in enumerate(cmd):
                if arg.endswith('/src/main.cpp.o'):cmd[i]=str(obj)
                elif sampler and arg.endswith('/src/Sampler_Engine.cpp.o'):cmd[i]=str(sampler)
                elif arg=='-o':cmd[i+1]=str(temp/name)
            run(cmd,cwd=build);return temp/name
        beforeObj=temp/'sampler_before.o';compile(build/'grain-start/src/Sampler_Engine.cpp',beforeObj)
        logs={}
        for label,sampler in [('before',beforeObj),('after',None)]:
            exe=binary(ROOT/'tools/test_sampler_granular.cpp',label,sampler)
            args=[str(exe),str(out/label)]+(['--render-only'] if label=='before' else [])
            logs[label]=run(args);print(label+'\n'+logs[label]);(out/(label+'.log')).write_text(logs[label])
        hashes=lambda s:dict(re.findall(r'SAMPLE (\d+) hash=(\d+)',s))
        assert len(hashes(logs['before']))==4 and hashes(logs['before'])==hashes(logs['after']), 'Ordinary Sampler DSP changed'
        print('PASS: four ordinary Sample renders match the saved baseline exactly')
        for name in ['test_engine_navigation','test_engine_screen','test_grain_persistence']:
            exe=binary(ROOT/'tools'/(name+'.cpp'),name)
            if name=='test_grain_persistence':
                isolated=temp/'slots';isolated.mkdir();print(run([str(exe),str(isolated)],cwd=isolated))
            else:print(run([str(exe)]))
if __name__=='__main__':main()
