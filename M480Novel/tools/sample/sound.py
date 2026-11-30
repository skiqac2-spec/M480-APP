# 오리지널 샘플 배경음·효과음 (간단한 8비트풍 합성), 22050Hz 모노 16비트 WAV
import os, sys, math, random, struct, wave
OUT = sys.argv[1] if len(sys.argv) > 1 else "/tmp/sample"
SR = 22050
def save(path, data):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    m = max(1e-9, max(abs(x) for x in data))
    g = 0.85 / m if m > 0.85 else 1.0
    with wave.open(path, "wb") as w:
        w.setnchannels(1); w.setsampwidth(2); w.setframerate(SR)
        w.writeframes(b"".join(struct.pack("<h", int(max(-1, min(1, x * g)) * 32000)) for x in data))
NOTE = {n: i for i, n in enumerate("C C# D D# E F F# G G# A A# B".split())}
def freq(n):
    if n in (".", "-"): return 0
    o = int(n[-1]); k = NOTE[n[:-1]]
    return 440 * 2 ** ((k + 12 * (o + 1) - 69) / 12)
def osc(kind, f, t, duty=0.5):
    if f == 0: return 0
    p = (f * t) % 1
    if kind == "sq": return 1 if p < duty else -1
    if kind == "tri": return 4 * abs(p - 0.5) - 1
    return math.sin(2 * math.pi * p)
def track(bpm, voices, steps_per_beat=2):
    step = 60 / bpm / steps_per_beat
    n = max(len(v[1]) for v in voices)
    total = int(n * step * SR)
    out = [0.0] * total
    rnd = random.Random(1)
    for kind, seq, vol, duty in voices:
        for i, nt in enumerate(seq):
            if nt in (".", "-"): continue
            st = int(i * step * SR)
            ln = 1
            while i + ln < len(seq) and seq[i + ln] == "-": ln += 1
            dur = int(ln * step * SR * 0.92)
            if kind == "noise":
                dur = int(step * SR * (0.5 if nt == "h" else 0.9))
                for j in range(dur):
                    if st + j < total: out[st + j] += (rnd.random() * 2 - 1) * vol * (1 - j / dur) ** (3 if nt == "h" else 1.5)
                continue
            if kind == "kick":
                for j in range(int(SR * 0.12)):
                    if st + j < total: out[st + j] += math.sin(2 * math.pi * (60 + 120 * (1 - j / (SR * 0.12))) * j / SR) * vol * (1 - j / (SR * 0.12))
                continue
            f = freq(nt)
            for j in range(dur):
                if st + j >= total: break
                env = min(1, j / 200) * (1 - 0.35 * j / dur)
                out[st + j] += osc(kind, f, j / SR, duty) * vol * env
    return out
S = lambda s: s.split()
B = os.path.join(OUT, "bgm"); E = os.path.join(OUT, "se")
# 타이틀: 잔잔한 별빛
mel = S("E5 - G5 - B5 - A5 G5 E5 - - - D5 - E5 - G5 - - - A5 - B5 - D6 - B5 A5 G5 - - - - - - -")
bas = S("C3 - - - G3 - - - A2 - - - E3 - - - F2 - - - C3 - - - G2 - - - G2 - - -")
arp = S("C4 E4 G4 E4 G3 B3 D4 B3 A3 C4 E4 C4 E3 G3 B3 G3 F3 A3 C4 A3 C4 E4 G4 E4 G3 B3 D4 B3 G3 B3 D4 B3")
save(os.path.join(B, "title.wav"), track(84, [("sq", mel, .22, .25), ("tri", bas, .35, .5), ("sine", arp, .12, .5)]) * 2)
# 마을: 밝은 걸음
mel = S("C5 D5 E5 G5 E5 D5 C5 . D5 E5 F5 A5 G5 - - . E5 F5 G5 C6 B5 A5 G5 . F5 E5 D5 E5 C5 - - .")
bas = S("C3 . G3 . C3 . G3 . F3 . C4 . G3 . D3 . A2 . E3 . F3 . C3 . G2 . D3 . C3 . G2 .")
dr = S("k . h . s . h . k . h . s . h h k . h . s . h . k . h . s . h h")
dr_k = [x if x == "k" else "." for x in dr]; dr_n = [x if x in "hs" else "." for x in dr]
save(os.path.join(B, "town.wav"), track(120, [("sq", mel, .2, .5), ("tri", bas, .35, .5), ("kick", ["C3" if x == "k" else "." for x in dr], .5, .5), ("noise", dr_n, .1, .5)]) * 2)
# 필드/던전: 긴장감 있는 단조
mel = S("A4 - C5 - E5 - D5 C5 B4 - - - G4 - B4 - D5 - C5 B4 A4 - - - F4 - A4 - C5 - B4 A4 G#4 - - - - - - -")
bas = S("A2 A2 E3 A2 A2 A2 E3 A2 G2 G2 D3 G2 G2 G2 D3 G2 F2 F2 C3 F2 F2 F2 C3 F2 E2 E2 B2 E2 E2 E2 G#2 E2")
save(os.path.join(B, "field.wav"), track(110, [("sq", mel, .18, .25), ("tri", bas, .35, .5), ("noise", S("h . h . h . h . " * 4), .06, .5)]) * 2)
# 전투: 빠른 박자
mel = S("E5 E5 . E5 . C5 E5 . G5 - - . G4 - - . C5 . . G4 . . E4 . . A4 . B4 . A#4 A4 . G4 E5 G5 A5 . F5 G5 . E5 . C5 D5 B4 . . .")
bas = S("C3 C4 C3 C4 C3 C4 C3 C4 G2 G3 G2 G3 G2 G3 G2 G3 A2 A3 A2 A3 A2 A3 A2 A3 F2 F3 F2 F3 G2 G3 G2 G3 C3 C4 C3 C4 C3 C4 C3 C4 G2 G3 G2 G3 G2 G3 G2 G3")
drm = S("k h s h k k s h " * 6)
save(os.path.join(B, "battle.wav"), track(150, [("sq", mel, .2, .5), ("sq", bas, .12, .125), ("kick", ["C3" if x == "k" else "." for x in drm], .5, .5), ("noise", [x if x in "hs" else "." for x in drm], .12, .5)], 4) * 3)
# 보스
mel = S("D5 - - A4 - - D5 - F5 - E5 - D5 - C5 - A#4 - - F4 - - A#4 - D5 - C5 - A#4 - A4 - G4 - - D4 - - G4 - A#4 - A4 - G4 - F4 - E4 - - - A4 - - - C#5 - - - E5 - - -")
bas = S("D2 D3 D2 D3 D2 D3 D2 D3 " * 2 + "A#1 A#2 A#1 A#2 A#1 A#2 A#1 A#2 " * 2 + "G1 G2 G1 G2 G1 G2 G1 G2 " * 2 + "A1 A2 A1 A2 A1 A2 A1 A2 " * 2)
drm = S("k . s k k . s . " * 8)
save(os.path.join(B, "boss.wav"), track(160, [("sq", mel, .2, .25), ("sq", bas, .14, .5), ("kick", ["C3" if x == "k" else "." for x in drm], .6, .5), ("noise", [x if x in "hs" else "." for x in drm], .14, .5)], 4))
# 승리 (짧게 반복)
mel = S("C5 C5 C5 C5 - - G#4 - A#4 - C5 - A#4 C5 - - - - - - . . . .")
save(os.path.join(B, "win.wav"), track(150, [("sq", mel, .25, .5), ("tri", S("C3 - - - - - G#2 - A#2 - C3 - - - - - - - - - . . . ."), .35, .5)], 4))
# 효과음
def se(path, fn, dur):
    save(os.path.join(E, path), [fn(i / SR, i / (dur * SR)) for i in range(int(dur * SR))])
rnd = random.Random(5)
se("ok.wav", lambda t, p: osc("sq", 880 if t < 0.05 else 1320, t, .5) * (1 - p) * .5, 0.12)
se("cursor.wav", lambda t, p: osc("sq", 1200, t, .25) * (1 - p) * .35, 0.04)
se("cancel.wav", lambda t, p: osc("sq", 600 - 300 * p, t, .5) * (1 - p) * .4, 0.1)
se("hit.wav", lambda t, p: (rnd.random() * 2 - 1) * (1 - p) ** 2 * .8 + osc("sq", 200 - 120 * p, t) * (1 - p) * .3, 0.16)
se("damage.wav", lambda t, p: (rnd.random() * 2 - 1) * (1 - p) * .6 * (1 if int(t * 40) % 2 else .3), 0.25)
se("heal.wav", lambda t, p: osc("sine", 600 + 900 * p, t) * (1 - p) * .5 + osc("sine", 1200 + 1200 * p, t) * (1 - p) * .2, 0.45)
se("magic.wav", lambda t, p: osc("sq", 300 + 1200 * abs(math.sin(p * 20)), t, .5) * (1 - p) * .4, 0.4)
se("걸음.wav", lambda t, p: (rnd.random() * 2 - 1) * (1 - p) ** 4 * .4, 0.08)
se("transform.wav", lambda t, p: (osc("sine", 400 * 2 ** (p * 3), t) * .5 + osc("sq", 800 * 2 ** (p * 3), t, .25) * .2) * min(1, (1 - p) * 4), 0.9)
print("sound ok")
