"""Freeze the existing authored testbeds into Maker's editable pack projects.

This development conversion reads JSON/YAML and copies finished NIFs. Native
asset validation and pack publication belong to Maker's product exporter.
"""
import argparse
import copy
import hashlib
import json
from pathlib import Path
import re
import shutil
import yaml

ROOT = Path(__file__).resolve().parents[1]
TEMPLATES = {'ar15': 'rifle.ar15-detachable.v1', 'm1a': 'rifle.operating-handle-rocking.v1',
             'reciprocating-bolt': 'rifle.reciprocating-detachable.v1',
             'manual-bolt-action': 'sniper.manual-bolt-detachable.v1'}


def read(path):
    return json.loads(path.read_text(encoding='utf-8'))


def write(path, data):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(data, indent=2, allow_nan=False)+'\n', encoding='utf-8')


def digest(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def prepare(destination):
    destination = destination.resolve()
    if destination.exists():
        raise ValueError('Choose a new project root to preserve existing authoring')
    forms = {}
    for path in (ROOT/'assets/plugin/DIAMOND_spriggit/MiscItems').glob('*.yaml'):
        record = yaml.safe_load(path.read_text())
        local, plugin = record['FormKey'].split(':')
        forms[f'{plugin}:{local}'.lower()] = record
    locations = read(ROOT/'data/GrabLocations.json')
    projects = []
    for file in sorted((ROOT/'data').glob('*.json')):
        profile = read(file)
        if profile.get('format') not in ('diamond-weapon-pack', 'reload-maker-glock-slide-pack'):
            continue
        pack_id = 'testbed.'+file.stem.lower()
        plugin, local = profile['weapon'].lower().split(':')
        folder = destination/plugin/local/file.stem
        magazine_doc = read(ROOT/'data'/f'{file.stem}Magazines.json')
        magazines = copy.deepcopy(magazine_doc)
        sounds = read(ROOT/'data'/f'{file.stem}Sounds.json')
        normalized = lambda value: value.replace('\\', '/').lower()
        sources = set()
        for variant in profile['profiles']:
            track = variant['tracks'][variant['slideTrack']]
            anchor = track.get('anchor', track)
            sources.add((normalized(anchor['model']), normalized(anchor.get('path', anchor.get('sourcePath', 'Weapon/'+anchor['name']))), anchor['name']))
        grabs = {**locations, 'locations': [p for p in locations['locations']
            if p['weapon'].lower() == profile['weapon'].lower() and
            (normalized(p['sourceModel']), normalized(p['sourcePath']), p['sourceName']) in sources]}
        objects, assignments = [], []
        for magazine in magazines['magazines']:
            record = magazine['record'].lower()
            logical = pack_id+'/magazine/'+record.replace(':', '/')
            assignment = dict(record=record)
            for kind in ('Full', 'Empty'):
                # The original Glock authoring document has capacity labels;
                # resolve its explicit prepared asset once, not at runtime.
                if magazine_doc['version'] == 1:
                    candidates = [value for value in forms.values()
                                  if value['EditorID'] == f'DiamondGlock{magazine["capacity"]}{kind}']
                    if len(candidates) != 1:raise ValueError('Missing unique authored Glock object')
                    native = candidates[0]
                else:
                    native = forms[magazine['world'+kind].lower()]
                source = ROOT/'assets/package/Meshes'/native['Model']['File'].replace('\\', '/')
                target = folder/'models'/(digest(source)+'.nif')
                target.parent.mkdir(parents=True, exist_ok=True)
                if not target.exists():shutil.copy2(source, target)
                key = logical+'/'+kind.lower();assignment[kind.lower()] = key
                bounds = [int(v.strip()) for side in ('First', 'Second') for v in native['ObjectBounds'][side].split(',')]
                objects.append(dict(id=key, name=native['Name']['Value'], bounds=bounds,
                    weight=native['Weight'], value=native['Value'],
                    source=dict(path=target.relative_to(folder).as_posix(), sha256=digest(target))))
            assignments.append(assignment)
            magazine.pop('worldFull', None);magazine.pop('worldEmpty', None)
            magazine.setdefault('emptyHidePrefix', 'WeaponMagazineChild' if magazine['rail'].get('sharedBody') else '')
            magazine.setdefault('motion', [])
        magazines['version'] = 3
        weapon = dict(record=profile['weapon'], name=file.stem,
            template=TEMPLATES.get(profile.get('mechanism'), 'pistol.slide-detachable.v1'), magazineObjects=assignments)
        for kind, document in [('profiles', profile), ('magazines', magazines), ('sounds', sounds), ('grabs', grabs)]:
            path = folder/'authoring'/(kind+'.json');write(path, document)
            weapon[kind] = dict(path=path.relative_to(folder).as_posix(), sha256=digest(path))
        dependencies = set()
        def collect(value):
            if isinstance(value, str) and re.fullmatch(r'[^:/\\]+\.(esp|esm|esl):[0-9a-fA-F]{6}', value, re.I):
                dependencies.add(value.split(':')[0])
            elif isinstance(value, dict):
                for key, child in value.items():
                    if key != 'sourceOverride':collect(child)
            elif isinstance(value, list):
                for child in value:collect(child)
        for document in (profile, magazines, sounds, grabs):collect(document)
        if profile.get('sourceOverride', {}).get('present'):
            dependencies.add(profile['sourceOverride']['marker'].split(':')[0])
        requirements = dict(plugins=sorted(dependencies, key=str.lower))
        requirements['animations'] = sorted({(v.get('source', v)['animation'], v.get('source', v)['animationSha256']) for v in profile['profiles']})
        output = folder/'pack.project.json'
        write(output, dict(format='reload-maker-pack-project', version=1, id=pack_id, name=file.stem,
            revision=1, requirements=requirements, weapons=[weapon], objects=objects))
        projects.append(dict(path=str(output), name=file.stem, variants=len(profile['profiles']), magazines=len(magazines['magazines'])))
    write(destination/'projects.json', projects)
    print(json.dumps(dict(ok=True, projects=projects)))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output', type=Path, required=True)
    prepare(parser.parse_args().output)
