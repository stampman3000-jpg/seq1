#!/usr/bin/env python3
"""Audition helpers for the offline voice A/B renders; stdlib only."""
from pathlib import Path
import array,math,wave
ROOT=Path(__file__).resolve().parents[1]/'build/audio-character'
RATE=48000
NAMES=('RUST_CLANG','BROKEN_BELL','WIRE_SNAP','BASS_FRACTURE')
def read(path):
    with wave.open(str(path),'rb') as f:
        assert f.getframerate()==RATE and f.getnchannels()==1 and f.getsampwidth()==2
        data=array.array('h',f.readframes(f.getnframes()))
    return [x/32768 for x in data]
def write(path,parts):
    with wave.open(str(path),'wb') as f:
        f.setnchannels(1);f.setsampwidth(2);f.setframerate(RATE)
        for part in parts:
            assert max((abs(x) for x in part),default=0)<=1
            f.writeframes(array.array('h',(round(max(-32767,min(32767,x*32767))) for x in part)).tobytes())
def silence(seconds):return [0.0]*round(RATE*seconds)
def rms(data):return math.sqrt(sum(x*x for x in data)/len(data))
def main():
    parts=[silence(.2)];afterparts=[silence(.2)]
    for name in NAMES:
        before=read(ROOT/'before'/(name+'.wav'));after=read(ROOT/'after'/(name+'.wav'))
        rb,ra=rms(before),rms(after);pb=max(map(abs,before));pa=max(map(abs,after))
        target=min(.075,.65*rb/max(pb,1e-12),.65*ra/max(pa,1e-12))
        before=[x*target/max(rb,1e-12) for x in before];after=[x*target/max(ra,1e-12) for x in after]
        parts += [before,silence(.15),after,silence(.45)]
        afterparts += [after,silence(.25)]
    write(ROOT/'perc-level-matched-ab.wav',parts)
    write(ROOT/'perc-new-textures.wav',afterparts)
    stringparts=[silence(.2)]
    for i in range(3):stringparts += [read(ROOT/'before'/f'STRING_{i}.wav'),silence(.15),read(ROOT/'after'/f'STRING_{i}.wav'),silence(.45)]
    write(ROOT/'string-gain-ab.wav',stringparts)
    (ROOT/'AUDITION.md').write_text('Perc A/B: rust clang, broken bell, wire snap, bass fracture. Each pair plays old then new, with matched full-render RMS and unclipped peaks.\nPerc new textures: the four new sounds alone in that order.\nString A/B: three patches, old then new. Common preview headroom preserves the +3 dB change.\nAll are offline voice renders, excluding tape/master FX.\n')
    print('Wrote level-matched Perc A/B, new textures, and String gain A/B.')
if __name__=='__main__':main()
