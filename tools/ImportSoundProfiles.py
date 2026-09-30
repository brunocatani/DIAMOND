"""Export Maker-authored physical sounds for the selected DIAMOND testbeds."""
import argparse
import json
import sys
import time
from pathlib import Path

ROOT=Path(__file__).resolve().parents[1]
MAKER=ROOT.parents[2]/'personal_devtools/reload_maker_v2'
sys.path.insert(0,str(MAKER/'mcp'))
from server import command
OUT=MAKER/'local/rifle-sounds/diamond-import';OUT.mkdir(parents=True,exist_ok=True)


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


def main(names):
    original=Path(ready()['project']);edit('save_project',path=str(original))
    original_bytes=original.read_bytes();original_sounds=None;outputs={}
    try:
        for name in names:
            edit('testbed',name=name.lower());s=ready();canonical=Path(s['project'])
            edit('save_project',path=str(canonical));saved=canonical.read_bytes()
            snapshot=OUT/(name+'.project.json');snapshot.write_bytes(saved)
            saved_sounds=None
            try:
                edit('save_project',path=str(snapshot));edit('workspace',index=6);ready()
                source=json.loads((ROOT/'data'/(name+'.json')).read_text(encoding='utf-8'))
                magazines=json.loads((ROOT/'data'/(name+'Magazines.json')).read_text(encoding='utf-8'))
                expected={m['record'].lower() for m in magazines['magazines']}
                slot=next(s for s in command('state')['slots'] if s['name']=='Magazine')
                choices=[c for c in slot['choices'] if c['record'].lower() in expected]
                if {c['record'].lower() for c in choices}!=expected:raise RuntimeError(name+': Maker magazine catalog differs from DIAMOND')
                profiles=[]
                for choice in choices:
                    edit('configure',slot=slot['key'],mod=choice['id']);ready()
                    exported=edit('export',kind='sounds');profile=json.loads(Path(exported['path']).read_text(encoding='utf-8'))
                    if profile['weapon'].lower()!=source['weapon'].lower() or profile['magazine'].lower()!=choice['record'].lower():
                        raise RuntimeError(name+': exported sound identity mismatch')
                    profiles.append(profile)
                edit('save_project',path=str(snapshot))
                saved_sounds=json.loads(snapshot.read_text(encoding='utf-8'))['soundProfiles']
                outputs[name]={'format':'diamond-sound-pack','version':1,'profiles':profiles}
            finally:
                restored=json.loads(saved)
                if saved_sounds is not None:restored['soundProfiles']=saved_sounds
                snapshot.write_text(json.dumps(restored,indent=2),encoding='utf-8')
                edit('open_project',path=str(snapshot));ready();edit('save_project',path=str(canonical))
                if canonical==original:original_sounds=saved_sounds
        for name,pack in outputs.items():
            path=ROOT/'data'/(name+'Sounds.json');path.write_text(json.dumps(pack,indent=2)+'\n',encoding='utf-8')
            print('Imported',len(pack['profiles']),name,'magazine sound profiles',flush=True)
    finally:
        restored=json.loads(original_bytes)
        if original_sounds is not None:restored['soundProfiles']=original_sounds
        snapshot=OUT/'original.project.json';snapshot.write_text(json.dumps(restored,indent=2),encoding='utf-8')
        edit('open_project',path=str(snapshot));ready();edit('save_project',path=str(original))


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--weapon',action='append',choices=['Glock','RU556','M1A','Timberwolf'])
    main(parser.parse_args().weapon or ['Glock','RU556','M1A','Timberwolf'])
