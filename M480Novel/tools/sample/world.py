# 오리지널 샘플 몬스터·배경 그림
import os, subprocess, sys, random
OUT = sys.argv[1] if len(sys.argv) > 1 else "/tmp/sample"
def render(s, path, w, h):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    s = f'<svg xmlns="http://www.w3.org/2000/svg" width="{w}" height="{h}" viewBox="0 0 {w} {h}">' + s + '</svg>'
    subprocess.run(["rsvg-convert", "-o", path], input=s.encode(), check=True)
def jpg(path):   # 배경은 JPG 로 (용량 작게)
    from PIL import Image
    im = Image.open(path).convert("RGB"); os.remove(path); im.save(path[:-4] + ".jpg", quality=85)
E = os.path.join(OUT, "enemy"); B = os.path.join(OUT, "bg")
D = '<defs><radialGradient id="g1" cx="40%" cy="35%"><stop offset="0" stop-color="#bff"/><stop offset="1" stop-color="#29a"/></radialGradient></defs>'
eye = lambda x, y, r, c="#222": f'<ellipse cx="{x}" cy="{y}" rx="{r}" ry="{r*1.3}" fill="#fff" stroke="#222" stroke-width="3"/><circle cx="{x}" cy="{y+2}" r="{r*0.55}" fill="{c}"/><circle cx="{x-r*0.3}" cy="{y-r*0.4}" r="{r*0.25}" fill="#fff"/>'
render(D + '<ellipse cx="150" cy="268" rx="120" ry="16" fill="#000" opacity="0.25"/>'
       '<path d="M30,260 Q20,150 150,60 Q280,150 270,260 Z" fill="url(#g1)" stroke="#1a6a7a" stroke-width="5" opacity="0.92"/>'
       '<ellipse cx="110" cy="110" rx="26" ry="16" fill="#fff" opacity="0.6"/>' + eye(115, 170, 20) + eye(185, 170, 20)
       + '<path d="M125,215 Q150,235 175,215" fill="none" stroke="#1a4a5a" stroke-width="5" stroke-linecap="round"/>', os.path.join(E, "젤리.png"), 300, 290)
render('<path d="M150,140 Q90,40 10,70 Q40,110 30,160 Q70,130 90,170 Q110,140 150,170Z" fill="#5b3a8a" stroke="#2a1a4a" stroke-width="4"/>'
       '<path d="M150,140 Q210,40 290,70 Q260,110 270,160 Q230,130 210,170 Q190,140 150,170Z" fill="#5b3a8a" stroke="#2a1a4a" stroke-width="4"/>'
       '<ellipse cx="150" cy="160" rx="48" ry="44" fill="#7a52b0" stroke="#2a1a4a" stroke-width="4"/>'
       '<path d="M115,125 L105,85 L132,118Z M185,125 L195,85 L168,118Z" fill="#7a52b0" stroke="#2a1a4a" stroke-width="4"/>'
       + eye(132, 152, 12, "#d02020") + eye(168, 152, 12, "#d02020") +
       '<path d="M130,185 L138,198 L146,186 M154,186 L162,198 L170,185" fill="#fff" stroke="#2a1a4a" stroke-width="2"/>', os.path.join(E, "박쥐.png"), 300, 230)
render('<ellipse cx="150" cy="282" rx="80" ry="12" fill="#000" opacity="0.25"/>'
       '<path d="M100,170 Q90,280 110,280 L190,280 Q210,280 200,170Z" fill="#f3e4c8" stroke="#6a4a2a" stroke-width="4"/>'
       '<path d="M20,175 Q30,40 150,30 Q270,40 280,175 Q150,200 20,175Z" fill="#d83a3a" stroke="#6a1a1a" stroke-width="5"/>'
       '<circle cx="90" cy="100" r="18" fill="#fff"/><circle cx="170" cy="70" r="14" fill="#fff"/><circle cx="220" cy="125" r="20" fill="#fff"/><circle cx="135" cy="140" r="11" fill="#fff"/>'
       '<path d="M118,206 L140,218 M182,206 L160,218" stroke="#3a2a1a" stroke-width="5" stroke-linecap="round"/>'
       '<circle cx="132" cy="228" r="7" fill="#3a2a1a"/><circle cx="168" cy="228" r="7" fill="#3a2a1a"/>'
       '<path d="M135,255 Q150,245 165,255" fill="none" stroke="#3a2a1a" stroke-width="4"/>', os.path.join(E, "버섯.png"), 300, 300)
render('<defs><radialGradient id="aura"><stop offset="0" stop-color="#8a2be2" stop-opacity="0.6"/><stop offset="1" stop-color="#8a2be2" stop-opacity="0"/></radialGradient></defs>'
       '<ellipse cx="200" cy="200" rx="200" ry="170" fill="url(#aura)"/>'
       '<path d="M60,330 L80,220 Q70,150 130,120 L150,60 L180,110 L220,110 L250,60 L270,120 Q330,150 320,220 L340,330 L290,330 L280,260 Q200,300 120,260 L110,330Z" fill="#1c1630" stroke="#6a4aa0" stroke-width="5"/>'
       '<path d="M130,170 L175,190 L140,200Z" fill="#ff3030"/><path d="M270,170 L225,190 L260,200Z" fill="#ff3030"/>'
       '<path d="M150,235 L165,260 L180,238 L200,265 L220,238 L235,260 L250,235 Q200,250 150,235Z" fill="#fff" stroke="#6a4aa0" stroke-width="2"/>'
       '<path d="M90,140 Q40,120 30,60 Q70,100 110,110Z M310,140 Q360,120 370,60 Q330,100 290,110Z" fill="#2c2448" stroke="#6a4aa0" stroke-width="4"/>', os.path.join(E, "그림자늑대.png"), 400, 340)

R = random.Random(3)
stars = "".join(f'<circle cx="{R.randint(0,480)}" cy="{R.randint(0,300)}" r="{R.choice([1,1,1.5,2])}" fill="#fff" opacity="{R.random()*0.6+0.4:.2f}"/>' for _ in range(140))
render('<defs><linearGradient id="sky" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#0b1030"/><stop offset="1" stop-color="#3a2a6a"/></linearGradient>'
       '<radialGradient id="glow"><stop offset="0" stop-color="#fff6c0"/><stop offset="0.4" stop-color="#ffd040" stop-opacity="0.7"/><stop offset="1" stop-color="#ffd040" stop-opacity="0"/></radialGradient></defs>'
       '<rect width="480" height="480" fill="url(#sky)"/>' + stars +
       '<circle cx="240" cy="250" r="150" fill="url(#glow)"/><polygon points="240,170 262,230 326,232 276,270 294,332 240,296 186,332 204,270 154,232 218,230" fill="#fff3a0" stroke="#f0b020" stroke-width="4"/>'
       '<path d="M0,400 Q120,340 240,380 Q360,420 480,360 L480,480 L0,480Z" fill="#141a3a"/><path d="M0,440 Q160,400 320,430 Q420,450 480,420 L480,480 L0,480Z" fill="#0a0e24"/>', os.path.join(B, "title.png"), 480, 480); jpg(os.path.join(B, "title.png"))
def house(x, y, w, h, c, r):
    return (f'<rect x="{x}" y="{y}" width="{w}" height="{h}" fill="{c}" stroke="#4a3020" stroke-width="3"/>'
            f'<polygon points="{x-12},{y} {x+w/2},{y-h*0.7} {x+w+12},{y}" fill="{r}" stroke="#4a2018" stroke-width="3"/>'
            f'<rect x="{x+w*0.38}" y="{y+h*0.45}" width="{w*0.24}" height="{h*0.55}" fill="#6a4026"/>'
            f'<rect x="{x+w*0.1}" y="{y+h*0.2}" width="{w*0.2}" height="{w*0.2}" fill="#ffe9a0" stroke="#4a3020" stroke-width="2"/><rect x="{x+w*0.7}" y="{y+h*0.2}" width="{w*0.2}" height="{w*0.2}" fill="#ffe9a0" stroke="#4a3020" stroke-width="2"/>')
render('<defs><linearGradient id="s" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#7ec8ff"/><stop offset="1" stop-color="#d8f0ff"/></linearGradient></defs>'
       '<rect width="480" height="480" fill="url(#s)"/><ellipse cx="90" cy="90" rx="60" ry="22" fill="#fff" opacity="0.9"/><ellipse cx="360" cy="60" rx="80" ry="24" fill="#fff" opacity="0.9"/>'
       '<path d="M0,260 Q240,200 480,260 L480,480 L0,480Z" fill="#8fd07a"/>'
       + house(30, 220, 110, 100, "#f1dcb0", "#c0503a") + house(320, 210, 120, 110, "#e8d2a8", "#3a6ac0") + house(180, 250, 90, 80, "#f5e6c6", "#5a9a4a") +
       '<path d="M190,480 Q230,380 240,330 Q250,380 300,480Z" fill="#d8c08a"/><circle cx="430" cy="330" r="30" fill="#4a9a40"/><rect x="424" y="350" width="12" height="40" fill="#6a4026"/>', os.path.join(B, "마을.png"), 480, 480); jpg(os.path.join(B, "마을.png"))
def tree(x, y, s, c):
    return f'<rect x="{x-6*s}" y="{y}" width="{12*s}" height="{70*s}" fill="#5a3a20"/><circle cx="{x}" cy="{y}" r="{40*s}" fill="{c}"/><circle cx="{x-25*s}" cy="{y+15*s}" r="{28*s}" fill="{c}"/><circle cx="{x+25*s}" cy="{y+15*s}" r="{28*s}" fill="{c}"/>'
trees = "".join(tree(R.randint(0, 480), R.randint(120, 260), R.uniform(0.8, 1.6), R.choice(["#2f7a3a", "#3a8a44", "#2a6a34"])) for _ in range(14))
render('<rect width="480" height="480" fill="#a8dcae"/>' + trees + '<path d="M0,330 L480,330 L480,480 L0,480Z" fill="#5aa04a"/>'
       '<path d="M180,480 Q220,400 236,330 L254,330 Q270,400 320,480Z" fill="#c8a870"/>' + "".join(tree(R.choice([40, 90, 400, 450]), R.randint(300, 360), 1.8, "#24602c") for _ in range(4)),
       os.path.join(B, "숲.png"), 480, 480); jpg(os.path.join(B, "숲.png"))
glow = "".join(f'<circle cx="{R.randint(0,480)}" cy="{R.randint(280,470)}" r="{R.randint(3,7)}" fill="#7affd0" opacity="0.8"/>' for _ in range(30))
render('<rect width="480" height="480" fill="#0c1a1c"/>' + "".join(tree(R.randint(0, 480), R.randint(80, 240), R.uniform(1, 2), R.choice(["#123a2a", "#0e2e22", "#16402e"])) for _ in range(16)) +
       '<path d="M0,320 L480,320 L480,480 L0,480Z" fill="#10281e"/>' + glow + '<ellipse cx="240" cy="200" rx="90" ry="60" fill="#8a2be2" opacity="0.18"/>', os.path.join(B, "깊은숲.png"), 480, 480); jpg(os.path.join(B, "깊은숲.png"))
render('<rect width="480" height="480" fill="#7a5030"/><rect x="0" y="0" width="480" height="300" fill="#e8d0a8"/>'
       + "".join(f'<rect x="{i*60}" y="300" width="58" height="180" fill="#8a5a36"/>' for i in range(9)) +
       '<rect x="300" y="60" width="120" height="100" fill="#9ad8ff" stroke="#5a3a20" stroke-width="8"/><path d="M360,60 V160 M300,110 H420" stroke="#5a3a20" stroke-width="6"/>'
       '<rect x="40" y="200" width="200" height="110" fill="#c05050" stroke="#5a2a20" stroke-width="5"/><rect x="40" y="190" width="200" height="30" fill="#f0e8e0" stroke="#5a2a20" stroke-width="4"/>'
       '<rect x="270" y="230" width="80" height="80" fill="#9a6a40" stroke="#5a3a20" stroke-width="4"/><circle cx="310" cy="220" r="14" fill="#ffd040"/>', os.path.join(B, "여관.png"), 480, 480); jpg(os.path.join(B, "여관.png"))
render('<rect width="480" height="480" fill="#e8d8a8"/><rect x="10" y="10" width="460" height="460" fill="none" stroke="#8a6a3a" stroke-width="6"/>'
       '<path d="M60,420 Q40,300 110,250 Q80,160 180,120 Q260,60 340,110 Q440,140 420,260 Q450,370 360,420 Q220,460 60,420Z" fill="#b8d890" stroke="#6a8a4a" stroke-width="4"/>'
       '<path d="M250,180 Q300,150 360,190 Q380,240 330,270 Q270,270 250,180Z" fill="#3a7a3a" opacity="0.7"/><path d="M110,300 Q150,280 170,320" fill="none" stroke="#5a8acb" stroke-width="8"/>'
       '<path d="M320,330 L340,300 L360,330 L380,295 L400,330Z" fill="#8a7a6a" stroke="#5a4a3a" stroke-width="3"/>'
       '<text x="240" y="50" font-size="30" text-anchor="middle" fill="#6a4a2a" font-family="serif">별조각 섬</text>', os.path.join(B, "지도.png"), 480, 480); jpg(os.path.join(B, "지도.png"))
print("world ok")
