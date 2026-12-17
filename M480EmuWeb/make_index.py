# web/app.html (page content, the form published as an Artifact) -> web/index.html (stand-alone page)
import os
d = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'web')
body = open(os.path.join(d, 'app.html'), encoding='utf-8').read()
head = ('<!doctype html><html lang="ko"><head><meta charset="utf-8">'
        '<meta name="viewport" content="width=device-width,initial-scale=1,maximum-scale=1,user-scalable=no,viewport-fit=cover">'
        '</head><body>\n')
open(os.path.join(d, 'index.html'), 'w', encoding='utf-8').write(head + body + '\n</body></html>\n')
print('web/index.html written')
