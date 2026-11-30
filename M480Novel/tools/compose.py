# /tmp/nvshots/*.ppm + *.txt -> PNG (글자 합성) + 한 장 모음
import glob, os
from PIL import Image, ImageDraw, ImageFont
reg = "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc"
bold = "/usr/share/fonts/opentype/noto/NotoSansCJK-Bold.ttc"
F = {0: ImageFont.truetype(reg, 12, index=1), 16: ImageFont.truetype(reg, 15, index=1), 8: ImageFont.truetype(bold, 20, index=1)}
def c565(c): return (((c >> 11) & 31) << 3, ((c >> 5) & 63) << 2, (c & 31) << 3)
out = []
for ppm in sorted(glob.glob("/tmp/nvshots/*.ppm")):
    im = Image.open(ppm).convert("RGB"); d = ImageDraw.Draw(im)
    for ln in open(ppm[:-4] + ".txt", encoding="utf-8"):
        p = ln.rstrip("\n").split(" ", 4)
        if len(p) < 5: continue
        x, y, c, fl, s = int(p[0]), int(p[1]), int(p[2]), int(p[3]), p[4]
        f = F[8] if fl & 8 else F[16] if fl & 16 else F[0]
        top = -2 if fl & 8 else -1
        if fl & 4: d.text((x + 1, y + 1 + top), s, font=f, fill=(0, 0, 0))
        d.text((x, y + top), s, font=f, fill=c565(c))
    png = ppm[:-4] + ".png"; im.save(png); out.append(png)
ims = [Image.open(p) for p in out]
if ims:
    cols = 4; w, h = ims[0].size; rows = (len(ims) + cols - 1) // cols
    sheet = Image.new("RGB", (cols * (w + 6), rows * (h + 6)), (40, 40, 40))
    for i, m in enumerate(ims): sheet.paste(m, ((i % cols) * (w + 6), (i // cols) * (h + 6)))
    sheet.save("/tmp/nvshots/sheet.png")
print(len(out))
