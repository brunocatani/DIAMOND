"""Update only operating finger records from fresh Maker simulation exports.

Input: JSON mapping runtime pack names to lists of frozen simulation paths.
All mechanism curves, admission selectors, magazines and source paths survive.
"""
import argparse
from pathlib import Path
from ImportWeapons import ROOT, read, write, operating_fingers


def model_key(model):
    return model.lower().replace('\\', '/').removeprefix('meshes/')


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('manifest', type=Path)
    args = parser.parse_args()
    pending = []
    for name, snapshots in read(args.manifest).items():
        assert name in {'RU556','M1A','Timberwolf','L118A2','Thanatos','MK18','MK18Empire',
                        'SREPService','SREPHoneyBadger','SREPAR10','SREPXM16E1'}
        path = ROOT/'data'/(name+'.json'); pack = read(path); shapes = {}
        for snapshot in snapshots:
            sim = read(Path(snapshot)); recipe = sim['sourceRecipe']
            assert recipe['source']['weaponRecord'].lower() == pack['weapon'].lower()
            model = model_key(recipe['tracks'][sim['slideTrack']]['anchor']['model'])
            fingers = operating_fingers(sim)
            assert model not in shapes or shapes[model] == fingers, (name, model, 'ambiguous finger sources')
            shapes[model] = fingers
        for profile in pack['profiles']:
            model = model_key(profile['tracks'][profile['slideTrack']]['model'])
            assert model in shapes, (name, model, 'missing current Maker export')
            profile['operatingFingers'] = shapes[model]
        pending.append((path, pack))
    for path, pack in pending:
        write(path, pack)
        print(path.stem, len(pack['profiles']), 'variants with both finger chains', flush=True)


if __name__ == '__main__':
    main()
