#!/usr/bin/env python3
"""Compare String gain and Perc character with the source saved before this pass."""
import argparse,array,json,math,re,shlex,shutil,tempfile
from pathlib import Path
import run_perc_dsp_test as dsp

def metrics(text):
    result={}
    for name,h,peak,rms,rough in re.findall(r'^CHAR (\w+) hash=(\d+) peak=([\d.e+-]+) rms=([\d.e+-]+) roughness=([\d.e+-]+)',text,re.M):
        result[name]={'hash':h,'peak':float(peak),'rms':float(rms),'roughness':float(rough)}
    if not result:raise RuntimeError('No character metrics')
    return result

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--baseline',type=Path,default=dsp.ROOT/'build/audio-character-start/Audio_Engine.cpp')
    args=parser.parse_args();baseline=args.baseline.resolve()
    if not baseline.is_file():raise FileNotFoundError(baseline)
    build=dsp.ROOT/'build';out=build/'audio-character';out.mkdir(exist_ok=True)
    print(dsp.run(['cmake','--build',str(build),'--parallel','3']))
    flags=dsp.cmake_flags(build/'CMakeFiles/seq1.dir/flags.make')
    link=shlex.split((build/'CMakeFiles/seq1.dir/link.txt').read_text())
    dsp.TEST_SOURCE=dsp.ROOT/'tools/test_audio_character.cpp'
    with tempfile.TemporaryDirectory(prefix='soundboy-character-') as td:
        temp=Path(td);staged=temp/'baseline/src';staged.mkdir(parents=True)
        shutil.copy2(baseline,staged/'Audio_Engine.cpp');(temp/'baseline/miniaudio.h').symlink_to(dsp.ROOT/'miniaudio.h')
        all_metrics={}
        for label,source in [('before',staged/'Audio_Engine.cpp'),('after',dsp.ROOT/'src/Audio_Engine.cpp')]:
            binary=temp/label
            dsp.compile_and_link(source,binary,temp,flags,link,build)
            output=dsp.run([str(binary),str(out/label)])
            print(label+'\n'+output);(out/(label+'.log')).write_text(output)
            all_metrics[label]=metrics(output)
    before,after=all_metrics['before'],all_metrics['after']
    for name in ('FM','DUAL','CLEAN_KICK','CLEAN_FB45'):
        if before[name]['hash']!=after[name]['hash']:raise RuntimeError(name+' changed outside the intended experimental range')
    gains=[]
    for name in ('STRING_0','STRING_1','STRING_2'):
        a=array.array('f');a.frombytes((out/'before'/(name+'.f32')).read_bytes())
        b=array.array('f');b.frombytes((out/'after'/(name+'.f32')).read_bytes())
        error=max(abs(y-x*10**(3/20)) for x,y in zip(a,b))
        gain=20*math.log10(after[name]['rms']/before[name]['rms']);gains.append(gain)
        if abs(gain-3)>0.001 or error>0.00001:raise RuntimeError('String gain/dynamics mismatch: '+name)
    for name in ('RUST_CLANG','BROKEN_BELL','WIRE_SNAP','BASS_FRACTURE'):
        if before[name]['hash']==after[name]['hash']:raise RuntimeError('No experimental-range change: '+name)
        if after[name]['roughness'] < before[name]['roughness']*1.2:
            raise RuntimeError('Expected extra upper-frequency energy is missing: '+name)
    (out/'metrics.json').write_text(json.dumps(all_metrics,indent=2))
    print('PASS: FM/Dual and clean Perc unchanged; String +3 dB with waveform preserved; four high-FB voices changed.')
    print('String measured gains:',', '.join(f'{g:.4f} dB' for g in gains))
    print('A/B WAVs:',out)
if __name__=='__main__':main()
