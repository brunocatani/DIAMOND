"""Import validated L118A2/Thanatos Maker snapshots and nif_mcp GLB exports.

Usage: python ImportNewRifles.py <Maker validated directory> <asset work directory>
The asset directory must contain exports/{l118,thanatos}-{standard,extended,quick}.glb.
NIF conversion and plugin serialization are separate MCP operations.
"""
import argparse
import hashlib
from pathlib import Path
import numpy as np
from ImportWeapons import ROOT, METRES, read, write, matrix, pose, geometry, save_glb, hulls, operating_fingers


def live_matrix(value):
    return matrix([*value['translate'], *value['rotation'], *value['scale']])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('snapshots', type=Path)
    parser.add_argument('work', type=Path)
    args = parser.parse_args()
    jobs, inputs = [], {}
    next_form = 0x82a  # Existing 000800..000829 world magazine identities stay unchanged.
    for family, ids, standard, receivers, meshes in (
        ('L118A2', ['00000f', '000012'], '000001', ['000001', '000009', '00000a', '00000b'], ['l118-standard', 'l118-extended']),
        ('Thanatos', ['000588', '000589'], '000592', [f'{i:06x}' for i in range(0x58a, 0x593)], ['thanatos-standard', 'thanatos-quick']),
    ):
        pack, magazines, sounds = None, [], []
        for local_id, mesh in zip(ids, meshes):
            stem = f'{family}-{local_id}'
            paths = [args.snapshots / (stem + suffix) for suffix in ('-simulation.json', '-reload_bundle.json', '-native-seat.json')]
            sim, bundle, live = [read(p) for p in paths]
            recipe = sim['sourceRecipe']; tracks = recipe['tracks']; src = recipe['source']
            weapon = bundle['weaponRecord']; plugin = weapon.split(':')[0]
            record = f'{plugin}:{local_id}'
            model = next(m['model'] for m in src['mods'] if m['record'] == record)
            assert recipe == bundle['recipe']
            if pack is None:
                pack = {'format': 'diamond-weapon-pack', 'version': 1, 'weapon': weapon,
                        'standardReceiver': f'{plugin}:{standard}', 'mechanism': sim['mechanismProfile'],
                        'slots': [{'name': 'Receiver', 'records': [f'{plugin}:{r}' for r in receivers]},
                                  {'name': 'Magazine', 'records': [f'{plugin}:{r}' for r in ids]}], 'profiles': []}
                if family == 'Thanatos':
                    # Source modcol_DiaM107_Magazines_Large chooses 000588/000589;
                    # the live game keeps this nonphysical selector as well.
                    pack['magazineCollections'] = [f'{plugin}:00067b']
            rail = sim['magazineInteraction']; full = tracks[rail['fullTrack']]
            grips = {g['pose']['hand']: g['pose'] for g in bundle['grips'] if g['pose']['placement']['ownerRecord'] == record}
            assert set(grips) == {'left', 'right'}
            for hand in grips.values():
                assert hand['fingerLocalTransformMask'] == 32767
            conversion = np.eye(4)
            if family == 'Thanatos':
                # Freeze both transforms from the SAME native frame. The mesh
                # and wrists must share the carrier origin used by extraction.
                carrier = next(p for p in live['parts'] if p['kind'] == 'animated-part' and p['name'] == 'WeaponMagazine')
                installed = next(p for p in live['parts'] if p['kind'] == 'installed-part' and p['ownerRecord'] == record)
                conversion = np.linalg.inv(live_matrix(carrier['world'])) @ live_matrix(installed['world'])
                assert np.linalg.norm(conversion[:3, 3]) < 10
            glb_conversion = conversion.copy(); glb_conversion[:3, 3] *= METRES
            parts = [{'name': t['anchor']['name'], 'pose': t['poses'][0]} for t in tracks
                     if t['anchor']['name'].startswith('WeaponMagazine') and min(t['poses'][0][7:]) > 1e-5]
            capacity = sim['ammunitionConfiguration']['capacity']
            entry = {'record': record, 'model': model, 'capacity': capacity, 'rail': rail,
                     'seat': full['poses'][0], 'fullName': 'WeaponMagazine', 'emptyName': 'WeaponMagazine',
                     'grip': grips['left'], 'rightGrip': grips['right'], 'parts': parts,
                     'motion': [{'progress': s['progress'], 'pose': pose(matrix(s['deltaInWeapon']))} for s in rail.get('motionSamples', [])],
                     'sourceRecipeId': recipe['id'], 'worldFull': f'DIAMOND.esp:{next_form:06x}',
                     'worldEmpty': f'DIAMOND.esp:{next_form+1:06x}', 'emptyHidePrefix': ''}
            if family == 'L118A2':
                entry['emptyHideNodes'] = ['MagHelperNode', 'WeaponMagazineChild1']
            else:
                entry['modelInMagazine'] = pose(conversion)
            magazines.append(entry)
            source_path = args.work / 'exports' / f'{mesh}.glb'
            for path in [*paths, source_path]:
                inputs[str(path)] = hashlib.sha256(path.read_bytes()).hexdigest()
            for loaded in (True, False):
                name = f'{family}{local_id.upper()}{"Full" if loaded else "Empty"}'
                doc, binary, clouds, hidden = geometry(model, recipe, rail, not loaded,
                    source_path=source_path, manual_magazine=family == 'L118A2', model_in_magazine=glb_conversion)
                save_glb(args.work / 'exports' / f'{name}.glb', doc, binary)
                collision, points = hulls(clouds, capacity, loaded, 'Timberwolf' if family == 'L118A2' else family)
                if family == 'Thanatos':
                    # Initial physics tuning, not a measured source property.
                    collision['mass'] = .35 + (.115 * capacity if loaded else 0)
                write(ROOT / 'assets/collision' / f'{name}.json', collision)
                jobs.append({'name': name, 'form': next_form + (0 if loaded else 1), 'model': model,
                             'record': record, 'family': family, 'capacity': capacity, 'full': loaded,
                             'mass': collision['mass'], 'minimum': points.min(0).tolist(), 'maximum': points.max(0).tolist(),
                             'triangles': sum(len(idx) for _, _, idx, _ in clouds), 'hidden': hidden,
                             'sourceRecipe': recipe['id'], 'modelInMagazine': pose(conversion),
                             'materials': sorted({n['extras']['Material Path'] for n in doc['nodes'] if 'mesh' in n})})
            next_form += 2
            bolt = sim['boltMotion']; indices = [t['track'] for t in sim['slideTracks']]
            first, last = sim['openFrame'], sim['closedFrame']
            variant = {'magazine': record, 'recipeId': recipe['id'], 'animation': src['animation'],
                       'animationSha256': src['animationSha256'], 'duration': recipe['duration'] * (last-first)/(recipe['frames']-1),
                       'slideTrack': indices.index(sim['slideTrack']), 'boltTrack': indices.index(sim.get('boltTrack', sim['slideTrack'])),
                       'tracks': []}
            for index in indices:
                source = tracks[index]
                track = {'name': source['anchor']['name'], 'model': source['anchor']['model'], 'poses': source['poses'][first:last+1]}
                if not sim['springReturn']:
                    cycle = next(t for t in bolt['tracks'] if t['track'] == index)
                    track.update(opening=[pose(matrix(p)) for p in cycle['poses'][bolt['firstFrame']:bolt['rearFrame']+1]],
                                 closing=[pose(matrix(p)) for p in reversed(cycle['poses'][bolt['rearFrame']:bolt['lastFrame']+1])],
                                 firedRest=pose(matrix(cycle['firedRest'])))
                variant['tracks'].append(track)
            if not sim['springReturn']:
                for key in ('openingProgress', 'inputAxis', 'inputTravel', 'ejectProgress'):
                    variant[key] = bolt[key]
                variant['closingProgress'] = [1-p for p in reversed(bolt['closingProgress'])]
            else:
                variant.update(fireCycle=[pose(matrix(p)) for p in bolt['poses']], fireOpen=bolt['openSample'], fireDuration=bolt['duration'])
            variant['operatingFingers']=operating_fingers(sim)
            pack['profiles'].append(variant)
            sounds.append(sim['sounds'])
        write(ROOT / 'data' / f'{family}.json', pack)
        write(ROOT / 'data' / f'{family}Magazines.json', {'format': 'diamond-magazine-profiles', 'version': 2, 'weapon': pack['weapon'], 'magazines': magazines})
        write(ROOT / 'data' / f'{family}Sounds.json', {'format': 'diamond-sound-pack', 'version': 1, 'profiles': sounds})
        print(f'{family}: {len(pack["profiles"])} complete magazine variants', flush=True)
    write(args.work / 'asset-jobs.json', jobs)
    write(args.work / 'source-manifest.json', {'inputsSha256': inputs, 'jobs': jobs})


if __name__ == '__main__':
    main()
