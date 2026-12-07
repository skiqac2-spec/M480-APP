#!/usr/bin/env python3
"""Build an M480Novel game folder (games/neptune) from extracted Neptunia PS3 data."""
import sys, os, glob, json, re, struct, shutil
sys.path.insert(0, os.path.dirname(__file__))
import stcm2
from PIL import Image

SRC = '/home/claude/out/event/script/event/ko'
PNG = '/home/claude/png'
FIN = '/home/claude/final'
OUT = sys.argv[1] if len(sys.argv) > 1 else '/home/claude/game/neptune'

tables = json.load(open('/home/claude/tables.json'))
NAMES = {int(k): v for k, v in tables[6].items() if v.strip()}
TITLES = {int(k): v for k, v in tables[23].items()}

# chara id (mp) -> folder name
CHARA = {}
PARTY = ['넵튠', '벨', '느와르', '블랑', '컴파', '아이에프', '거스트', '니폰이치', '5pb', 'RED']
SUF = ['', '_B', '_C', '_D']
MPDIR = '/home/claude/out/event/mp'
for i, n in enumerate(PARTY, 1):
    for v in range(4):
        cid = i * 100 + v
        if os.path.isdir('%s/%06d' % (MPDIR, cid)):
            CHARA[cid] = n + SUF[v]
HDD = {100100: '퍼플+하트', 100200: '그린+하트', 100300: '블랙+하트', 100400: '화이트+하트',
       10100: '마제콘', 10200: '이스투아르_봉인', 10300: '이스투아르'}
CHARA.update(HDD)
EXPR_NEED = {}   # cid -> set of tuple(parts)
# speaker id -> name used in script (folder name when it is a visible character)
SPEAK = dict(NAMES)
SPEAK.update({55: '퍼플+하트', 56: '그린+하트', 57: '블랙+하트', 58: '화이트+하트'})
POS = {0: '가운데', 1: '왼쪽', 2: '오른쪽'}

def I(p):
    if isinstance(p, tuple) and p[0] == 'i':
        v = p[1]
        return v - (1 << 24) if v & 0x800000 else v
    if isinstance(p, int) and abs(p) > 0x100000:
        return round(struct.unpack('>f', struct.pack('>i', p))[0], 2)
    return p

def clean(t):
    t = re.sub(r'#FontColor\[\d+\]', '', t)
    t = t.replace('#n', ' ')
    t = re.sub(r' {2,}', ' ', t).strip()
    return t.replace(':', '：') if False else t

have_img = set()
voice_used = set()
bgm_used = set(); se_used = set(); bg_used = set(); mob_used = set()

def expr_name(parts):
    return '기본' if not parts else 'p' + '-'.join(str(x) for x in sorted(parts))

def fl(v):
    """스크립트 인자를 실수로 (문자열로 잘못 읽힌 4바이트 실수 포함)"""
    if isinstance(v, tuple): return float(v[1]) if v[0] == 'i' else 0.0
    if isinstance(v, str):
        try: b = v.encode('cp949')
        except Exception: return 0.0
        return struct.unpack('>f', b.ljust(4, b'\0')[:4])[0]
    if isinstance(v, bytes): return struct.unpack('>f', v.ljust(4, b'\0')[:4])[0]
    if isinstance(v, int): return 0.0 if v == 0 else struct.unpack('>f', struct.pack('>i', v))[0]
    return 0.0

cg_used = set()
def convert(path):
    ins = stcm2.parse(stcm2.load(path))
    out = []
    cg_lines = []        # (out 위치, 그림 이름) : 논리 크기를 나중에 채움
    cg_rects = {}
    started = False
    slots = {}          # game slot -> (folder, cid)
    state = {}          # cid -> set(parts)
    shown_expr = {}     # folder -> expr currently displayed
    spk_folder = {}     # speaker id -> folder
    def need(cid):
        EXPR_NEED.setdefault(cid, set()).add(tuple(sorted(state.get(cid, ()))))
    def sync():
        for sl, (folder, cid) in slots.items():
            if cid is None: continue
            ex = expr_name(state.get(cid, ()))
            if shown_expr.get(folder) != ex:
                need(cid); out.append('@표정 %s %s' % (folder, ex)); shown_expr[folder] = ex
    for a, call, op, ps in ins:
        if call or op == 0:
            continue
        p = [I(x) for x in ps]
        if op == 0x320:
            started = True
        if op in (0x361, 0x365):
            state.setdefault(p[0], set()).add(p[1]); continue
        if op == 0x362:
            state.setdefault(p[0], set()).discard(p[1]); continue
        if not started:
            continue
        if op == 0x322:
            if p[0] == 9999:
                out.append('@배경 검정')
            else:
                bg_used.add(p[0]); out.append('@배경 BG%04d' % p[0])
        elif op == 0x3b8:
            if p[0] == -1:
                out.append('@음악 끔')
            else:
                bgm_used.add(p[0]); out.append('@음악 BGM%03d' % p[0])
        elif op == 0x35b:
            se_used.add(p[0]); out.append('@효과음 SE%03d' % p[0])
        elif op in (0x32a, 0x381, 0x36c):
            slot, cid, pos = p[0], p[1], p[2]
            hide = cid == 9999 or (op == 0x32a and len(p) > 4 and p[4] == 1)
            if hide:
                if slot in slots:
                    f = slots.pop(slot)[0]; out.append('@퇴장 ' + f); shown_expr.pop(f, None)
                continue
            if op == 0x36c:
                name = 'MB%06d' % cid; mob_used.add(cid); ex = '기본'; c2 = None
            else:
                name = CHARA.get(cid); c2 = cid
                if name: ex = expr_name(state.get(cid, ())); need(cid)
            if not name:
                if slot in slots:
                    f = slots.pop(slot)[0]; out.append('@퇴장 ' + f); shown_expr.pop(f, None)
                continue
            if slot in slots and slots[slot][0] != name:
                f = slots[slot][0]; out.append('@퇴장 ' + f); shown_expr.pop(f, None)
            for s2, (f2, _) in list(slots.items()):
                if f2 == name and s2 != slot:
                    slots.pop(s2)
            slots[slot] = (name, c2)
            out.append('@등장 %s %s %s' % (name, ex, POS.get(pos, '가운데')))
            shown_expr[name] = ex
            if op == 0x32a and len(p) > 5 and isinstance(p[5], int):
                spk_folder[p[5]] = name
        elif op == 0x366:
            if p[1] == -1 or not isinstance(p[4], str) or p[4] == '윈도우 삭제':
                continue
            sync()
            sid = p[2]
            nm = SPEAK.get(sid, '')
            f = spk_folder.get(sid)
            if f and any(v[0] == f for v in slots.values()):
                nm = f
            txt = clean(p[4])
            if not txt:
                continue
            vid = p[5] if len(p) > 5 else 0
            if isinstance(vid, int) and vid > 0 and os.path.exists('/home/claude/game/neptune/voice/V%08d.wav' % vid):
                out.append('@음성 V%08d' % vid); voice_used.add(vid)
            out.append('%s: %s' % (nm, txt) if nm else '> ' + txt)
        elif op == 0x355:
            if isinstance(p[0], str):
                out.append('> ' + clean(p[0]))
        elif op == 0x343:
            if isinstance(p[0], float) and p[0] >= 0.3:
                out.append('@대기 %.1f' % min(p[0], 3.0))
        elif op == 0x352:            # 감정 아이콘 (땀, 화남, ? 등): p0 = 아이콘, p2 = 자리
            sl = p[2] if len(p) > 2 else -1
            if sl in slots: out.append('@감정 %s %d' % (slots[sl][0], p[0]))
        elif op == 0x32b:            # 이미 나와 있는 인물 자리 옮기기
            if p[0] in slots: out.append('@이동위치 %s %s' % (slots[p[0]][0], POS.get(p[1], '가운데')))
        elif op == 0x34e:            # 이벤트 CG 보이기 (보여 줄 범위)
            cg = 'CG%04d' % p[0]; cg_used.add(p[0])
            r = [fl(x) for x in ps[2:6]]
            cg_rects.setdefault(cg, []).append(r)
            cg_lines.append((len(out), cg)); out.append(None); cur_cg = cg
            out[-1] = ('CG', cg, r)
        elif op == 0x36e:            # CG 범위 옮기기 (카메라 이동)
            r = [fl(x) for x in ps[5:9]]; t = fl(ps[9]) if len(ps) > 9 else 1.0
            if cg_lines: cg_rects.setdefault(cg_lines[-1][1], []).append(r)
            out.append('@CG이동 %d %d %d %d %.1f' % (r[0], r[1], r[2], r[3], max(0.1, t)))
        elif op == 0x350:
            out.append('@CG끝')
    for i, cg in cg_lines:
        rs = cg_rects.get(cg, [])
        CGS = {1: (1818, 1024), 2: (1745, 873), 3: (1280, 720), 4: (1280, 2048), 5: (1782, 891), 6: (2048, 1024), 7: (1820, 1024)}   # event/CG/MA 원본 크기
        lw, lh = CGS.get(int(cg[2:]), (max([1280] + [int(r[2]) + 1 for r in rs]), max([720] + [int(r[3]) + 1 for r in rs])))
        r = out[i][2]
        out[i] = '@CG %s %d %d %d %d %d %d' % (cg, r[0], r[1], r[2], r[3], lw, lh)
    return out

def build_scripts(order):
    sd = os.path.join(OUT, 'script'); os.makedirs(sd, exist_ok=True)
    main = [e for e in order if e < 500]
    side = [e for e in order if e >= 500]
    def write_event(eid, nxt, listname, idx):
        title = TITLES.get(eid, '') or '이벤트 %d' % eid
        body = convert(os.path.join(SRC, '%04d' % eid, 'main.CL3'))
        lines = ['# %04d %s' % (eid, title), '@퇴장 모두', '@음악 끔', '@배경 검정', '> ― %s ―' % title]
        lines += body
        lines += ['@대기 0.5', '@암전']
        lines += ['@만약 선택모드 -> %s:p%d' % (listname, idx // 6)]
        lines += ['@이동 e%04d' % nxt if nxt else ('@엔딩' if listname == 'list' else '@이동 %s:p%d' % (listname, idx // 6))]
        open(os.path.join(sd, 'e%04d.txt' % eid), 'w', encoding='utf-8-sig').write('\n'.join(lines) + '\n')
    for k, eid in enumerate(main):
        write_event(eid, main[k + 1] if k + 1 < len(main) else None, 'list', k)
    for k, eid in enumerate(side):
        write_event(eid, None, 'side', k)
    st = ['# 시작', '@음악 BGM001', '@배경 BG0001', '@플래그 선택모드 0',
          '> 초차원게임 넵튠 (전투 없는 스토리판)',
          '@선택', '- 처음부터 보기 -> *처음', '- 본편 이벤트 골라 보기 -> *고르기', '- 사이드 이벤트 (정보수집·퀘스트) -> *사이드',
          '*처음', '@플래그 선택모드 0', '@이동 e%04d' % main[0],
          '*고르기', '@플래그 선택모드 1', '@이동 list:p0',
          '*사이드', '@플래그 선택모드 1', '@이동 side:p0']
    open(os.path.join(sd, 'start.txt'), 'w', encoding='utf-8-sig').write('\n'.join(st) + '\n')
    def write_list(name, evs, head):
        lst = ['# ' + head]
        pages = (len(evs) + 5) // 6
        for pg in range(pages):
            lst += ['*p%d' % pg, '> %s (%d / %d쪽)' % (head, pg + 1, pages), '@선택']
            for k in range(pg * 6, min(len(evs), pg * 6 + 6)):
                t = TITLES.get(evs[k], '') or '이벤트'
                lst.append('- %d. %s -> e%04d' % (k + 1, t[:20], evs[k]))
            lst.append('- ▶ 다음 쪽 -> *p%d' % ((pg + 1) % pages))
            lst.append('- ◀ 처음 화면 -> start')
        open(os.path.join(sd, name + '.txt'), 'w', encoding='utf-8-sig').write('\n'.join(lst) + '\n')
    write_list('list', main, '본편 이벤트')
    write_list('side', side, '사이드 이벤트')

def pad(im, frac):
    H = int(im.height / frac)
    c = Image.new('RGBA', (im.width, H), (0, 0, 0, 0))
    c.paste(im, (0, H - im.height))
    return c

def fit_h(im, h):
    if im.height > h:
        im = im.resize((max(1, round(im.width * h / im.height)), h), Image.LANCZOS)
    return im

def build_images():
    bd = os.path.join(OUT, 'bg'); os.makedirs(bd, exist_ok=True)
    for f in glob.glob(PNG + '/event/BG/*.png'):
        im = Image.open(f).convert('RGB')
        im = fit_h(im, 320)
        # cover-crop to 320x320 around centre
        x = (im.width - 320) // 2
        im.crop((x, 0, x + 320, 320)).save(os.path.join(bd, os.path.basename(f)[:-4] + '.jpg'), quality=88)
    cd = os.path.join(OUT, 'chara')
    for f in glob.glob(FIN + '/mob/*.png'):
        n = os.path.basename(f)[:-4]
        d = os.path.join(cd, n); os.makedirs(d, exist_ok=True)
        im = Image.open(f).convert('RGBA'); im.thumbnail((160, 160), Image.LANCZOS)
        im = pad(im, 0.45)
        im.save(os.path.join(d, '기본.png'))

def _render_job(args):
    cid, folder, exprs = args
    import mpb
    P = '%s/%06d/face.mpb' % (MPDIR, cid)
    at = Image.open('%s/event/mp/%06d/tex_all.png' % (PNG, cid)).convert('RGBA')
    ims = {}
    for ex in exprs:
        ims[ex] = mpb.render4(P, at, ex, size=720)
    box = None
    for im in ims.values():
        bb = im.getbbox()
        if bb: box = bb if box is None else (min(box[0], bb[0]), min(box[1], bb[1]), max(box[2], bb[2]), max(box[3], bb[3]))
    box = (box[0], max(0, box[1] - 4), box[2], box[3])
    d = os.path.join(OUT, 'chara', folder); os.makedirs(d, exist_ok=True)
    h = box[3] - box[1]; w = box[2] - box[0]
    th = min(320, h); tw = max(1, round(w * th / h))
    for ex, im in ims.items():
        out = im.crop(box).resize((tw, th), Image.LANCZOS)
        out.save(os.path.join(d, expr_name(ex) + '.png'))
    return folder, len(ims)

def build_chara():
    from multiprocessing import Pool
    jobs = []
    for cid, exprs in EXPR_NEED.items():
        folder = CHARA.get(cid)
        if not folder: continue
        ex = set(exprs); ex.add(())
        jobs.append((cid, folder, sorted(ex)))
    with Pool(2) as pool:
        for folder, n in pool.imap_unordered(_render_job, jobs):
            print('chara', folder, n, flush=True)

def build_se():
    sd = os.path.join(OUT, 'se'); os.makedirs(sd, exist_ok=True)
    for f in glob.glob(FIN + '/audio/se/SE_*.ogg'):
        n = 'SE%03d' % int(os.path.basename(f)[3:6])
        os.system('ffmpeg -v error -y -i "%s" -ac 1 -ar 22050 -c:a pcm_s16le "%s/%s.wav"' % (f, sd, n))

def game_txt():
    g = '''# 초차원게임 넵튠 (PS3) - 스토리판
제목 = 초차원게임 넵튠
시작 = start
파티 = 넵튠
골드 = 0
돈단위 = 크레딧
타이틀배경 = BG0001
타이틀음악 = BGM001
타이틀글자 = 켬
지도배경 = BG0001
캐릭터높이 = 86
창색 = 40,20,70
창투명도 = 82
테두리색 = 230,200,255
이름색 = 255,180,255
강조색 = 170,110,255
'''
    open(os.path.join(OUT, 'game.txt'), 'w', encoding='utf-8-sig').write(g)
    # minimal RPG data so the engine is happy
    dd = os.path.join(OUT, 'data'); os.makedirs(dd, exist_ok=True)
    open(os.path.join(dd, 'party.txt'), 'w', encoding='utf-8-sig').write('[넵튠]\n이름 = 넵튠\n그림 = 넵튠\n레벨 = 1\nHP = 30\nSP = 10\n공격 = 10\n방어 = 5\n마력 = 5\n속도 = 10\n')

if __name__ == '__main__':
    order = sorted(int(os.path.basename(d)) for d in glob.glob(SRC + '/*') if os.path.exists(d + '/main.CL3'))
    os.makedirs(OUT, exist_ok=True)
    build_scripts(order)
    game_txt()
    if '--noimg' not in sys.argv:
        build_images(); build_se()
    if '--nochara' not in sys.argv:
        build_chara()
    missing_se = [s for s in se_used if not os.path.exists(os.path.join(OUT, 'se', 'SE%03d.wav' % s))]
    json.dump({'bgm': sorted(bgm_used), 'missing_se': missing_se}, open('/home/claude/game/used.json', 'w'))
    print(len(order), 'events; bgm', sorted(bgm_used), 'missing se', missing_se, 'voices', len(voice_used))
