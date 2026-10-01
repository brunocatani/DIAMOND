"""Import frozen SREP Maker captures and nif_mcp GLBs; never edit the source mod.

NIF serialization, Havok conversion and ESP serialization are separate MCP steps.
The manifest records exact input hashes, and existing world form IDs are retained.
"""
import argparse
import hashlib
import json
from pathlib import Path
import numpy as np
from ImportWeapons import ROOT, METRES, read, write, matrix, pose, geometry, save_glb, hulls, operating_fingers
from ImportNewRifles import live_matrix


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('source', type=Path, help='Frozen SREP evidence, catalog and source GLBs')
    parser.add_argument('work', type=Path)
    args = parser.parse_args()
    catalog = read(args.source/'catalog.json')
    snapshots = args.source/'validated'
    exports = args.work/'exports'
    exports.mkdir(parents=True, exist_ok=True)
    next_form = 0x8c6
    jobs, forms, inputs = [], [], {}
    locations = read(ROOT/'data/GrabLocations.json')['locations']
    locations = [g for g in locations if not g['weapon'].lower().startswith('1cas_servicerifle.esp:')]
    hashes = {}

    def tracked(path):
        inputs[str(path)] = hashlib.sha256(path.read_bytes()).hexdigest()
        return read(path)

    for family, title in [('service','SREPService'),('honeybadger','SREPHoneyBadger'),('ar10','SREPAR10'),('xm16e1','SREPXM16E1')]:
        entry = catalog[family]
        pack = {'format':'diamond-weapon-pack','version':1,'weapon':entry['weapon'],
                'standardReceiver':entry['receivers'][0]['record'], 'strictReceiver':family!='honeybadger',
                'mechanism':entry['mechanism'], 'manualBoltFromReload':entry['mechanism']=='ar15', 'embeddedMagazineReceivers':entry['embedded'],
                'blockedMods':['1CAS_ServiceRifle.esp:00c7c0','1CAS_ServiceRifle.esp:00d847'],
                'slots':[{'name':'Receiver','records':[r['record'] for r in entry['receivers']]},
                         {'name':'Magazine','records':[m['record'] for m in entry['magazines']]}], 'profiles':[]}
        magazines, sounds = [], []
        for mag in entry['magazines']:
            record = mag['record']; stem = family+'-'+record.replace(':','-')
            sim = tracked(snapshots/(stem+'-simulation.json'))
            bundle = tracked(snapshots/(stem+'-reload_bundle.json'))
            live = tracked(snapshots/(stem+'-native-seat.json'))
            recipe = sim['sourceRecipe']; assert recipe == bundle['recipe']
            tracks = recipe['tracks']; rail = sim['magazineInteraction']; full = tracks[rail['fullTrack']]
            model = sim['magazineModel']; capacity = sim['ammunitionConfiguration']['capacity']
            assert sim['magazineRecord'] == record and capacity == mag['capacity']
            grips = {g['pose']['hand']:g['pose'] for g in bundle['grips'] if g['pose']['placement']['ownerRecord']==record}
            assert set(grips)=={'left','right'}
            embedded = record in entry['embedded']
            carrier = next(p for p in live['parts'] if p['name']=='WeaponMagazine')
            reference = carrier if embedded else next(p for p in live['parts'] if p['kind']=='installed-part' and p['ownerRecord']==record)
            conversion = np.linalg.inv(live_matrix(carrier['world'])) @ live_matrix(reference['world'])
            glb_conversion = conversion.copy(); glb_conversion[:3,3] *= METRES
            item = {'record':record,'model':model,'capacity':capacity,'rail':rail,'seat':full['poses'][0],
                    'fullName':'WeaponMagazine','emptyName':'WeaponMagazine','grip':grips['left'],'rightGrip':grips['right'],
                    'modelInMagazine':pose(conversion),'sourceRecipeId':recipe['id'],
                    # Keep geometry and every animated ancestor. Maker's empty
                    # timing-only skeleton helpers are not a live NIF contract.
                    'parts':[{'name':t['anchor']['name'],'pose':t['poses'][0]} for t in tracks if t['surface'] and t['anchor']['name'].startswith('WeaponMagazine') and min(t['poses'][0][7:])>1e-5],
                    'motion':[{'progress':s['progress'],'pose':pose(matrix(s['deltaInWeapon']))} for s in rail.get('motionSamples',[])],
                    'worldFull':f'DIAMOND.esp:{next_form:06x}','worldEmpty':f'DIAMOND.esp:{next_form+1:06x}','emptyHidePrefix':''}
            if embedded:item['parkedMagazinePath']='Weapon/WeaponOptics2/MagHelperRotate/MagHelper'
            glb = args.source/(model.replace('\\','_').replace('/','_').rsplit('.',1)[0]+'.glb')
            inputs[str(glb)] = hashlib.sha256(glb.read_bytes()).hexdigest()
            payload = []
            for loaded in (True,False):
                name = title+record.split(':')[1].upper()+('Full' if loaded else 'Empty')
                doc,binary,clouds,hidden = geometry(model,recipe,rail,not loaded,source_path=glb,
                    source_root_name='WeaponMagazine' if embedded else None,model_in_magazine=glb_conversion,
                    cartridge_material_prefix='materials/weapons/huntingrifle/')
                assert clouds, (model,loaded)
                if loaded:payload=list(dict.fromkeys(n for n,_,_,ammo in clouds if ammo))
                collision,vertices = hulls(clouds,capacity,loaded,('M1A' if family=='ar10' else 'SREP')+' '+model)
                digest=hashlib.sha256(json.dumps({'nodes':doc['nodes'],'collision':collision,'clouds':[(n,p.round(5).tolist(),i.tolist()) for n,p,i,_ in clouds]},sort_keys=True).encode()).hexdigest()
                mesh=hashes.get(digest)
                if mesh is None:
                    mesh=name;hashes[digest]=mesh;save_glb(exports/(name+'.glb'),doc,binary)
                    write(ROOT/'assets/collision'/(name+'.json'),collision)
                    jobs.append({'name':name,'source':str(glb),'model':model,'capacity':capacity,'full':loaded,
                                 'mass':collision['mass'],'hidden':hidden,'triangles':sum(len(i) for _,_,i,_ in clouds),
                                 'materials':sorted({n['extras']['Material Path'] for n in doc['nodes'] if 'mesh' in n})})
                forms.append({'name':name,'mesh':mesh,'form':next_form+(not loaded),'family':title,'record':record,
                              'capacity':capacity,'full':loaded,'mass':collision['mass'],
                              'minimum':vertices.min(0).tolist(),'maximum':vertices.max(0).tolist()})
            assert len(payload)<=16
            item['emptyHideNodes']=payload;magazines.append(item);sounds.append(sim['sounds']);next_form+=2
        for variant in entry['variants']:
            sim = tracked(snapshots/(variant['stem']+'-simulation.json'))
            recipe=sim['sourceRecipe'];tracks=recipe['tracks'];bolt=sim['boltMotion']
            assert bool(sim.get('manualBoltFromReload'))==pack['manualBoltFromReload']
            first,last=sim['openFrame'],sim['closedFrame'];indices=[t['track'] for t in sim['slideTracks']]
            if sim['boltTrack'] not in indices:indices.append(sim['boltTrack'])
            profile={'receiver':variant['receiver'],'magazine':variant['magazine'],'recipeId':recipe['id'],
                     'animation':recipe['source']['animation'],'animationSha256':recipe['source']['animationSha256'],
                     'duration':recipe['duration']*(last-first)/(recipe['frames']-1),
                     'slideTrack':indices.index(sim['slideTrack']),'boltTrack':indices.index(sim['boltTrack']),
                     'tracks':[],
                     'fireCycle':[pose(matrix(p)) for p in bolt['poses']],'fireOpen':bolt['openSample'],'fireDuration':bolt['duration']}
            for index in indices:
                source=tracks[index];a=source['anchor'];poses=source['poses']
                if index==sim['slideTrack'] and 'derivedHandleMotion' in sim:poses=[pose(matrix(p)) for p in sim['derivedHandleMotion']['poses']]
                profile['tracks'].append({'name':a['name'],'model':a['model'],'record':a['record'],'sourcePath':a['path'],'poses':poses[first:last+1],
                                          'boltFollower':pack['mechanism']=='ar15' and a['name']=='WeaponExtra2'})
            profile['operatingFingers']=operating_fingers(sim)
            pack['profiles'].append(profile)
            g=sim['authoredInteractions']['grabLocations']
            if not any(all(old[k].lower().replace('\\','/')==g[k].lower().replace('\\','/') for k in ('weapon','group','sourceModel','sourcePath')) for old in locations):locations.append(g)
        write(ROOT/'data'/(title+'.json'),pack)
        write(ROOT/'data'/(title+'Magazines.json'),{'format':'diamond-magazine-profiles','version':2,'weapon':entry['weapon'],'magazines':magazines})
        write(ROOT/'data'/(title+'Sounds.json'),{'format':'diamond-sound-pack','version':1,'profiles':sounds})
        print(title,len(pack['profiles']),'variants',len(magazines),'magazines',flush=True)
    write(ROOT/'data/GrabLocations.json',{'format':'diamond-grab-locations','version':1,'locations':locations})
    write(args.work/'asset-jobs.json',jobs);write(args.work/'world-forms.json',forms)
    write(args.work/'source-manifest.json',{'inputsSha256':inputs,'jobs':jobs,'forms':forms})


if __name__=='__main__':main()
