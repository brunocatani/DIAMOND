"""Import the current Maker's physical Glock sound cues; preserve authoring choices."""
import json
import sys
import time
from pathlib import Path

ROOT=Path(__file__).resolve().parents[1]
MAKER=ROOT.parents[2]/'personal_devtools/reload_maker_v2'
sys.path.insert(0,str(MAKER/'mcp'))
from server import command
OUT=MAKER/'local/sound-research/diamond-import';OUT.mkdir(parents=True,exist_ok=True)

def edit(method,**params):
    for attempt in range(5):
        try:return command(method,params,command('state')['revision'])
        except RuntimeError as error:
            if 'Stale document revision' not in str(error) or attempt==4:raise

def ready():
    end=time.monotonic()+60
    while time.monotonic()<end:
        s=command('state')
        if not s['busy']:
            if s['lastError']:raise RuntimeError(s['lastError'])
            return s
        time.sleep(.05)
    raise RuntimeError('Maker source did not finish loading')

original=ready()['project'];backup=OUT/'original.project.json';edit('save_project',path=str(backup));original_bytes=backup.read_bytes()
try:
    edit('testbed',name='glock');s=ready();canonical=s['project'];saved=OUT/'glock.project.json';edit('save_project',path=str(saved));glock_bytes=saved.read_bytes()
    edit('workspace',index=6);ready()
    profiles=[]
    try:
        slot=next(s for s in command('state')['slots'] if s['name']=='Magazine')
        for choice in slot['choices']:
            edit('configure',slot=slot['key'],mod=choice['id']);ready()
            exported=edit('export',kind='sounds');profile=json.loads(Path(exported['path']).read_text(encoding='utf-8'))
            assert profile['magazine'].lower()==choice['record'].lower()
            assert all(any(c['id']==key and c['enabled'] for c in profile['cues']) for key in ['pull','forward','mag-out','mag-seat','dry'])
            profiles.append(profile)
        current=OUT/'glock-working.project.json';edit('save_project',path=str(current))
        saved_sounds=json.loads(current.read_text(encoding='utf-8'))['soundProfiles']
    finally:
        restored=json.loads(glock_bytes)
        if 'saved_sounds' in locals():restored['soundProfiles']=saved_sounds
        saved.write_text(json.dumps(restored,indent=2),encoding='utf-8');edit('open_project',path=str(saved));ready();edit('save_project',path=canonical)
    path=ROOT/'data/GlockSounds.json';path.write_text(json.dumps({'format':'diamond-sound-pack','version':1,'profiles':profiles},indent=2)+'\n',encoding='utf-8')
    print('Imported',len(profiles),'Glock magazine sound profiles to',path)
finally:
    restored=json.loads(original_bytes)
    if original==locals().get('canonical') and 'saved_sounds' in locals():restored['soundProfiles']=saved_sounds
    backup.write_text(json.dumps(restored,indent=2),encoding='utf-8');edit('open_project',path=str(backup));ready();edit('save_project',path=original)
