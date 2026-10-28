#!/usr/bin/env python3
"""Build PRISM, compare existing synth outputs and run isolated UI/save tests."""
import re,shlex,shutil,tempfile
from pathlib import Path
import run_perc_dsp_test as dsp

def main():
    b=dsp.ROOT/'build';out=b/'prism';out.mkdir(exist_ok=True)
    print(dsp.run(['cmake','--build',str(b),'--parallel','3']))
    flags=dsp.cmake_flags(b/'CMakeFiles/seq1.dir/flags.make')
    link=shlex.split((b/'CMakeFiles/seq1.dir/link.txt').read_text())
    dsp.TEST_SOURCE=dsp.ROOT/'tools/test_prism_dsp.cpp'
    with tempfile.TemporaryDirectory(prefix='soundboy-prism-') as td:
        temp=Path(td);stage=temp/'baseline/src';stage.mkdir(parents=True)
        shutil.copy2(b/'prism-start/Audio_Engine.cpp',stage/'Audio_Engine.cpp')
        (temp/'baseline/miniaudio.h').symlink_to(dsp.ROOT/'miniaudio.h')
        logs={}
        for label,source in [('before',stage/'Audio_Engine.cpp'),('after',dsp.ROOT/'src/Audio_Engine.cpp')]:
            localflags=(flags[0]+(['-DPRISM_GUARD_ONLY'] if label=='before' else []),flags[1],flags[2])
            exe=temp/label;dsp.compile_and_link(source,exe,temp,localflags,link,b)
            logs[label]=dsp.run([str(exe),'--guard-only' if label=='before' else str(out/'audio')]);print(logs[label]);(out/(label+'.log')).write_text(logs[label])
        dsp.TEST_SOURCE=dsp.ROOT/'tools/render_prism_demo.cpp'
        demo=temp/'prism-demo'
        dsp.compile_and_link(dsp.ROOT/'src/Audio_Engine.cpp',demo,temp,flags,link,b)
        print(dsp.run([str(demo),str(out/'audio')]))
        hashes=lambda s:dict(re.findall(r'GUARD (\w+) hash=(\d+)',s))
        assert len(hashes(logs['before']))==5 and hashes(logs['before'])==hashes(logs['after']), 'Existing synth output changed'
        print('PASS existing FM/Dual/Perc/String/RUNG render hashes match the saved source')
        compilerflags=sum((list(v) for v in flags),[])
        for name in ['test_engine_navigation','test_engine_screen','test_prism_integration','render_synth_previews']:
            obj=temp/(name+'.o');exe=temp/name
            dsp.run([link[0],*compilerflags,'-c',str(dsp.ROOT/'tools'/(name+'.cpp')),'-o',str(obj)])
            cmd=link.copy()
            for i,a in enumerate(cmd):
                if a.endswith('/src/main.cpp.o'):cmd[i]=str(obj)
                elif a=='-o':cmd[i+1]=str(exe)
            dsp.run(cmd,cwd=b)
            if name=='test_prism_integration':
                slots=temp/'slots';slots.mkdir();log=dsp.run([str(exe),str(slots)],cwd=slots)
            elif name=='render_synth_previews':
                log=dsp.run([str(exe),str(out/'ui')]);(out/'render.log').write_text(log);log='\n'.join(log.splitlines()[-2:])
            else:log=dsp.run([str(exe)])
            print(log);(out/(name+'.log')).write_text(log)
if __name__=='__main__':main()
