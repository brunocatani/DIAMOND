"""Import the editor's tested rails and saved hand poses without editing them.

Run while Reload Maker V2 is open on the Glock. The current project is restored
even if a capture fails. Output stays in DIAMOND until its validated build.
"""
import json
from pathlib import Path
import sys
import time

ROOT = Path(__file__).resolve().parents[1]
MAKER = Path('F:/fo4dev/personal_devtools/reload_maker_v2')
sys.path.insert(0, str(MAKER / 'mcp'))
from server import command


def ready():
    for _ in range(2400):
        state = command('state')
        if not state['busy']:
            if state['lastError']:
                raise RuntimeError(state['lastError'])
            return state
        time.sleep(.05)
    raise RuntimeError('Editor capture did not finish')


def edit(method, params):
    return command(method, params, ready()['revision'])


def main():
    initial = ready()
    original = initial['project']
    snapshot = MAKER / 'local/diamond-magazine-import-before.project.json'
    edit('save_project', {'path': str(snapshot)})
    slot = next(s for s in initial['slots'] if s['name'] == 'Magazine')
    result = {'format': 'diamond-magazine-profiles', 'version': 1,
              'weapon': 'Glock19x.esp:000f9b', 'magazines': []}
    try:
        edit('workspace', {'index': 5})
        for choice in slot['choices']:
            if next(s for s in ready()['slots'] if s['key']==slot['key'])['selected'] != choice['id']:
                edit('configure', {'slot': slot['key'], 'mod': choice['id']})
            state = ready()
            simulation = command('simulation_state')
            if not simulation['active'] or simulation['error'] or simulation['magazine']['error']:
                raise RuntimeError('Invalid magazine simulation')
            # Resolve the CURRENT assignment/default, never a previous named export.
            bundle_path = edit('export', {'kind': 'reload_bundle'})['path']
            bundle = json.loads(Path(bundle_path).read_text(encoding='utf-8'))
            if bundle['weaponRecord'] != result['weapon']:
                raise RuntimeError('Open the authored Glock project before importing')
            bindings = {b['ownerRecord']: b for b in bundle['magazineGrabBindings']}
            grips = {g['pose']['id']: g['pose'] for g in bundle['grips']}
            binding = bindings.get(choice['record'])
            if not binding or binding['gripId'] != simulation['magazineGrip']['id']:
                raise RuntimeError('No current saved hand fit for '+choice['record'])
            exported = edit('export', {'kind': 'simulation'})
            source = json.loads(Path(exported['path']).read_text(encoding='utf-8'))
            rail = source['magazineInteraction']
            tracks = source['sourceRecipe']['tracks']
            full = tracks[rail['fullTrack']]
            empty = tracks[rail['emptyTrack']]
            grip = grips[bindings[choice['record']]['gripId']]
            if grip['placement']['ownerRecord'] != choice['record']:
                raise RuntimeError('Grip record mismatch')
            entry = {'record': choice['record'], 'model': choice['model'],
                     'capacity': simulation['ammunition']['capacity'], 'rail': rail,
                     'seat': full['poses'][0], 'fullName': full['anchor']['name'],
                     'emptyName': empty['anchor']['name'], 'grip': grip,
                     'parts': [{'name': t['anchor']['name'], 'pose': t['poses'][0]}
                               for t in tracks if t['anchor']['record'] == choice['record']
                               and (t['anchor']['path'] == full['anchor']['path']
                                    or t['anchor']['path'].startswith(full['anchor']['path'] + '/'))],
                     'sourceRecipeId': source['sourceRecipe']['id']}
            result['magazines'].append(entry)
            print('Captured', choice['name'], entry['capacity'], flush=True)
        if len(result['magazines']) != 7:
            raise RuntimeError('Expected all seven authored Glock magazines')
        out = ROOT / 'data/GlockMagazines.json'
        staging = out.with_suffix('.pending')
        staging.write_text(json.dumps(result, separators=(',', ':'), allow_nan=False), encoding='utf-8')
        staging.replace(out)
    finally:
        command('open_project', {'path': str(snapshot)}, command('state')['revision'])
        ready()
        if original:
            edit('save_project', {'path': original})


if __name__ == '__main__':
    main()
