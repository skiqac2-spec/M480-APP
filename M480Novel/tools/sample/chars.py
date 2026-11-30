# 오리지널 샘플 캐릭터 그림 생성 (SVG -> PNG). 이 그림들은 엔진 시험용 견본입니다.
import os, subprocess, sys
OUT = sys.argv[1] if len(sys.argv) > 1 else "/tmp/sample"

SKIN = "#ffe3cf"; SKIN_SH = "#f4c7ad"; LINE = "#5a3a32"

def eyes(kind, iris, ex):
    L, R = 163, 237; y = 168
    s = []
    if ex == "웃음":
        for x in (L, R):
            s.append(f'<path d="M{x-20},{y+4} Q{x},{y-16} {x+20},{y+4}" fill="none" stroke="{LINE}" stroke-width="5" stroke-linecap="round"/>')
        return "".join(s)
    h = {"기본": 26, "화남": 18, "놀람": 30, "슬픔": 20}[ex]
    ir = {"기본": 14, "화남": 13, "놀람": 9, "슬픔": 13}[ex]
    for x in (L, R):
        s.append(f'<ellipse cx="{x}" cy="{y}" rx="17" ry="{h}" fill="#fff" stroke="{LINE}" stroke-width="3"/>')
        s.append(f'<ellipse cx="{x}" cy="{y+3}" rx="{ir}" ry="{min(h-3, ir+6)}" fill="{iris}"/>')
        s.append(f'<ellipse cx="{x}" cy="{y+6}" rx="{ir*0.5:.1f}" ry="{min(h-3, ir+6)*0.55:.1f}" fill="#1d1830" opacity="0.75"/>')
        s.append(f'<circle cx="{x-5}" cy="{y-6}" r="5" fill="#fff"/><circle cx="{x+6}" cy="{y+9}" r="2.5" fill="#fff" opacity="0.8"/>')
        # 윗눈썹 선(속눈썹)
        s.append(f'<path d="M{x-20},{y-h+6} Q{x},{y-h-6} {x+21},{y-h+4}" fill="none" stroke="{LINE}" stroke-width="6" stroke-linecap="round"/>')
        if ex == "슬픔":
            s.append(f'<rect x="{x-19}" y="{y-h-4}" width="38" height="{h*0.5:.0f}" fill="{SKIN}"/>')
            s.append(f'<path d="M{x-19},{y-h*0.4:.0f} L{x+19},{y-h*0.4:.0f}" stroke="{LINE}" stroke-width="4" stroke-linecap="round"/>')
    if ex == "슬픔":
        s.append(f'<path d="M{R+8},{y+24} q6,14 0,22 q-7,-8 0,-22z" fill="#8fd3ff" stroke="#4a9ad0" stroke-width="1.5"/>')
    return "".join(s)

def brows(ex, hair):
    L, R = 163, 237
    if ex == "화남":
        return (f'<path d="M{L-22},{130} L{L+18},{146}" stroke="{hair}" stroke-width="7" stroke-linecap="round"/>'
                f'<path d="M{R+22},{130} L{R-18},{146}" stroke="{hair}" stroke-width="7" stroke-linecap="round"/>')
    if ex == "슬픔":
        return (f'<path d="M{L-20},{140} L{L+16},{128}" stroke="{hair}" stroke-width="6" stroke-linecap="round"/>'
                f'<path d="M{R+20},{140} L{R-16},{128}" stroke="{hair}" stroke-width="6" stroke-linecap="round"/>')
    dy = -8 if ex == "놀람" else 0
    return (f'<path d="M{L-20},{136+dy} Q{L},{126+dy} {L+18},{134+dy}" fill="none" stroke="{hair}" stroke-width="6" stroke-linecap="round"/>'
            f'<path d="M{R+20},{136+dy} Q{R},{126+dy} {R-18},{134+dy}" fill="none" stroke="{hair}" stroke-width="6" stroke-linecap="round"/>')

def mouth(ex):
    if ex == "웃음":
        return '<path d="M178,206 Q200,236 222,206 Z" fill="#c4505a" stroke="#5a3a32" stroke-width="3"/><path d="M186,214 Q200,226 214,214" fill="#ff9aa2"/>'
    if ex == "화남":
        return '<path d="M184,216 Q200,204 216,216" fill="none" stroke="#5a3a32" stroke-width="4" stroke-linecap="round"/>'
    if ex == "놀람":
        return '<ellipse cx="200" cy="214" rx="10" ry="13" fill="#c4505a" stroke="#5a3a32" stroke-width="3"/>'
    if ex == "슬픔":
        return '<path d="M188,216 Q200,208 212,216" fill="none" stroke="#5a3a32" stroke-width="4" stroke-linecap="round"/>'
    return '<path d="M186,208 Q200,218 214,208" fill="none" stroke="#5a3a32" stroke-width="4" stroke-linecap="round"/>'

def face(ex, hair, iris):
    blush = '<ellipse cx="148" cy="198" rx="16" ry="8" fill="#ff8f9b" opacity="0.45"/><ellipse cx="252" cy="198" rx="16" ry="8" fill="#ff8f9b" opacity="0.45"/>'
    anger = '<path d="M262,104 l10,6 m-4,-12 l-2,14 m-8,-2 l14,-4" stroke="#e0303a" stroke-width="4" stroke-linecap="round"/>' if ex == "화남" else ""
    return (f'<ellipse cx="122" cy="176" rx="12" ry="18" fill="{SKIN}" stroke="{LINE}" stroke-width="2"/>'
            f'<ellipse cx="278" cy="176" rx="12" ry="18" fill="{SKIN}" stroke="{LINE}" stroke-width="2"/>'
            f'<path d="M120,140 Q120,250 200,252 Q280,250 280,140 Q280,70 200,70 Q120,70 120,140Z" fill="{SKIN}" stroke="{LINE}" stroke-width="3"/>'
            + blush + brows(ex, hair) + eyes(None, iris, ex) + mouth(ex) + anger)

def body_lumi(tf):
    if not tf:
        cape, main, trim = "#2aa198", "#f4f1e6", "#e0a030"
    else:
        cape, main, trim = "#bfe8ff", "#ffffff", "#f5c542"
    s = []
    s.append(f'<path d="M120,262 Q90,420 70,600 L330,600 Q310,420 280,262 Z" fill="{cape}" stroke="{LINE}" stroke-width="3"/>')  # 망토
    s.append(f'<rect x="186" y="238" width="28" height="30" fill="{SKIN_SH}"/>')
    s.append(f'<path d="M140,270 Q200,250 260,270 L272,390 Q200,404 128,390Z" fill="{main}" stroke="{LINE}" stroke-width="3"/>')
    s.append(f'<path d="M128,388 Q200,404 272,388 L306,520 Q200,546 94,520Z" fill="{main if tf else "#3b6db5"}" stroke="{LINE}" stroke-width="3"/>')
    s.append(f'<path d="M98,508 Q200,534 302,508" fill="none" stroke="{trim}" stroke-width="6"/>')
    s.append(f'<path d="M134,392 Q200,408 266,392" fill="none" stroke="{trim}" stroke-width="8"/>')
    s.append(f'<polygon points="200,286 207,302 224,302 210,312 216,328 200,318 184,328 190,312 176,302 193,302" fill="{trim}" stroke="{LINE}" stroke-width="2"/>')
    # 팔
    s.append(f'<path d="M142,276 Q112,330 118,400 L138,402 Q140,340 160,296Z" fill="{main}" stroke="{LINE}" stroke-width="3"/>')
    s.append(f'<path d="M258,276 Q288,330 282,400 L262,402 Q260,340 240,296Z" fill="{main}" stroke="{LINE}" stroke-width="3"/>')
    s.append(f'<circle cx="128" cy="408" r="13" fill="{SKIN}" stroke="{LINE}" stroke-width="3"/><circle cx="272" cy="408" r="13" fill="{SKIN}" stroke="{LINE}" stroke-width="3"/>')
    # 다리
    s.append(f'<rect x="160" y="528" width="30" height="80" fill="{SKIN}" stroke="{LINE}" stroke-width="3"/><rect x="210" y="528" width="30" height="80" fill="{SKIN}" stroke="{LINE}" stroke-width="3"/>')
    s.append(f'<path d="M154,580 h40 v40 h-46 q-2,-20 6,-40z" fill="{"#8a5a3c" if not tf else "#f5c542"}" stroke="{LINE}" stroke-width="3"/><path d="M206,580 h40 q8,20 6,40 h-46z" fill="{"#8a5a3c" if not tf else "#f5c542"}" stroke="{LINE}" stroke-width="3"/>')
    if tf:  # 별 지팡이 대신 빛 날개
        s.insert(0, '<path d="M150,300 Q20,220 40,120 Q90,220 170,280Z" fill="#e8f7ff" stroke="#8ccfff" stroke-width="3" opacity="0.9"/>'
                    '<path d="M250,300 Q380,220 360,120 Q310,220 230,280Z" fill="#e8f7ff" stroke="#8ccfff" stroke-width="3" opacity="0.9"/>')
    return "".join(s)

def body_sena():
    s = []
    s.append(f'<rect x="186" y="238" width="28" height="30" fill="{SKIN_SH}"/>')
    s.append('<path d="M136,272 Q200,252 264,272 L276,392 Q200,406 124,392Z" fill="#2b2d42" stroke="#5a3a32" stroke-width="3"/>')
    s.append('<path d="M146,278 Q200,262 254,278 L258,360 Q200,374 142,360Z" fill="#b8c0cc" stroke="#4a4f5a" stroke-width="3"/>')
    s.append('<path d="M162,300 Q200,290 238,300" fill="none" stroke="#eef2f6" stroke-width="5"/>')
    s.append('<path d="M124,390 Q200,406 276,390 L300,540 Q200,560 100,540Z" fill="#a8323e" stroke="#5a3a32" stroke-width="3"/>')
    s.append('<path d="M150,398 L140,548 M200,404 L200,556 M250,398 L260,548" stroke="#7d2230" stroke-width="3"/>')
    s.append('<rect x="124" y="384" width="152" height="14" rx="4" fill="#5b3a29" stroke="#3a2418" stroke-width="2"/><rect x="190" y="382" width="20" height="18" fill="#d8b04a"/>')
    s.append('<ellipse cx="128" cy="282" rx="26" ry="18" fill="#b8c0cc" stroke="#4a4f5a" stroke-width="3"/><ellipse cx="272" cy="282" rx="26" ry="18" fill="#b8c0cc" stroke="#4a4f5a" stroke-width="3"/>')
    s.append('<path d="M112,290 Q100,350 110,410 L130,410 Q128,350 140,300Z" fill="#2b2d42" stroke="#5a3a32" stroke-width="3"/>')
    s.append('<path d="M288,290 Q300,350 290,410 L270,410 Q272,350 260,300Z" fill="#2b2d42" stroke="#5a3a32" stroke-width="3"/>')
    s.append(f'<circle cx="120" cy="416" r="13" fill="{SKIN}" stroke="#5a3a32" stroke-width="3"/><circle cx="280" cy="416" r="13" fill="{SKIN}" stroke="#5a3a32" stroke-width="3"/>')
    # 칼
    s.append('<rect x="292" y="300" width="10" height="250" rx="3" fill="#dfe6ee" stroke="#4a4f5a" stroke-width="2" transform="rotate(12 297 420)"/>')
    s.append('<rect x="272" y="400" width="50" height="10" rx="3" fill="#d8b04a" stroke="#6a5020" stroke-width="2" transform="rotate(12 297 405)"/>')
    s.append('<rect x="160" y="548" width="30" height="62" fill="#2b2d42" stroke="#5a3a32" stroke-width="3"/><rect x="210" y="548" width="30" height="62" fill="#2b2d42" stroke="#5a3a32" stroke-width="3"/>')
    s.append('<path d="M154,584 h40 v36 h-46z" fill="#4a4f5a"/><path d="M206,584 h40 l6,36 h-46z" fill="#4a4f5a"/>')
    return "".join(s)

def body_toto():
    s = []
    s.append(f'<rect x="186" y="238" width="28" height="30" fill="{SKIN_SH}"/>')
    s.append('<path d="M132,272 Q200,252 268,272 L284,600 L116,600Z" fill="#e9dcc0" stroke="#5a3a32" stroke-width="3"/>')
    s.append('<path d="M150,300 L250,300 L262,600 L138,600Z" fill="#9a6a44" stroke="#5a3a32" stroke-width="3"/>')
    s.append('<rect x="168" y="420" width="64" height="44" rx="6" fill="#7d5434" stroke="#5a3a32" stroke-width="2"/>')
    s.append('<path d="M132,278 Q100,340 112,420 L134,420 Q130,350 154,300Z" fill="#e9dcc0" stroke="#5a3a32" stroke-width="3"/>')
    s.append('<path d="M268,278 Q300,340 288,420 L266,420 Q270,350 246,300Z" fill="#e9dcc0" stroke="#5a3a32" stroke-width="3"/>')
    s.append(f'<circle cx="122" cy="426" r="13" fill="{SKIN}" stroke="#5a3a32" stroke-width="3"/><circle cx="278" cy="426" r="13" fill="{SKIN}" stroke="#5a3a32" stroke-width="3"/>')
    return "".join(s)

def hair_lumi(back, tf):
    c = "#f07a3a" if not tf else "#f2f6ff"
    sh = "#c85a24" if not tf else "#b8d4ff"
    if back:
        if tf:
            return f'<path d="M110,140 Q90,330 120,520 Q200,560 280,520 Q310,330 290,140 Q290,50 200,48 Q110,50 110,140Z" fill="{c}" stroke="{sh}" stroke-width="3"/>'
        return f'<path d="M104,150 Q96,250 128,262 L272,262 Q304,250 296,150 Q296,50 200,46 Q104,50 104,150Z" fill="{c}" stroke="{sh}" stroke-width="3"/>'
    s = (f'<path d="M114,150 Q112,64 200,58 Q288,64 286,150 Q268,110 250,122 Q240,92 214,116 Q200,90 180,118 Q160,96 148,124 Q130,108 114,150Z" fill="{c}" stroke="{sh}" stroke-width="3"/>'
         f'<path d="M150,70 Q190,58 230,66" fill="none" stroke="#fff" stroke-width="5" opacity="0.5"/>')
    star = "#ffd84a" if not tf else "#ffe680"
    s += f'<polygon points="262,84 268,98 284,98 271,107 276,122 262,113 248,122 253,107 240,98 256,98" fill="{star}" stroke="#a07010" stroke-width="2"/>'
    if tf:
        s += '<path d="M150,60 L165,30 L182,56 L200,22 L218,56 L235,30 L250,60Z" fill="#ffe680" stroke="#a07010" stroke-width="2"/>'
    return s

def hair_sena(back):
    c, sh = "#26315e", "#141a38"
    if back:
        return (f'<path d="M106,150 Q100,250 126,268 L274,268 Q300,250 294,150 Q294,50 200,46 Q106,50 106,150Z" fill="{c}" stroke="{sh}" stroke-width="3"/>'
                f'<path d="M270,80 Q350,120 330,300 Q320,420 290,470 Q300,330 280,200Z" fill="{c}" stroke="{sh}" stroke-width="3"/>')
    return (f'<path d="M114,154 Q110,62 200,56 Q290,62 286,154 Q276,96 236,96 Q232,120 206,128 Q214,104 196,94 Q170,120 140,118 Q124,128 114,154Z" fill="{c}" stroke="{sh}" stroke-width="3"/>'
            f'<path d="M150,72 Q190,60 230,68" fill="none" stroke="#6070b0" stroke-width="5" opacity="0.6"/>'
            '<rect x="262" y="76" width="22" height="12" rx="4" fill="#a8323e" transform="rotate(30 273 82)"/>')

def hair_toto(back):
    c, sh = "#4f9a52", "#2e6a33"
    if back:
        return f'<path d="M108,150 Q100,240 130,250 L270,250 Q300,240 292,150 Q292,56 200,52 Q108,56 108,150Z" fill="{c}" stroke="{sh}" stroke-width="3"/>'
    return (f'<path d="M116,150 Q114,80 200,74 Q286,80 284,150 Q262,112 236,118 Q222,100 200,116 Q178,100 160,120 Q136,112 116,150Z" fill="{c}" stroke="{sh}" stroke-width="3"/>'
            '<ellipse cx="200" cy="70" rx="100" ry="26" fill="#7a4a8a" stroke="#4a2a5a" stroke-width="3"/><circle cx="200" cy="44" r="10" fill="#7a4a8a" stroke="#4a2a5a" stroke-width="3"/>'
            '<circle cx="163" cy="170" r="26" fill="none" stroke="#5a3a32" stroke-width="4"/><circle cx="237" cy="170" r="26" fill="none" stroke="#5a3a32" stroke-width="4"/><path d="M189,168 h22" stroke="#5a3a32" stroke-width="4"/>')

CHARS = {
    "루미": dict(iris="#e0a020", hair="#c85a24", ex=["기본", "웃음", "화남", "놀람", "슬픔"], body=lambda: body_lumi(False), hb=lambda: hair_lumi(True, False), hf=lambda: hair_lumi(False, False)),
    "루미_변신": dict(iris="#40b8ff", hair="#9ab8e8", ex=["기본", "웃음", "화남"], body=lambda: body_lumi(True), hb=lambda: hair_lumi(True, True), hf=lambda: hair_lumi(False, True)),
    "세나": dict(iris="#c0303a", hair="#141a38", ex=["기본", "웃음", "화남", "놀람", "슬픔"], body=body_sena, hb=lambda: hair_sena(True), hf=lambda: hair_sena(False)),
    "토토": dict(iris="#3a8a50", hair="#2e6a33", ex=["기본", "웃음", "놀람"], body=body_toto, hb=lambda: hair_toto(True), hf=lambda: hair_toto(False)),
}

def svg(c, ex, view="0 0 400 640", w=400, h=640):
    return (f'<svg xmlns="http://www.w3.org/2000/svg" width="{w}" height="{h}" viewBox="{view}">'
            + c["hb"]() + c["body"]() + face(ex, c["hair"], c["iris"]) + c["hf"]() + '</svg>')

def render(s, path):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    p = subprocess.run(["rsvg-convert", "-o", path], input=s.encode(), check=True)

for name, c in CHARS.items():
    d = os.path.join(OUT, "chara", name)
    for ex in c["ex"]:
        render(svg(c, ex), os.path.join(d, ex + ".png"))
    render(svg(c, "기본", "100 40 200 200", 96, 96), os.path.join(d, "얼굴.png"))
print("chars ok")
