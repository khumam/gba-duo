"""Choose one supported game per pack, preferring a same-stem save. Only press a single explicit openEarly action."""
from concurrent.futures import ThreadPoolExecutor
import csv, os, pathlib, shutil, subprocess, sys, tempfile
P=pathlib.Path
repo=P(sys.argv[1])
out=P(sys.argv[2])
rows=list(csv.DictReader((out.parent/'audit/matrix.tsv').open(),delimiter='\t'))
selected={}
for r in rows:
    if r['status']=='OK' and r['pack']!='base' and (r['pack'] not in selected or r['save']):
        selected[r['pack']]=r
files={p.name:p for p in (repo/'ROMs').rglob('*')}
def replay(r):
    case=out/r['case']
    case.mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory() as tmp:
        if r['save']:shutil.copyfile(files[r['save']],P(tmp)/'copy.sav')
        result=subprocess.run(['./audit-cartridge',files[r['rom']],repo/r['folder'],tmp,case],timeout=40,
            stdout=subprocess.DEVNULL,stderr=subprocess.PIPE,env=dict(os.environ,SDL_VIDEO_DRIVER='dummy',SDL_AUDIO_DRIVER='dummy',AUDIT_OPEN='1'))
    if result.returncode: r['status']=result.stderr.decode(errors='replace')[-150:] or str(result.returncode)
    else:r['hits']=(case/'pass').read_text()
    return r

with (out/'matrix.tsv').open('w') as stream:
    writer=csv.DictWriter(stream,fieldnames=list(rows[0]),delimiter='\t')
    writer.writeheader()
    with ThreadPoolExecutor(max_workers=int(os.getenv('AUDIT_WORKERS','1'))) as pool:
        for r in pool.map(replay,selected.values()):
            writer.writerow(r)
            stream.flush()
            print(r['case'],r['pack'],r['status'],r['hits'],flush=True)
