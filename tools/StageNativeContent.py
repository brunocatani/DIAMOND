"""Stage the existing validated data as independent native-form content packs.

This compatibility format preserves DIAMOND.esp identities. It does not allocate
new objects or substitute for the generated-object pack export in Reload Maker.
"""
import argparse
import hashlib
import json
from pathlib import Path
import shutil

TEMPLATES={'ar15':'rifle.ar15-detachable.v1',
           'm1a':'rifle.operating-handle-rocking.v1',
           'reciprocating-bolt':'rifle.reciprocating-detachable.v1',
           'manual-bolt-action':'sniper.manual-bolt-detachable.v1'}


def normalized(value):
    return value.replace('\\','/').lower()


def stage(source, destination):
    locations=json.loads((source/'GrabLocations.json').read_text())
    count=0
    for file in sorted(source.glob('*.json')):
        data=json.loads(file.read_text())
        if data.get('format') not in ('diamond-weapon-pack','reload-maker-glock-slide-pack'):
            continue
        identity='builtin.'+file.stem.lower()
        root=destination/identity
        root.mkdir(parents=True,exist_ok=True)
        files={}
        for kind,suffix in [('profiles',''),('magazines','Magazines'),('sounds','Sounds')]:
            original=source/(file.stem+suffix+'.json')
            target=root/(kind+'.json')
            shutil.copy2(original,target)
            files[target.name]=hashlib.sha256(target.read_bytes()).hexdigest()
        inputs=set()
        for profile in data['profiles']:
            track=profile['tracks'][profile['slideTrack']]
            anchor=track.get('anchor',track)
            inputs.add((normalized(anchor['model']),normalized(anchor.get('path',anchor.get('sourcePath','Weapon/'+anchor['name']))),anchor['name']))
        points=[point for point in locations['locations'] if normalized(point['weapon'])==normalized(data['weapon']) and
                (normalized(point['sourceModel']),normalized(point['sourcePath']),point['sourceName']) in inputs]
        target=root/'grabs.json'
        target.write_text(json.dumps(dict(format=locations['format'],version=locations['version'],locations=points),separators=(',',':'))+'\n')
        files[target.name]=hashlib.sha256(target.read_bytes()).hexdigest()
        template=TEMPLATES[data['mechanism']] if 'mechanism' in data else 'pistol.slide-detachable.v1'
        manifest=dict(format='diamond-native-content-pack',version=1,id=identity,files=files,
                      weapons=[dict(template=template,profiles='profiles.json',magazines='magazines.json',sounds='sounds.json',grabs='grabs.json')])
        (root/'manifest.json').write_text(json.dumps(manifest,indent=2)+'\n')
        count+=1
    return count


if __name__=='__main__':
    parser=argparse.ArgumentParser()
    parser.add_argument('--source',type=Path,required=True)
    parser.add_argument('--destination',type=Path,required=True)
    args=parser.parse_args()
    print('Staged',stage(args.source,args.destination),'native-form packs')
