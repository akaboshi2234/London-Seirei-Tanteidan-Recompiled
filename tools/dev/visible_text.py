#!/usr/bin/env python3
"""Private SLPS-01787 inventory. No extraction or mutation of translation batches."""
import argparse
import hashlib
import json
import os
import re
import sys
from collections import defaultdict, Counter
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT/'tools'))
from build_package import encode, ACCENTS


def load(path):
    return json.loads(path.read_text(encoding='utf8'))


def sha(raw):
    return hashlib.sha256(raw).hexdigest()


def controls(raw):
    return re.sub(rb'[\x10-\x15].', b'?', raw, flags=re.S)


def audit(text, en, capacity, widths, glyphs):
    issues = []
    tokens = controls(en)
    raw, _ = encode(text.replace('{name}', '\x0f'))
    if not raw:
        issues.append('encoding')
    elif len(raw) >= capacity:
        issues.append('capacity')
    if tokens.count(b'\x0f') != text.count('{name}') + text.count('\x0f'):
        issues.append('name')
    if tokens.count(b'\x0e') != text.count('{d}') + text.count('\x0e'):
        issues.append('value')
    prefix = rb'(?m)^\x0c[\x08 ]*'
    if re.findall(prefix, tokens) != re.findall(prefix, raw or b''):
        issues.append('cursor')
    if re.search(r'[\x00-\x07\x10-\x1f\x7f]', text):
        issues.append('control')
    def width(c):
        if ord(c)<32:
            return 0
        if ord(c)<127:
            return widths[ord(c)-32]
        g = glyphs.get(c, {})
        if (g.get('code') != ACCENTS.get(c) or len(g.get('rows', [])) != 12
                or not any(g.get('rows', [])) or not g.get('base_width')):
            issues.append('glyph')
        return g.get('base_width', 0)
    rows = (text.replace('{name}', 'W'*8).replace('\x0f','W'*8)
                .replace('{d}','99999').replace('\x0e','99999').split('\n'))
    px = [sum(map(width, line)) for line in rows]
    if max(px)>280:
        issues.append('width')
    return sorted(set(issues)), px


GROUPS = {
    'dialogos': ('dialogue', 'narration', 'choices'),
    'menus-ui': ('script-ui', 'pages', 'documents', 'credits', 'reward-retry',
                 'exe-batalha', 'exe-resultado', 'exe-menu/loja',
                 'exe-salvar/carregar', 'exe-sistema', 'exe-nome'),
    'itens-habilidades': ('item-name', 'item-help', 'fld_item-name', 'fld_item-help',
                          'mons-name', 'soubi-name', 'soubi-help',
                          'skill-name', 'skill-help'),
    'imagens-cenas': ('graphics', 'video'),
}


def group_of(category):
    for name, cats in GROUPS.items():
        if category in cats:
            return name
    return 'outros'


def coverage(db):
    """Per-group counts. translated = runtime-matched in ANY package copy."""
    groups = {g: dict(ids=0, occurrences=0, translated_ids=0, tested_ids=0,
                      conflict_ids=0, outside_index_ids=0) for g in GROUPS}
    for row in db.rows.values():
        g = groups[group_of(row['category'])]
        g['ids'] += 1
        g['occurrences'] += len(row['locations'])
        if any(p['runtime'] for p in row['packages'].values()):
            g['translated_ids'] += 1
        if row['tested']:
            g['tested_ids'] += 1
        if any('conflict' in p.get('warnings', []) for p in row['packages'].values()):
            g['conflict_ids'] += 1
        if 'outside-index' in row.get('pending', []):
            g['outside_index_ids'] += 1
    for g in groups.values():
        g['percent'] = round(100 * g['translated_ids'] / g['ids'], 1) if g['ids'] else 0.0
    text = {g: v for g, v in groups.items() if g != 'imagens-cenas'}
    ids = sum(v['ids'] for v in text.values())
    translated = sum(v['translated_ids'] for v in text.values())
    return {'groups': groups, 'overall_text': {
        'ids': ids,
        'translated_ids': translated,
        'conflict_ids': sum(v['conflict_ids'] for v in text.values()),
        'percent': round(100 * translated / ids, 1) if ids else 0.0}}


class Series:
    def __init__(self):
        self.rows = {}
        self.variants = defaultdict(set)
        self.sources = {}
        self.conflicts = {}

    def add(self, key, category, location, screen, variant=None, unit='text'):
        row = self.rows.setdefault(key, dict(id=key, category=category, unit=unit, locations={}, tested=[]))
        row['locations'][location] = screen
        if variant is not None:
            self.variants[key].add(variant)
        return row


def scripts(db, name, a, b):
    for m in re.finditer(rb'\xcb\x00|\xce[\x00-\x04]',a):
        i = m.start()
        document = a[i]==0xcb
        pos = i+(6 if document else 4)
        size = int.from_bytes(a[pos:pos+2],'little')
        j = i+10+size
        raw = a[i+10:j]
        if not size or b'\0' in raw or a[j:j+2]!=b'\0\n':
            continue
        screen = 'documento' if document else 'continuar' if b'/s' in raw else 'recompensa'
        key = 'page:'+sha(raw.rstrip()) if document else 'ce:'+sha(raw)
        en = b[i+10:j].rstrip(b'\0') if j<=len(b) else b''
        row = db.add(key,'documents' if document else 'reward-retry',f'{name}@{i:#x}',
                     f'{name} {m[0].hex()} {screen}', (size,en) if en else None,
                     unit='page' if document else 'prompt')
        row['parameters'] = {'values':raw.count(b'/d'),'options':raw.count(b'/s')}
    for m in re.finditer(rb'\xa2[\x00-\x04]', a):
        i = m.start()
        size = int.from_bytes(a[i+4:i+6], 'little')
        j = i+10+size
        if not 1<=size<=2048 or a[j:j+2]!=b'\0\n':
            continue
        jp = a[i+10:j]
        if b'\0' in jp:
            continue  # false headers inside pointers or script operands
        en = b[i+10:j].rstrip(b'\0') if a[i:i+2]==b[i:i+2] and a[i+4:i+6]==b[i+4:i+6] else b''
        mode = a[i+1]
        cat = ('credits' if name=='S/19.' and mode==4 and 0x103b82<=i<=0x1049ae else
               'choices' if b'/s' in jp else 'narration' if mode==4 else
               'script-ui' if mode>=2 else 'dialogue')
        location = f'{name}@{i:#x}'
        row = db.add(sha(jp),cat,location,f'{name} A2:{mode} {cat}',(size,en))
        db.sources[location] = (size,en)
        if b'/n' in jp:
            row['player_name'] = True
        if not en or b'\0' in en:
            row['check_pair'] = True


STRIDES = {'ITEM':150,'FLD_ITEM':122,'MONS':84,'SOUBI':112}
PAGES = {'FG':'objetos','KL':'enciclopédia','MW':'avisos','NP':'jornal','SS':'casos','SW':'destinos'}


def tables(db, name, a, b):
    stem = Path(name).stem
    stride = 210 if stem.startswith('W_') else STRIDES.get(stem)
    if not stride:
        return False
    if len(a)%stride or not a.startswith('名前'.encode('cp932')):
        raise ValueError(name)
    for base in range(stride,len(a),stride):
        for start,end,role in [(0,20,'name'),(20,84,'help')][:1 if stem=='MONS' else 2]:
            i = base+start
            jp = a[i:base+end].split(b'\0')[0]
            if not jp.strip():
                continue
            category = ('skill' if stem.startswith('W_') else stem.lower())+'-'+role
            en = b[i:base+end].split(b'\0')[0]
            db.add('dat:'+sha(jp),category,f'{name}@{i:#x}',f'{stem} #{base//stride} {role}',
                   (f'{name}@{i:#x}',en),unit='field')
    return True


def executable(db, a, b, offsets):
    # Data islands, not the MIPS instruction stream. Keep uncertain/debug labels separate.
    found = set(offsets)
    for m in re.finditer(rb'[^\0]{2,1024}\0',a):
        i = m.start()
        if not (0x800<=i<0x4000 or 0x81000<=i<0x83000 or i>=0x9ad00):
            continue
        try:
            s = m[0][:-1].decode('cp932')
        except UnicodeDecodeError:
            continue
        if re.search('[ぁ-ヿ一-龯！-～×]',s) and all(c.isprintable() or c in '\r\n\t　' for c in s):
            found.add(i)
    for i in sorted(found):
        screen = ('resultado' if 0xdc4<=i<=0xe64 else 'batalha' if i<0x3000 or 0x81e00<=i<0x81f00 else
                  'salvar/carregar' if 0x3500<=i<0x3800 or 0x82300<=i<0x82400 else
                  'nome' if 0x81f00<=i<0x82300 else 'menu/loja' if i<0x4000 else 'sistema')
        jp = a[i:].split(b'\0',1)[0]
        en = b[i:].split(b'\0',1)[0]
        loc = f'SEIRE.EXE@{i:#x}'
        db.add('exe:'+sha(jp or en),'exe-'+screen,loc,screen,(i,en),'slot')
        db.sources[loc] = (i,en)


def graphics(db, name, a, b):
    def asset(start,end,screen,cat='graphics'):
        raw = a[start:end]
        row = db.add('asset:'+sha(raw),cat,f'{name}@{start:#x}',screen,unit='asset')
        row['changed'] = row.get('changed',False) or raw!=b[start:end]
    if name in ('SM.','BTL/0/TP.'):
        step = 16 if name=='SM.' else 8
        for i in range(0,2048*int.from_bytes(a[:2],'little'),step):
            start = int.from_bytes(a[i:i+step//4],'little')*2048
            if not start:
                break
            end = int.from_bytes(a[i+step:i+step+step//4],'little')*2048 or len(a)
            if not start<end<=len(a):
                raise ValueError((name,i,start,end))
            asset(start,end,('cenário' if step==16 else 'batalha')+f' #{i//step}')
    elif name.endswith('.STR'):
        frames = defaultdict(list)
        for i in range(0,len(a),2048):
            if a[i:i+4]==b'\x60\x01\x01\x80':
                frames[int.from_bytes(a[i+8:i+12],'little')].append(i)
        asset(0,len(a),f'{name}: {len(frames)} quadros','video')
    else:
        label = {'LOAD':'carregamento','MC':'cartão','TITLE':'título','NAME':'nome','PRESS':'início',
                 'FUKI':'balão','UNITLOGO':'logotipo','_OBJ0':'HUD batalha','SC':'sprites'}
        screen = 'capítulo '+name[2:4] if name.startswith('T/') else label.get(name.split('/')[-1].split('.')[0],name)
        asset(0,len(a),screen)


def package(root):
    path = root/'translations/pt-BR'
    manifest = load(path/'manifest.json')
    blocks = defaultdict(set)
    for chapter in manifest['chapters']:
        for x in load(path/chapter['file'])['dialogues']:
            en = bytes.fromhex(x.get('en_raw_hex') or x['en_raw_template_hex'])
            blocks[x['block_size'],en].add(x['ptbr'])
    menus = {x['off']: x for x in load(path/manifest['menus'])['entries']} if 'menus' in manifest else {}
    # DAT field variants (items/equipment and skill/monster tables): keyed by
    # (file, absolute field offset) with the English source bytes.
    dat = {}
    for key in ('items', 'skills'):
        if key in manifest:
            for e in load(path/manifest[key])['entries']:
                dat[(e['file'],e['off'])] = e
    # M/ archive page records (newspaper/case/item/notice/dossier/destination):
    # keyed by the shared Japanese-text id; the rebuilt archive replaces the
    # whole English file on disc reads, so matching the entry is enough.
    pages = {}
    if 'pages' in manifest:
        for e in load(path/manifest['pages'])['entries']:
            pages[e['id']] = e
    codec = manifest['codec']
    glyphs = {chr(int(g['codepoint'][2:],16)):g for g in load(path/codec['glyphs'])['glyphs']}
    return load(path/'lines.json'), blocks, menus, load(path/codec['widths'])['widths'], glyphs, dat, pages


ACCENT_REV = {code: ch for ch, code in ACCENTS.items()}
# DAT fields are stored as game-code bytes: accents use the package codes and
# 0x0d is the line break. Return UTF-8 text or None for unexpected bytes.
def decode_dat(raw):
    out = []
    for b in raw:
        if b == 0:
            return None
        if b in (0x0d, 0x0a):
            out.append('\n')
        elif b in ACCENT_REV:
            out.append(ACCENT_REV[b])
        elif b < 0x20 or b >= 0x7f:
            return None
        else:
            out.append(chr(b))
    return ''.join(out)


def status(db, key, pkg):
    lines,blocks,menus,widths,glyphs,dat,pages = pkg
    errors, texts, sizes = set(),set(),[]
    matched = 0
    variants = db.variants[key]
    page_runtime = False
    if not variants and key.startswith('page:'):
        entry = pages.get(key)
        if entry:
            text = entry['ptbr']
            en_tokens = b'\x0f' * text.count('{name}')
            issues,px = audit(text.replace('{p}', 'xx'), en_tokens, 10**9, widths, glyphs)
            errors.update(issues)
            if px and max(px) > 240:
                errors.add('width')
            sizes.append(px)
            texts.add(text)
            matched = 1
            page_runtime = not errors
    for n,en in sorted(variants):
        if key.startswith('dat:'):
            file, _, off = n.rpartition('@')
            entry = dat.get((file, int(off, 16)))
            if not entry or bytes.fromhex(entry['en_raw_hex']) != en:
                continue
            text = decode_dat(bytes.fromhex(entry['pt_raw_hex']))
            if text is None:
                errors.add('encoding')
                continue
            issues,px = audit(text, b'', entry['width'], widths, glyphs)
            errors.update(issues)
            # Real field limits: 20-byte name column, 64-byte two-line help.
            limit = 100 if entry['width'] == 20 else 229
            if len(text.split('\n')) > (1 if entry['width'] == 20 else 2) or max(px or [0]) > limit:
                errors.add('width')
            sizes.append(px)
        elif key.startswith('exe:'):
            entry = menus.get(n)
            if not entry or bytes.fromhex(entry['en_raw_hex'])!=en:
                continue
            text = entry['ptbr']
            pt = bytes.fromhex(entry['pt_raw_hex'])
            if controls(en).count(b'\x0e') != pt.count(b'\x0e'):
                errors.add('value')
            if re.findall(rb'\x0c[ \x08]*',controls(en)) != re.findall(rb'\x0c[ \x08]*',pt):
                errors.add('cursor')
            if not entry['range']:
                columns = rb'[\x05\x06].'
                if re.findall(columns,controls(en),re.S)!=re.findall(columns,pt,re.S):
                    errors.add('column')
                text = re.sub(columns,b'',pt,flags=re.S).decode('ascii','replace').replace('\r','\n')
                text = re.sub(r'\x0c[ \x08]*','',text).replace('\x0e','0')
            issues,px = audit(text.replace('0','99999') if b'\x0e' in pt else text,b'',entry['slot']+100,widths,glyphs)
            errors.update(set(issues)-{'capacity'})
            sizes.append(px)
            if len(bytes.fromhex(entry['pt_raw_hex']))>=entry['slot']:
                errors.add('capacity')
        else:
            opts = blocks.get((n,en),set())
            if len(opts)>1:
                errors.add('conflict')
                db.conflicts.setdefault(key,{}).setdefault((n,en.hex()),set()).update(opts)
            if len(opts)!=1:
                continue
            text = next(iter(opts))
            issues,px = audit(text,en,n,widths,glyphs)
            errors.update(issues)
            if (key.startswith('page:') or key.startswith('ce:')) and px and max(px)>240:
                errors.add('width')
            sizes.append(px)
        texts.add(text)
        matched += 1
    if len(texts)>1:
        errors.add('variants')
    if key in lines and texts and not any(re.sub(r'(?m)^\x0c[\x08 ]*','',t.replace('\x0f','{name}').replace('\x0e','{d}').replace('{name}','o menino').replace('{p}','$').replace('{d}','0')).strip()==lines[key].strip() for t in texts):
        errors.add('subtitle-diff')
    runtime=page_runtime if (key.startswith('page:') and not db.variants[key]) else bool(variants and matched==len(variants))
    return dict(subtitle=bool(lines.get(key)), runtime=runtime,
                matched=matched, variants=len(variants), warnings=sorted(errors), widths_px=sizes,
                revision=sha(json.dumps(sorted(texts)).encode()) if texts else None)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--play',type=Path,default=ROOT/'build-linux/play')
    parser.add_argument('--work',type=Path,default=ROOT.parent/'lst-ptbr')
    parser.add_argument('--strict',action='store_true')
    parser.add_argument('--output',type=Path,default=ROOT/'build-linux/map')
    args = parser.parse_args()
    os.umask(0o077)
    out = args.output
    out.mkdir(parents=True,exist_ok=True,mode=0o700)
    play = args.play
    packages = {k:package(p) for k,p in [('work',args.work),('repo',ROOT),('play',play)]}
    indexed = {f.stem:{json.loads(line)['id'] for line in f.read_text().splitlines()}
               for f in (args.work/'work/dialogue.jsonl',args.work/'work/script_ui.jsonl')}
    extra_index = args.work/'work/dialogue_extra.jsonl'
    if extra_index.exists():
        indexed[extra_index.stem] = {json.loads(line)['id'] for line in extra_index.read_text().splitlines() if line.strip()}
    jp = load(play/'generated/disc.json')['files']
    en = load(play/'generated/english/disc.json')['files']
    db = Series()
    files = {name:dict(kind='extra-en',size=en[name][1]) for name in en.keys()-jp.keys()}
    for name in jp.keys()-en.keys():
        files[name] = dict(kind='extra-jp',size=jp.pop(name)[1])
    with (play/'original.iso').open('rb') as ji,(play/'generated/english/disc.iso').open('rb') as ei:
        for name,(l,n) in sorted(jp.items()):
            ji.seek(l*2048)
            ei.seek(en[name][0]*2048)
            a,b = ji.read(n),ei.read(en[name][1])
            if len(a)!=n or len(b)!=en[name][1]:
                raise ValueError('Truncated '+name)
            if name.startswith('S/') or name=='SB.':
                kind = 'A2'
                scripts(db,name,a,b)
            elif name.startswith('M/'):
                kind = 'pages'
                for m in re.finditer(rb'(?ms)^:(\d+)\r?\n(.*?)^={4,}',a):
                    db.add('page:'+sha(m[2].rstrip()),kind,f'{name}@{m.start():#x}',PAGES[name[2:4]]+' '+m[1].decode(),unit='page')
            elif name.endswith('.DAT') and tables(db,name,a,b):
                kind = 'tables'
            elif name=='SEIRE.EXE':
                kind = 'slots'
                executable(db,a,b,set().union(*(p[2] for p in packages.values())))
            elif name.endswith(('.TIM','.STR','.SAF')) or name in ('SC.','SM.','BTL/0/TP.'):
                kind = 'media'
                graphics(db,name,a,b)
            elif name in ('FONT/CODE.TBL','FONT/FNT.'):
                kind = 'codec'
            else:
                kind = 'other-review' if a!=b else 'other-unchanged'
            files[name] = dict(kind=kind,changed=a!=b,size=n,sha256=sha(a))
    summary = defaultdict(Counter)
    evidence = load(out/'reviews.json') if (out/'reviews.json').exists() else {}
    probe = play/'test-profile/visible.tsv'
    ram = dict(line.split('\t') for line in probe.read_text().splitlines()) if probe.exists() else {}
    _,blocks,menus,_,_,_,_ = packages['play']
    for key,row in db.rows.items():
        stats = summary[row['category']]
        stats['ids'] += 1
        stats['occurrences'] += len(row['locations'])
        row['indexes'] = [k for k,v in indexed.items() if key in v]
        if row['unit']=='text' and not row['indexes']:
            stats['outside_indexes'] += 1
        row['packages'] = {k:status(db,key,p) for k,p in packages.items()}
        for k,v in row['packages'].items():
            stats[k+'_subtitle'] += v['subtitle']
            stats[k+'_runtime'] += v['runtime']
            stats[k+'_warnings'] += bool(v['warnings'])
        play_state = row['packages']['play']
        row['ram_matches'] = []
        for loc in row['locations']:
            expected = None
            if loc in db.sources:
                n,en_raw = db.sources[loc]
                if row['unit']=='slot' and n in menus:
                    expected = menus[n]['pt_raw_hex']
                elif row['unit']=='text' and len(opts:=blocks.get((n,en_raw),set()))==1:
                    raw,_ = encode(next(iter(opts)).replace('{name}','\x0f'))
                    expected = raw.hex() if raw else None
                if expected and ram.get(loc)==expected:
                    row['ram_matches'].append(loc)
                elif expected and ram:
                    row.setdefault('ram_misses',[]).append(loc)
            ev = evidence.get(loc,{})
            if (ev and loc in row['ram_matches'] and play_state['runtime'] and not play_state['warnings'] and ev['revision']==play_state['revision']
                    and ev['id']==key and sha((out/ev['image']).read_bytes())==ev['sha256']):
                row['tested'].append(loc)
        stats['ram_matches'] += len(row['ram_matches'])
        stats['ram_misses'] += len(row.get('ram_misses',[]))
        stats['tested_locations'] += len(row['tested'])
        row['pending'] = []
        if row['unit']=='text' and not row['indexes']:
            row['pending'].append('outside-index')
        if row.get('check_pair'):
            row['pending'].append('check-pair')
        if row['unit']=='asset':
            row['pending'].append('inspect-media')
        elif not play_state['runtime']:
            row['pending'].append('check-runtime')
        if len(row['tested'])!=len(row['locations']):
            row['pending'].append('visual-and-language-review')
        if row['category']=='video' and key==evidence.get('video',{}).get('id') and sha((out/'video.png').read_bytes())==evidence['video']['sha256']:
            row['exempt']='BANDAI: logo only, contact sheet reviewed'
            row['pending']=[]
            stats['exempt']+=1
        stats['pending'] += bool(row['pending'])
    report = dict(play=str(play),categories=summary, files=files, unmapped={k:sorted(v-db.rows.keys()) for k,v in indexed.items()},
                  orphan_subtitles={k:sorted(v[0].keys()-db.rows.keys()) for k,v in packages.items()})
    (out/'summary.json').write_text(json.dumps(report,ensure_ascii=False,indent=2)+'\n')
    conflicts = {key: dict(category=db.rows[key]['category'],
                           occurrences=len(db.rows[key]['locations']),
                           pairs=[dict(size=n, en_hex=en,
                                       en_preview=''.join(c for c in bytes.fromhex(en).decode('latin-1','replace')
                                                          if not ('\x00'<=c<='\x1f')).strip(),
                                       options=sorted(opts))
                                  for (n,en),opts in sorted(pairs.items())])
                 for key,pairs in sorted(db.conflicts.items())}
    (out/'conflicts.json').write_text(json.dumps(conflicts,ensure_ascii=False,indent=1)+'\n')
    cov = coverage(db)
    cov['definitions'] = {
        'id': 'uma string única do jogo (hash do conteúdo japonês); cópias em outros arquivos não criam IDs novos',
        'translated_ids': 'IDs com substituição não ambígua em pelo menos uma cópia de pacote (lotes do clone, menus do jogo, starter repo); não comprova leitura na tela',
        'tested_ids': 'IDs com captura em jogo aprovada (reviews.json), revisão de redação incluída',
        'conflict_ids': 'IDs com traduções diferentes para o mesmo bloco inglês; não contam como traduzidos',
        'outside_index_ids': 'IDs de texto fora dos lotes de tradução em andamento',
        'imagens-cenas': 'recursos de arte: fila de inspeção, não unidades de texto; sem percentual',
        'overall_text': 'percentual global apenas sobre unidades de texto (exclui imagens-cenas)'}
    (out/'coverage.json').write_text(json.dumps(cov,ensure_ascii=False,indent=2)+'\n')
    with (out/'inventory.jsonl').open('w') as fp:
        for k in sorted(db.rows):
            print(json.dumps(db.rows[k],ensure_ascii=False),file=fp)
    print('category ids work_runtime play_runtime tested_locations pending')
    for k,v in sorted(summary.items()):
        print(k, v['ids'],v['work_runtime'],v['play_runtime'],v['tested_locations'],v['pending'])
    print(len(files),'files;',len(db.rows),'IDs (mixed units, not a translation percentage)')
    if args.strict and (any(v['pending'] for v in summary.values()) or any(report['unmapped'].values()) or any(report['orphan_subtitles'].values())):
        raise SystemExit(1)


if __name__=='__main__':
    main()
