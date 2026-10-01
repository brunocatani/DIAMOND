"""Import frozen Reload Maker bundles, grips and nif_mcp GLB geometry.

No live-editor commands, archive parsing, NIF parsing or plugin serialization.
NIF export/import/Elric and Spriggit remain separate MCP operations. The input
snapshot manifest pins the exact Maker revision used while authoring continues.
"""
import copy
import hashlib
import json
import math
from pathlib import Path
import struct
import numpy as np
from scipy.spatial.transform import Rotation
from scipy.spatial import ConvexHull

ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT / 'local/multiweapon'
SOURCE = WORK / 'source'
METRES = .9144 / 64
IDENTITY = [0, 0, 0, 0, 0, 0, 1, 1, 1, 1]


def read(p):
    return json.loads(p.read_text(encoding='utf-8'))


def write(p, d):
    p.parent.mkdir(parents=True, exist_ok=True)
    p.write_text(json.dumps(d, separators=(',', ':'), allow_nan=False) + '\n', encoding='utf-8')


def matrix(p):
    m = np.eye(4)
    if isinstance(p, dict):
        m[:3, :3] = np.array(p['rotate']).reshape(3, 3) * p['scale']
        m[:3, 3] = p['translate']
    else:
        m[:3, :3] = Rotation.from_quat(p[3:7]).as_matrix() * p[7]
        m[:3, 3] = p[:3]
    return m


def pose(m):
    scale = np.linalg.norm(m[:3, 0])
    assert scale > 1e-7
    return [*m[:3, 3], *Rotation.from_matrix(m[:3, :3] / scale).as_quat(), scale, scale, scale]


def dist(a, b):
    a, b = matrix(a), matrix(b)
    return np.linalg.norm(a[:3, 3] - b[:3, 3]) + 3 * Rotation.from_matrix(a[:3, :3].T @ b[:3, :3]).magnitude()


def saved_hand(h):
    return {'hand': h['hand'], 'placement': pose(matrix(h['placement']['handInAnchor'])),
            'fingers': [pose(matrix(f)) for f in h['fingerLocalTransforms']]}


def glb(path):
    b = path.read_bytes(); n = struct.unpack_from('<I', b, 12)[0]
    return json.loads(b[20:20+n]), b[28+n:]


def save_glb(path, doc, binary):
    raw = json.dumps(doc, separators=(',', ':')).encode(); raw += b' ' * (-len(raw) % 4)
    binary += b'\0' * (-len(binary) % 4)
    path.write_bytes(struct.pack('<III', 0x46546C67, 2, 28+len(raw)+len(binary)) +
                    struct.pack('<II', len(raw), 0x4E4F534A) + raw +
                    struct.pack('<II', len(binary), 0x004E4942) + binary)


def node_matrix(n):
    if 'matrix' in n:
        return np.array(n['matrix']).reshape(4, 4).T
    return matrix([*n.get('translation', [0]*3), *n.get('rotation', [0, 0, 0, 1]), *n.get('scale', [1]*3)])


def geometry(model, recipe, rail, empty=False, empty_frame=None, *, source_path=None, manual_magazine=False, model_in_magazine=None, source_root_name=None, cartridge_material_prefix=None, loaded_frame=None):
    """Exact rigid meshes in magazine-anchor space; materials and flags retained."""
    path = source_path or WORK / 'exports' / (Path(model.replace('\\', '/')).stem + '.glb')
    doc, binary = glb(path)
    source_nodes = doc['nodes']; tracks = recipe['tracks']; seat = matrix(tracks[rail['fullTrack']]['poses'][0])
    timber = 'Timberwolf' in model or manual_magazine; m1a = 'M1A' in model
    if m1a:
        assert loaded_frame is not None and 0 <= loaded_frame < recipe['frames'], 'Export the M1A pre-feed magazine frame before importing'
    frame = empty_frame if empty and m1a else (loaded_frame if m1a else 0)
    magazine_nodes = [i for i,n in enumerate(source_nodes) if n.get('name') == 'WeaponMagazine']
    root = magazine_nodes[0] if timber else 0
    if source_root_name:
        roots=[i for i,n in enumerate(source_nodes) if n.get('name')==source_root_name]
        assert len(roots)==1, (model,source_root_name,roots)
        root=roots[0]
    track_map = {t['anchor']['name']: t for t in tracks if t['anchor']['name'].startswith('WeaponMagazineChild')}
    output_nodes = []; clouds = []; hidden = []
    def visit(i, parent, names, root_node=False):
        n = source_nodes[i]; name = n.get('name', '')
        local = node_matrix(n); world = parent @ local
        # The GLB scene root includes NifSkope's coordinate conversion. We
        # replace it with the magazine anchor, then keep native child matrices.
        if root_node:
            world = np.eye(4)
        if name in track_map:
            part = track_map[name]['poses'][frame]
            if min(part[7:]) <= 1e-5:
                hidden.append(name); return
            parent_pose = matrix(tracks[rail['fullTrack']]['poses'][frame])
            world = np.linalg.inv(parent_pose) @ matrix(part)
            world[:3, 3] *= METRES
        if n.get('extras', {}).get('Flags', 14) & 1:
            hidden.append(name); return
        cartridge = name.startswith('MagBullet:') or (m1a and name.startswith('Bullet:')) or (timber and ('MagHelperNode' in names or 'WeaponMagazineChild1' in names))
        if cartridge_material_prefix:
            cartridge |= n.get('extras',{}).get('Material Path','').replace('\\','/').lower().startswith(cartridge_material_prefix)
        if empty and cartridge:
            hidden.append(name); return
        if timber and 'mesh' in n:
            # L118A2.esp:001EF3 is the source Standard .338 FMJ material swap.
            # These overlapping projectile alternatives are invisible in that
            # configured weapon. Loose magazines keep the source FMJ display;
            # actual firing/ammo selection remains the equipped engine item.
            material=n.get('extras',{}).get('Material Path','').replace('\\','/').lower()
            if material.rsplit('/',1)[-1] in ('338copperprojectileinc.bgsm','338brassprojectile.bgsm','338armorprojectile.bgsm'):
                hidden.append(name);return
        if 'mesh' in n:
            item = {k: copy.deepcopy(v) for k,v in n.items() if k in ('name','mesh','extras')}
            mesh_world = world if model_in_magazine is None else model_in_magazine @ world
            item['matrix'] = mesh_world.T.reshape(-1).tolist()
            item['extras']['Flags'] = 14
            output_nodes.append(item)
            for prim in doc['meshes'][n['mesh']]['primitives']:
                a = doc['accessors'][prim['attributes']['POSITION']]; v = doc['bufferViews'][a['bufferView']]
                points = np.ndarray((a['count'], 3), dtype='<f4', buffer=binary,
                                    offset=v.get('byteOffset',0)+a.get('byteOffset',0), strides=(v.get('byteStride',12),4))
                points = (points @ mesh_world[:3,:3].T + mesh_world[:3,3]) / METRES
                indices = doc['accessors'][prim['indices']]; view = doc['bufferViews'][indices['bufferView']]
                idx = np.frombuffer(binary, dtype={5123:'<u2',5125:'<u4'}[indices['componentType']], count=indices['count'], offset=view.get('byteOffset',0)+indices.get('byteOffset',0))
                clouds.append((name, points, idx.reshape(-1,3), cartridge))
        for child in n.get('children',[]): visit(child, world, names+[name])
    visit(root, np.eye(4), [], True)
    # The importer removes this standard glTF Y-up conversion, leaving exact
    # game-unit magazine-local coordinates and original BGSM paths.
    doc['nodes'] = [{'name':'DIAMOND_Magazine','rotation':[-math.sqrt(.5),0,0,math.sqrt(.5)],'children':list(range(1,len(output_nodes)+1))},*output_nodes]
    doc['scenes'] = [{'nodes':[0]}];doc['scene']=0
    return doc,binary,clouds,hidden


def build_rail(recipe, basis, clouds, final):
    """Maker MagazineInteraction::buildMagazineRail, using exported geometry."""
    rail = copy.deepcopy(basis); t = recipe['tracks'][rail['fullTrack']]['poses']
    seat = matrix(t[0]); body = np.concatenate([p for name,p,_,cartridge in clouds if not cartridge and 'Follower' not in name])
    body = body @ seat[:3,:3].T + seat[:3,3]
    low, high = body.min(0),body.max(0);size=np.linalg.norm(high-low);handle=(low+high)*.5
    rest = t[-1] if final else t[0]
    outward = None
    for p in reversed(t):
        delta = np.array(p[:3])-rest[:3];length=np.linalg.norm(delta)
        if size*.035<=length<=size*.4 and abs(np.dot(p[3:7],rest[3:7]))>.9998 and min(p[7:])>1e-5:
            outward=delta/length;break
    assert outward is not None, recipe['id']
    minimum=float((body@outward).min());relative=body-handle
    radius=np.linalg.norm(relative-np.outer(relative@outward,outward),axis=1).max()
    rail.update(outwardInWeapon=outward.tolist(),handleInWeapon=handle.tolist(),magazineMinProjection=minimum,clearance=size*.035,
                travel=rail['weaponMaxProjection']-minimum+size*.035,captureRadius=max(size*.035,radius*.55))
    rail['releaseMargin']=rail['captureRadius']*.6
    if final:
        # Bundle frame count matches the quick-eject export. Native insertion
        # samples are rebuilt below with this magazine's exact body clearance.
        assert 'motionSamples' in basis
        samples=copy.deepcopy(basis['motionSamples'][:-1])
        last=matrix(samples[-1]['deltaInWeapon'])
        minimum=float(((body@last[:3,:3].T+last[:3,3])@outward).min())
        extra=max(rail['captureRadius'],rail['weaponMaxProjection']-minimum+rail['clearance'])
        transforms=[matrix(s['deltaInWeapon']) for s in samples]
        last=last.copy();last[:3,3]+=outward*extra;transforms.append(last)
        lengths=[0.]
        for a,b in zip(transforms,transforms[1:]): lengths.append(lengths[-1]+dist(pose(a),pose(b)))
        rail['motionSamples']=[{'progress':length/lengths[-1], 'deltaInWeapon':{'rotate':m[:3,:3].reshape(-1).tolist(),'translate':m[:3,3].tolist(),'scale':1}} for length,m in zip(lengths,transforms)]
    return rail


def hulls(clouds, capacity, full, family):
    # Split each stepped/curved magazine body into contiguous slabs. Clipping
    # triangles at the joins gives full coverage without a drum-to-neck wedge.
    result=[];all_points=[]
    for name,points,idx,_ in clouds:
        all_points.append(points);axis=int(np.argmax(np.ptp(points,axis=0)))
        cuts=np.linspace(points[:,axis].min()-1e-4,points[:,axis].max()+1e-4,9 if ('X15' in family or 'Stanag60' in family) else 5)
        def clip(poly, value, below):
            out=[]
            for a,b in zip(poly,np.roll(poly,-1,axis=0)):
                ia=(a[axis]<=value) if below else (a[axis]>=value);ib=(b[axis]<=value) if below else (b[axis]>=value)
                if ia:out.append(a)
                if ia!=ib:out.append(a+(b-a)*((value-a[axis])/(b[axis]-a[axis])))
            return np.array(out)
        for lo,hi in zip(cuts,cuts[1:]):
            cloud=[]
            for triangle in points[idx]:
                poly=clip(triangle,hi,True)
                if len(poly)>=3: poly=clip(poly,lo,False)
                if len(poly)>=3: cloud.extend(poly)
            if not cloud:continue
            cloud=np.unique(np.round(cloud,5),axis=0)
            if len(cloud)<4 or np.linalg.matrix_rank(cloud-cloud[0])<3:continue
            convex=ConvexHull(cloud);support=cloud[convex.vertices];assert 4<=len(support)<=4096
            result.append({'points':support.tolist()})
    points=np.concatenate(all_points)
    cartridge_mass=.045 if family.startswith('Timberwolf') else (.024 if family.startswith('M1A') else .012)
    mass=.12+.002*capacity+(capacity*cartridge_mass if full else 0)
    return {'hulls':result,'havokScale':70,'precision':.0001,'radius':.0005,'layer':4,'material':346811165,'mass':mass},points


def main():
    bundles=[read(p) for p in (SOURCE/'exports').glob('reload_bundle-*.json')]
    simulations=[read(p) for p in (SOURCE/'exports').glob('simulation-*.json')]
    jobs=[]; next_form=0x80e
    for family,weapon,standard in [('RU556','RU556.esp:000f99','RU556.esp:00b757'),('M1A','M1A.esp:000f9a','M1A.esp:00107c'),('Timberwolf','L118A2.esp:00206c','L118A2.esp:00206d')]:
        project=read(SOURCE/'workspace'/f'{family}-native-reload.project.json')
        evidence=read(SOURCE/'evidence'/family.lower()/'handoff.json')['state']
        verified=read(SOURCE/'evidence'/family.lower()/'validated.json')
        choices=next(s['choices'] for s in evidence['slots'] if s['name']=='Magazine')
        mags={c['record']:c for c in choices}; available=[s for s in simulations if s['sourceRecipe']['source']['weaponRecord']==weapon]
        latest=next(s for s in available if s['recipeId']==project['reloadDraft']['id'])
        pack={'format':'diamond-weapon-pack','version':1,'weapon':weapon,'standardReceiver':standard,'mechanism':latest['mechanismProfile'],
              'slots':[{'name':'Receiver','records':[standard]},{'name':'Magazine','records':list(mags)}],'profiles':[]}
        magazine_pack={'format':'diamond-magazine-profiles','version':2,'weapon':weapon,'magazines':[]}
        for record,c in mags.items():
            candidates=[b for b in bundles if b['weaponRecord']==weapon and record in [m['record'] for m in b['recipe']['source']['mods']]]
            assert candidates,record
            bundle=max(candidates,key=lambda b:bool(b.get('authoredInteractions')))
            recipe=bundle['recipe'];src=recipe['source'];tracks=recipe['tracks']
            sim=next((s for s in available if s['recipeId']==recipe['id']),None)
            if not sim:
                sim=copy.deepcopy(latest)
                if family=='M1A':
                    assert record.endswith('0026ba')
                    assert recipe['frames']==latest['sourceRecipe']['frames']
                primary=next(i for i,t in enumerate(tracks) if t['anchor']['name']=='WeaponExtra1')
                distances=[dist(p,tracks[primary]['poses'][-1]) for p in tracks[primary]['poses']];travel=max(distances)
                first=max(i for i,d in enumerate(distances[:-1]) if d>=travel*.995)
                last=next(i for i in range(first+1,len(distances)) if distances[i]<=travel*.002)
                sim.update(openFrame=first,closedFrame=last,sourceRecipe=recipe,recipeId=recipe['id'])
            rail=copy.deepcopy(sim['magazineInteraction']); full=tracks[rail['fullTrack']]
            capacity=next(v['capacity'] for v in verified['magazines'] if v['record']==record)
            _,_,clouds,_=geometry(c['model'],recipe,rail,loaded_frame=sim.get('loadedMagazineFrame'))
            if not any(s['recipeId']==recipe['id'] for s in available): rail=build_rail(recipe,rail,clouds,family=='M1A')
            grips={}
            for id in set(project['magazineGrabGrips'].values()):
                h=read(SOURCE/'workspace/part-grips'/f'{id}.json')['pose']
                if h['placement']['ownerRecord']==record:grips[h['hand']]=h
            assert 'left' in grips and 'right' in grips,record
            parts=[]
            for t in tracks:
                if t['anchor']['name'].startswith('WeaponMagazine'):
                    loaded_frame=sim['loadedMagazineFrame'] if family=='M1A' else 0
                    part_pose=pose(matrix(full['poses'][0])@np.linalg.inv(matrix(full['poses'][loaded_frame]))@matrix(t['poses'][loaded_frame])) if family=='M1A' else t['poses'][0]
                    if min(part_pose[7:])>1e-5: parts.append({'name':t['anchor']['name'],'pose':part_pose})
            entry={'record':record,'model':c['model'],'capacity':capacity,'rail':rail,'seat':full['poses'][0],
                   'fullName':'WeaponMagazine','emptyName':'WeaponMagazine','grip':grips['left'],'rightGrip':grips['right'],
                   'parts':parts,'motion':[{'progress':s['progress'],'pose':pose(matrix(s['deltaInWeapon']))} for s in rail.get('motionSamples',[])],
                   'sourceRecipeId':recipe['id'],'worldFull':f'DIAMOND.esp:{next_form:06x}','worldEmpty':f'DIAMOND.esp:{next_form+1:06x}',
                   'emptyHidePrefix':'Bullet:' if family=='M1A' else ('MagBullet:' if family=='RU556' else 'ammo_338_')}
            for full_state in (True,False):
                suffix='Full' if full_state else 'Empty'; name=f'{family}{record.split(":")[1].upper()}{suffix}'
                doc,binary,clouds,hidden=geometry(c['model'],recipe,rail,not full_state,sim.get('emptyMagazineFrame'),loaded_frame=sim.get('loadedMagazineFrame'))
                save_glb(WORK/'exports'/f'{name}.glb',doc,binary)
                collision,points=hulls(clouds,capacity,full_state,family+' '+c['model'])
                write(ROOT/'assets/collision'/f'{name}.json',collision)
                jobs.append({'name':name,'form':next_form+(0 if full_state else 1),'model':c['model'],'record':record,'family':family,'capacity':capacity,
                             'full':full_state,'mass':collision['mass'],'minimum':points.min(0).tolist(),'maximum':points.max(0).tolist(),
                             'triangles':sum(len(indices) for _,_,indices,_ in clouds),'hidden':hidden,
                             'sourceRecipe':recipe['id'],'materials':sorted({n['extras']['Material Path'] for n in doc['nodes'] if 'mesh' in n})})
            if family=='M1A':
                empty_frame=sim['emptyMagazineFrame'];empty_parent=matrix(tracks[rail['fullTrack']]['poses'][empty_frame]);seat=matrix(entry['seat'])
                entry['emptyParts']=[{'name':t['anchor']['name'],'pose':pose(seat@np.linalg.inv(empty_parent)@matrix(t['poses'][empty_frame]))}
                                     for t in tracks if t['anchor']['name'].startswith('WeaponMagazineChild') and min(t['poses'][empty_frame][7:])>1e-5]
            next_form+=2;magazine_pack['magazines'].append(entry)
            bolt=sim['boltMotion'];indices=[x['track'] for x in sim['slideTracks']]
            if family=='RU556' and sim['boltTrack'] not in indices:indices.append(sim['boltTrack'])
            if family=='M1A':indices.extend(i for i,t in enumerate(tracks) if t['anchor']['name'] in ('WeaponMagazineChild1','WeaponMagazineChild2','WeaponMagazineChild3'))
            first,last=sim['openFrame'],sim['closedFrame']
            variant={'magazine':record,'recipeId':recipe['id'],'animation':src['animation'],'animationSha256':src['animationSha256'],
                     'duration':recipe['duration']*(last-first)/(recipe['frames']-1),'slideTrack':indices.index(sim['slideTrack']),
                     'boltTrack':indices.index(sim.get('boltTrack',sim['slideTrack'])),'tracks':[],'hands':[]}
            for i in indices:
                t=tracks[i];track={'name':t['anchor']['name'],'model':t['anchor']['model'],'poses':t['poses'][first:last+1]}
                if family=='M1A' and i in indices[2:]:
                    seat=matrix(full['poses'][0]);root_poses=full['poses'];empty_frame=sim['emptyMagazineFrame']
                    normalized=lambda frame:pose(seat@np.linalg.inv(matrix(root_poses[frame]))@matrix(t['poses'][frame]))
                    track.update(payload=True,poses=[normalized(f) for f in range(first,last+1)],loadedRest=normalized(recipe['frames']-1),emptyRest=normalized(empty_frame))
                if family=='Timberwolf':
                    b=next(t for t in bolt['tracks'] if t['track']==i)
                    track.update(opening=[pose(matrix(p)) for p in b['poses'][bolt['firstFrame']:bolt['rearFrame']+1]],
                                 closing=[pose(matrix(p)) for p in reversed(b['poses'][bolt['rearFrame']:bolt['lastFrame']+1])],firedRest=pose(matrix(b['firedRest'])))
                variant['tracks'].append(track)
            if family=='Timberwolf':
                for k in ('openingProgress','inputAxis','inputTravel','ejectProgress'):variant[k]=bolt[k]
                variant['closingProgress']=[1-p for p in reversed(bolt['closingProgress'])]
            else:variant.update(fireCycle=[pose(matrix(p)) for p in bolt['poses']],fireOpen=bolt['openSample'],fireDuration=bolt['duration'])
            # A project only records its currently selected interaction hand.
            # Keep the separately authored opposite hand from this weapon's
            # bundles; never mirror it or lose it when the editor switches sides.
            operating={}
            for source_bundle in bundles:
                if source_bundle['weaponRecord']!=weapon:continue
                for group in source_bundle.get('authoredInteractions',{}).get('operatingGroups',[]):
                    h=group['grip']['pose'];previous=operating.get(h['hand'])
                    if previous is None or h.get('createdUtc','')>previous.get('createdUtc',''):operating[h['hand']]=h
            for id in set(project['operatingGrips'].values()):
                h=read(SOURCE/'workspace/part-grips'/f'{id}.json')['pose'];previous=operating.get(h['hand'])
                if previous is None or h.get('createdUtc','')>=previous.get('createdUtc',''):operating[h['hand']]=h
            variant['hands']=[saved_hand(h) for side,h in sorted(operating.items())]
            pack['profiles'].append(variant)
            print(f'{family}: {record} {capacity} rounds; {last-first+1} mechanism samples; {len(rail.get("motionSamples", []))} magazine samples',flush=True)
        write(ROOT/'data'/f'{family}.json',pack);write(ROOT/'data'/f'{family}Magazines.json',magazine_pack)
    write(WORK/'asset-jobs.json',jobs)


if __name__=='__main__':main()
