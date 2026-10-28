#!/usr/bin/env python3
"""Verify insert DSP, old Tape audio, real callback, controls and save migration."""
import re,shlex,shutil,tempfile
from pathlib import Path
import run_perc_dsp_test as dsp

def main():
    root=dsp.ROOT;b=root/'build';out=b/'track-fx';out.mkdir(exist_ok=True)
    print(dsp.run(['cmake','--build',str(b),'--parallel','3']))
    flags=dsp.cmake_flags(b/'CMakeFiles/seq1.dir/flags.make')
    link=shlex.split((b/'CMakeFiles/seq1.dir/link.txt').read_text());flat=sum((list(v) for v in flags),[])
    with tempfile.TemporaryDirectory(prefix='soundboy-track-fx-') as td:
        tmp=Path(td);base=tmp/'baseline/src';base.mkdir(parents=True)
        shutil.copy2(b/'track-fx-start/Audio_Engine.cpp',base/'Audio_Engine.cpp')
        (tmp/'baseline/miniaudio.h').symlink_to(root/'miniaudio.h')
        v7=tmp/'v7/src';v7.mkdir(parents=True)
        for name in ('Audio_Engine.cpp','Track_Insert_FX.hpp'):
            shutil.copy2(b/'track-fx-v7'/name,v7/name)
        (tmp/'v7/miniaudio.h').symlink_to(root/'miniaudio.h')
        dsp.TEST_SOURCE=root/'tools/test_track_fx_audio.cpp'
        results={}
        for label,src in [('before',base/'Audio_Engine.cpp'),('v7',v7/'Audio_Engine.cpp'),('after',root/'src/Audio_Engine.cpp')]:
            local=(flags[0]+(['-DTRACK_INSERT_BASELINE'] if label=='before' else []),flags[1],flags[2])
            exe=tmp/('callback_'+label);dsp.compile_and_link(src,exe,tmp,local,link,b)
            modes=['dry','tape','tape_lock','tape_lfo','send']
            if label!='before':modes+=['comb','comb_lock','comb_lfo','prism_base','prism_shape','prism_motion','dual_zero_motion']
            if label=='after':modes+=['form','form_lock','form_lfo','verb','verb_lock','verb_lfo','stress','stress_reverb']
            results[label]={}
            for mode in modes:
                log=dsp.run([str(exe),mode]);print(label,log.strip());match=re.search(r'hash=(\d+)',log)
                if not match:raise RuntimeError('Missing callback hash')
                results[label][mode]=match.group(1)
        before,after=results['before'],results['after']
        for mode in ('dry','tape','tape_lock','tape_lfo','send'):
            if before[mode]!=after[mode]:raise RuntimeError('Legacy audio changed: '+mode)
        for mode in results['v7']:
            if results['v7'][mode]!=after[mode]:raise RuntimeError('Existing v7 audio changed: '+mode)
        if after['tape']!=after['tape_lock']:raise RuntimeError('Tape lock not honored')
        if after['comb']!=after['comb_lock']:raise RuntimeError('Comb locks not honored')
        if after['comb']==after['dry'] or after['comb']==after['comb_lfo']:raise RuntimeError('Comb or LFO had no effect')
        for mode in ('form','verb'):
            if after[mode]!=after[mode+'_lock']:raise RuntimeError(mode+' locks not honored')
            if after[mode]==after['dry'] or after[mode]==after[mode+'_lfo']:raise RuntimeError(mode+' or LFO had no effect')
        if after['prism_base'] in (after['prism_shape'],after['prism_motion']):raise RuntimeError('Engine-specific cross-track LFO had no effect')
        print('PASS real callback: legacy and v7 audio unchanged; insert P-locks and LFOs work')
        dsp.TEST_SOURCE=root/'tools/test_engine_lfo_dsp.cpp'
        engine_results={}
        for label,src in [('before',base/'Audio_Engine.cpp'),('after',root/'src/Audio_Engine.cpp')]:
            local=(flags[0]+(['-DENGINE_LFO_BASELINE'] if label=='before' else []),flags[1],flags[2])
            exe=tmp/('engine_'+label);dsp.compile_and_link(src,exe,tmp,local,link,b)
            log=dsp.run([str(exe)]);print(label,log.strip())
            engine_results[label]=dict(re.findall(r'^BASE (\w+) (\d+)',log,re.M))
        if len(engine_results['before'])!=7 or engine_results['before']!=engine_results['after']:
            raise RuntimeError('An existing synth render changed without an engine LFO route')
        print('PASS seven synth engines match the pre-pass source with new routes unused')
        reuse=tmp/'reuse/src';reuse.mkdir(parents=True)
        shutil.copy2(b/'health-check-start/Audio_Engine.cpp',reuse/'Audio_Engine.cpp')
        (tmp/'reuse/miniaudio.h').symlink_to(root/'miniaudio.h')
        dsp.TEST_SOURCE=root/'tools/test_voice_buffer_reuse.cpp'
        hashes=[]
        for label,src in [('previous',reuse/'Audio_Engine.cpp'),('current',root/'src/Audio_Engine.cpp')]:
            exe=tmp/('reuse_'+label);dsp.compile_and_link(src,exe,tmp,flags,link,b)
            log=dsp.run([str(exe)]);print(label,log.strip());hashes.append(log.strip())
        if hashes[0]!=hashes[1]:raise RuntimeError('String/LATEX buffer reuse changed')
        print('PASS reused String/LATEX buffer renders match the previous source')
        dsp.TEST_SOURCE=root/'tools/test_lfo_chunk_timing.cpp'
        lfo_exe=tmp/'lfo_chunk_timing'
        dsp.compile_and_link(root/'src/Audio_Engine.cpp',lfo_exe,tmp,flags,link,b)
        print(dsp.run([str(lfo_exe)]).strip())
        for name in ['test_track_fx_storage','test_grain_persistence','test_engine_navigation','test_engine_screen','test_track_fx_ui','test_lfo_routing_ui']:
            obj=tmp/(name+'.o');exe=tmp/name
            dsp.run([link[0],*flat,'-c',str(root/'tools'/(name+'.cpp')),'-o',str(obj)])
            cmd=link.copy()
            for i,a in enumerate(cmd):
                if a.endswith('/src/main.cpp.o'):cmd[i]=str(obj)
                elif a=='-o':cmd[i+1]=str(exe)
            dsp.run(cmd,cwd=b)
            if name in ('test_track_fx_storage','test_grain_persistence'):
                slots=tmp/(name+'_slots');slots.mkdir();log=dsp.run([str(exe),str(slots)],cwd=slots)
            elif name in ('test_track_fx_ui','test_lfo_routing_ui'):log=dsp.run([str(exe),str(out/'ui')])
            else:log=dsp.run([str(exe)])
            print(log.strip())
        for name,extra in [('test_comb_filter_fx',[]),('test_track_filter_reverb_fx',[]),('test_track_insert_fx',[str(root/'src/Tape_Buffer_FX.cpp')])]:
            exe=tmp/name;dsp.run([link[0],*flat,str(root/'tools'/(name+'.cpp')),*extra,'-o',str(exe)])
            print(dsp.run([str(exe)]).strip())
        demo=tmp/'comb_demo'
        dsp.run([link[0],*flat,str(root/'tools/render_comb_demo.cpp'),'-o',str(demo)])
        print(dsp.run([str(demo),str(out/'comb_audition.wav')]).strip())
        print('Track FX checks passed; UI previews:',out/'ui')
if __name__=='__main__':main()
