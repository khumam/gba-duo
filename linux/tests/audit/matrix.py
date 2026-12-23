"""Run the audit binary in isolated processes with locally provided cartridges."""
from concurrent.futures import ThreadPoolExecutor
import csv, json, pathlib, shutil, subprocess, sys, tempfile, zlib, os
P=pathlib.Path
repo=P(sys.argv[1]).resolve()
out=P(sys.argv[2]).resolve()
out.mkdir(exist_ok=True,parents=True)
catalog=json.loads((repo/'companions.json').read_text())['companions']
ids={p['id']:p for p in catalog}
packs=[]
for f in sorted(repo.glob('*/manifest.json')):
    m=json.loads(f.read_text())
    match=m['match']
    codes=set()
    for variant in [match]+match.get('variants',[]):
        v=variant.get('gameCode',[])
        codes.update([v] if isinstance(v,str) else v)
    packs.append((m['id'],f.parent,codes,m['version']))
print('Manifests',len(packs),'Catalog',len(ids),flush=True)
saves={f.with_suffix(''):f for f in (repo/'ROMs').rglob('*') if f.suffix.lower() in ('.sav','.srm')}
table=(out/'matrix.tsv').open('w')
writer=csv.writer(table,delimiter='\t',lineterminator='\n')
writer.writerow('case pack folder version rom code revision crc save status hits'.split())
jobs=[]
def enqueue(pack,folder,version,save):
    jobs.append((len(jobs)+1,rom,code,revision,crc,pack,folder,version,save))

def run(job):
    i,rom,code,revision,crc,pack,folder,version,save=job
    case=f'{i:03d}'
    dst=out/case
    dst.mkdir(exist_ok=False)
    with tempfile.TemporaryDirectory() as temp:
        if save:shutil.copyfile(save,P(temp)/'copy.sav')
        try:
            result=subprocess.run(['./audit-cartridge',rom,folder or '-',temp,dst],timeout=20,
                stdout=subprocess.DEVNULL,stderr=subprocess.PIPE,env=dict(os.environ,SDL_VIDEO_DRIVER='dummy',SDL_AUDIO_DRIVER='dummy'))
            status='OK' if result.returncode==0 else (result.stderr.decode(errors='replace').split('AUDIT: ')[-1].strip()[-170:] or f'exit {result.returncode}')
        except subprocess.TimeoutExpired:status='timeout'
    hits=(dst/'pass').read_text() if (dst/'pass').exists() else ''
    return [case,pack,folder.name if folder else '',version,rom.name,code,revision,crc,save.name if save else '',status,hits]

for rom in sorted((repo/'ROMs').rglob('*')):
    if rom.suffix.lower() not in ('.gba','.gbc','.gb') or not rom.is_file():continue
    data=rom.read_bytes()
    crc=f'{zlib.crc32(data):08x}'
    h=data[:0x150]
    gba=rom.suffix.lower()=='.gba'
    code=h[0xac:0xb0].decode('ascii','replace').strip('\x00 ') if gba else ('CGB-' if h[0x143]==192 else 'DMG-')+(h[0x13f:0x143].decode('ascii','replace').strip('\0') if h[0x14b]==51 else '????')
    revision=h[0xbc if gba else 0x14c]
    enqueue('base',None,'',None)
    for pack,folder,codes,version in packs:
        if code not in codes:continue
        enqueue(pack,folder,version,None)
        save=saves.get(rom.with_suffix(''))
        if save and save.stat().st_size<=1048576:enqueue(pack,folder,version,save)
with ThreadPoolExecutor(max_workers=int(os.getenv('AUDIT_WORKERS','1'))) as pool:
    for row in pool.map(run,jobs):
        writer.writerow(row)
        table.flush()
        if int(row[0])%20==0 or row[-2]!='OK':print(row[0],row[1],row[5],row[-2],flush=True)
table.close()
print('Cases',len(jobs),flush=True)
