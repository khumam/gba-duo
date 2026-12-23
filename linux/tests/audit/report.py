"""Run from linux/ after the offline matrix, Android replay and UI captures."""
from pathlib import Path
import csv
import sys
import json
import re
from html import escape
from PIL import Image, ImageChops, ImageStat

build = Path('build/debian-arm64')
root = Path(sys.argv[1]) if len(sys.argv)>1 else build
dest = Path(sys.argv[2]) if len(sys.argv)>2 else Path('build/audit')
dest.mkdir(exist_ok=True)
repo = Path('../../gbaduo-companions')
def read(name):
    return list(csv.DictReader((root/name/'matrix.tsv').open(), delimiter='\t'))

def table(name, rows, fields=None):
    with (dest/name).open('w') as f:
        writer = csv.DictWriter(f,fieldnames=fields or list(rows[0]),delimiter='\t')
        writer.writeheader()
        writer.writerows(rows)

baseline = {}
if len(sys.argv)>3:
    previous = Path(sys.argv[3])
    if dest.resolve()==previous.resolve():
        raise ValueError("Keep the baseline in a separate directory")
    with (previous/'visual.tsv').open() as stream:
        baseline = {(row['group'],row['name']):row for row in csv.DictReader(stream,delimiter='\t')}

rows = []
def compare(group, name, ref, bmp, note):
    a,b = [Image.open(p).convert("RGB") for p in (ref,bmp)]
    assert a.size == b.size
    d = ImageChops.difference(a,b)
    err = sum(ImageStat.Stat(d).mean)/3
    r,g,blue = d.split()
    changed = sum(ImageChops.lighter(r,ImageChops.lighter(g,blue)).histogram()[41:])/(a.width*a.height)
    key = str(len(rows))
    for prefix,im in zip('ald',(a,b,d)):
        im.save(dest/(prefix+key+'.png'))
    old = baseline.get((group,name))
    before = before_percent = ''
    if old:
        old_ref=Image.open(previous/('a'+old['key']+'.png')).convert('RGB')
        if old_ref.size==a.size and not ImageChops.difference(old_ref,a).getbbox():
            before=old['mean']
            before_percent=old['percent']
            (dest/('b'+key+'.png')).write_bytes((previous/('l'+old['key']+'.png')).read_bytes())
    rows.append(dict(group=group,name=name,key=key,mean=round(err,4),percent=round(100*changed,4),
                     exact=int(not d.getbbox()),before=before,before_percent=before_percent,note=note))

for r in read('replay'):
    p = root/'replay'/r['case']
    assert r['status']=='OK' and (p/'pass').exists()
    note = f"#{r['case']} · {r['code']} · {r['crc']} · v{r['version']} · {r['hits']} target input"
    if r['save']: note+=' · save'
    if (p/'opened').exists(): note+=' · openEarly'
    missing=int((p/'missing.txt').read_text())
    if missing: note+=f' · {missing} sprite tidak tersedia'
    compare('ROM', r['pack'],p/'android.png',p/'linux.bmp',note)

if (root/'layouts/matrix.tsv').exists():
    for r in read('layouts'):
        p = root/'layouts'/r['case']
        compare('Layout', r['pack'], p/'android.png', p/'linux.bmp',
                'Layout awal tanpa ROM yang cocok · snapshot kosong · Lua tidak dijalankan')

for name in sorted([p.stem for p in Path('tests/android').glob('*.png')]+['classic','party-css-party','party-css-detail','party-css-bag']):
    ref = Path('tests/android')/(name+'.png')
    if not ref.exists():ref=Path('../app/src/test/screenshots')/ref.name
    note = ('Acuan lama diambil sebelum showNoPack. Untuk status setelah pemuatan, lihat pack-browser-unassigned.'
            if name=='pack-browser' else 'Referensi proyek')
    compare('UI',name,ref,build/'build'/(name+'.bmp'),note)
for name in ('quick-menu','save-slots','load-slots','achievement-dialog','exit-dialog','achievements','achievement-popup'):
    ref = Path('build/android-achievements')/(name+'.png')
    if ref.exists():
        compare('UI',name,ref,build/'build'/(name+'.bmp'),'Robolectric SDK 34, 960×540 mdpi')
ref = Path('build/ref-browser-unassigned.png')
if ref.exists():
    compare('UI','pack-browser-unassigned',ref,build/'build'/'pack-browser.bmp',
            'CompanionShelfActivity setelah showNoPack, tanpa pack aktif')
rows.sort(key=lambda x:-x['mean'])
table('visual.tsv',rows)
progress = ''
if baseline:
    comparable = [r for r in rows if r['before_percent'] != '']
    passed = sum(float(r['before_percent']) > .2 >= r['percent'] for r in comparable)
    regressed = sum(float(r['before_percent']) <= .2 < r['percent'] for r in comparable)
    print('Strict comparison', len(comparable), 'same references,', passed, 'new passes,', regressed, 'regressions')
    new = sum((r['group'],r['name']) not in baseline for r in rows)
    changed = len(rows) - len(comparable) - new
    progress = (f'<p>{len(comparable)} acuan Android sama dengan audit sebelumnya. '
                f'{passed} kasus baru lolos dan {regressed} kasus kembali gagal. '
                f'Acuan berubah pada {changed} kasus. Ada {new} kasus tambahan.</p>')
table('remaining.tsv', [r for r in rows if r['percent'] > .2], list(rows[0]))
def category(row):
    if row['group'] != 'UI':
        return row['group']
    if row['name'] in ('classic','widgets') or row['name'].startswith('party-css-'):
        return 'Contoh pack'
    return 'Aplikasi'

def overview(group):
    cases=[r for r in rows if category(r)==group]
    n=len(cases)
    return (f'<tr><td>{group}</td><td>{n}</td><td>{sum(r["mean"]<=4 for r in cases)}</td>'
            f'<td>{sum(r["percent"]<=0.2 for r in cases)}</td><td>{sum(r["exact"] for r in cases)}</td></tr>')
html = """<!doctype html><html lang=id><meta charset=utf-8><meta name=viewport content="width=device-width,initial-scale=1"><title>GBADuo · Android & Linux</title>
<style>table{border-collapse:collapse;width:100%;text-align:right}td,th{padding:10px;border-bottom:1px solid #46505a}td:first-child,th:first-child{text-align:left}th{color:#82dfce}body{background:#101820;color:#f1f5f9;font:16px system-ui;margin:auto;max-width:1220px;padding:2vw}
header{position:sticky;top:0;background:#101820;padding:12px 0}input,select{font:inherit;padding:.4em;border-radius:6px}
article{border-top:1px solid #46505a;padding:12px 0}h2{font-size:18px;color:#82dfce}p{color:#cad2de}
div{display:flex;gap:1%}figure{margin:0;width:49.5%}img{width:100%;height:auto}summary{cursor:pointer}b{color:#ffbb64}</style>
<h1>GBADuo · Audit Android dan Linux</h1>
<table><tr><th>Kelompok</th><th>Kasus</th><th>Lolos RGB</th><th>Lolos ketat</th><th>Identik</th></tr>""" + ''.join(overview(g) for g in ('Aplikasi','ROM','Layout','Contoh pack')) + """</table>""" + progress + """
<p>ROM memakai snapshot Linux yang sama pada kedua renderer. UI memakai referensi Android proyek.
Diurutkan menurut galat absolut rata-rata RGB (0–255). Persentase menunjukkan piksel dengan selisih salah satu kanal di atas 40.</p>
<p>Layout memakai pack asli tanpa data game. Ambang rata-rata 4/255. Ambang ketat 0,2% piksel. Buka panel sebelum perbaikan untuk membandingkan versi Linux bila gambar acuan Android identik.</p>
<header><input placeholder="Cari pack atau kode" id=q> <select id=g><option value="">Semua</option><option>Aplikasi</option><option>ROM</option><option>Contoh pack</option><option>Layout</option></select>
<label><input id=f type=checkbox> RGB &gt; 4</label> <label><input id=strict type=checkbox> Piksel &gt; 0,2%</label> <span id=count></span></header>"""
# Keep Linux-only captures outside the count of paired comparisons.
if (root/'live').is_dir():
    captures = [build/'build'/f'{name}.bmp' for name in
                ('real-shelf','real-picker','real-browser','writes-picker','writes-confirm','permission')]
    captures.extend(sorted((root/'live').glob('*.bmp')))
    html+='<details><summary>Tangkapan Linux tanpa pembanding Android</summary>'
    html+='<p>Awalan real memakai FireRed. Gambar writes dan permission memakai data uji. Layar per game memakai ROM dan pack lokal.</p>'
    for path in captures:
        if path.exists():
            target='live-'+path.stem+'.png'
            with Image.open(path) as im:
                im.convert('RGB').save(dest/target)
            html+=f'<figure><figcaption>{escape(path.stem)}</figcaption><img loading="lazy" src="{escape(target)}"></figure>'
    html+='</details>'
for row in rows:
    k=row['key']
    earlier = ''
    if row['before']:
        earlier = f'<details><summary>Linux sebelum perbaikan · {float(row["before"]):.2f} / 255 · {float(row["before_percent"]):.4f}%</summary><figure><img loading=lazy src="b{k}.png"></figure></details>'
    elif baseline:
        earlier = '<p>Acuan Android berubah atau belum ada di audit sebelumnya.</p>'
    html+=f"""<article data-p="{row['percent']}" data-g="{category(row)}" data-m="{row['mean']}"><h2>{escape(row['name'])} · <b>{row['mean']:.2f} / 255 · {row['percent']:.4f}%</b></h2>
<p>{escape(row['note'])}</p><div><figure>Android<img loading=lazy src="a{k}.png"></figure>
<figure>Linux<img loading=lazy src="l{k}.png"></figure></div>
{earlier}<details><summary>Selisih absolut</summary><figure><img loading=lazy src="d{k}.png"></figure></details></article>"""
(dest/'index.html').write_text(html+"""<script>
function filter(){let n=0;for(let el of document.querySelectorAll('article')){
 el.hidden=(g.value&&el.dataset.g!==g.value)||(f.checked&&+el.dataset.m<=4)||(strict.checked&&+el.dataset.p<=0.2)||!el.textContent.toLowerCase().includes(q.value.toLowerCase())
 if(!el.hidden)n++
} count.textContent=n+' pasangan'}
document.oninput=filter;filter()</script>""")
for group in ('ROM','UI','Layout'):
    part=[r for r in rows if r['group']==group]
    print(group,len(part),sum(r['mean']>4 for r in part),sum(r['percent']>0.2 for r in part))
packs = {p['id']:p for p in json.loads((repo/'companions.json').read_text())['companions']}
local = {json.loads(p.read_text())['id']:p.parent for p in repo.glob('*/manifest.json')}
matrix=read("audit")
coverage=[]
for name in sorted(set(packs)|set(local)):
    trials=[r for r in matrix if r['pack']==name]
    css=local[name]/'style.css' if name in local else None
    coverage.append(dict(pack=name,catalog=int(name in packs),local=int(name in local),cases=len(trials),
        ok=sum(r['status']=='OK' for r in trials),align_content=int(bool(css and css.exists() and re.search(r'align-content\s*:',css.read_text())))))
table('coverage.tsv',coverage)
print('align-content',sum(r['align_content'] for r in coverage))
print('no matching ROM trial',[r['pack'] for r in coverage if not r['cases']])

# File inventory is evidence of scope, not a claim that every branch executed.
import hashlib
sources=[]
for platform,folder in [('Android','../app/src/main/java'),('Native','../app/src/main/cpp'),
                        ('Android XML','../app/src/main/res'),('Linux','src')]:
    for p in sorted(Path(folder).rglob('*')):
        if p.suffix not in {'.c','.cpp','.h','.kt','.xml','.cmake','.txt'}:continue
        data=p.read_bytes()
        sources.append(dict(platform=platform,file=str(p) if platform!='Linux' else 'linux/'+str(p),
                            lines=len(data.splitlines()),sha256=hashlib.sha256(data).hexdigest()))
    part=[r for r in sources if r['platform']==platform]
    print(platform,len(part),sum(r['lines'] for r in part))
table('sources.tsv',sources)
