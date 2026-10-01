"""Import frozen, native-tested MK18 source-pack snapshots and nif_mcp GLBs.

NIF/Havok creation and ESP serialization remain separate approved tool steps.
"""
import argparse,copy,hashlib,json,math
from pathlib import Path
import numpy as np
from ImportWeapons import ROOT,read,write,matrix,pose,geometry,save_glb,hulls, operating_fingers

def main():
 parser=argparse.ArgumentParser(description=__doc__);parser.add_argument('maker',type=Path);parser.add_argument('work',type=Path);args=parser.parse_args()
 snapshots=args.maker/'local/mk18/validated';catalog=read(args.maker/'local/mk18/validated-catalog.json');jobs=[];forms=[];next_form=0x832;hashes={};provenance={}
 points=read(ROOT/'data/GrabLocations.json');known={'|'.join(g[k].lower().replace('\\','/') for k in ('weapon','group','sourceModel','sourcePath')):g for g in points['locations']}
 for family,title in [('base','MK18'),('empire','MK18Empire')]:
  current=catalog[family];pack={'format':'diamond-weapon-pack','version':1,'weapon':'MK18.esp:000f9d','standardReceiver':'MK18.esp:000fbe','mechanism':'ar15',
   'magazineAttachPoint':'MK18.esp:000fa7','operatingAttachPoint':'MK18.esp:004600','sourceOverride':{'marker':'MK18AttachmentOverhaul.esp:00019e','present':family=='empire'},
   'slots':[{'name':n,'records':[c['record'] for c in current[k]]} for n,k in [('Receiver','receivers'),('Magazine','magazines'),('OperatingPart','handles')]],'profiles':[]}
  magazines=[];sounds=[]
  for c in current['magazines']:
   stem=family+'-'+c['record'].replace(':','-');sp=snapshots/(stem+'-simulation.json');bp=snapshots/(stem+'-reload_bundle.json');sim,bundle=read(sp),read(bp)
   recipe=sim['sourceRecipe'];assert recipe==bundle['recipe'];tracks=recipe['tracks'];rail=sim['magazineInteraction'];full=tracks[rail['fullTrack']];capacity=c['capacity']
   grips={g['pose']['hand']:g['pose'] for g in bundle['grips'] if g['pose']['placement']['ownerRecord']==c['record']};assert set(grips)=={'left','right'}
   model=c['model'];modelstem=Path(model.replace('\\','/')).stem;glb=args.work/'exports'/(family+'-'+modelstem+'.glb')
   if not glb.exists():glb=args.work/'exports'/('base-'+modelstem+'.glb')
   for path in [sp,bp,glb]:provenance[str(path)]=hashlib.sha256(path.read_bytes()).hexdigest()
   entry={'record':c['record'],'model':model,'capacity':capacity,'rail':rail,'seat':full['poses'][0],
    'fullName':'WeaponMagazine','emptyName':'WeaponMagazine' if rail['sharedBody'] else 'WeaponExtra3','grip':grips['left'],'rightGrip':grips['right'],
    # Empty timing-only bones can be synthesized by Maker but absent in game.
    # surface includes every ancestor of render geometry, so full payload and
    # its transform chain stay required while empty helpers need no drive.
    'parts':[{'name':t['anchor']['name'],'pose':t['poses'][0]} for t in tracks if t['surface'] and t['anchor']['name'].startswith('WeaponMagazine') and min(t['poses'][0][7:])>1e-5],
    'motion':[{'progress':s['progress'],'pose':pose(matrix(s['deltaInWeapon']))} for s in rail.get('motionSamples',[])],
    'sourceRecipeId':recipe['id'],'worldFull':f'DIAMOND.esp:{next_form:06x}','worldEmpty':f'DIAMOND.esp:{next_form+1:06x}','emptyHidePrefix':''}
   payload=[]
   for loaded in (True,False):
    name=f'{title}{c["record"].split(":")[1].upper()}{"Full" if loaded else "Empty"}'
    doc,binary,clouds,hidden=geometry(model,recipe,rail,not loaded,source_path=glb,source_root_name='WeaponMagazine',cartridge_material_prefix='materials/weapons/mk18/ammo/')
    if loaded:payload=list(dict.fromkeys(n for n,_,_,ammo in clouds if ammo))
    collision,vertices=hulls(clouds,capacity,loaded,'MK18')
    # Geometry/material/mass equality allows native copies to share one world
    # mesh while retaining separate magazine identities and authored hand fits.
    digest=hashlib.sha256(json.dumps({'nodes':doc['nodes'],'clouds':[(n,p.round(5).tolist(),i.tolist()) for n,p,i,_ in clouds],'collision':collision},sort_keys=True).encode()).hexdigest()
    canonical=hashes.get(digest)
    if canonical is None:
     canonical=name;hashes[digest]=name;save_glb(args.work/'exports'/(name+'.glb'),doc,binary);write(ROOT/'assets/collision'/(name+'.json'),collision)
     jobs.append({'name':name,'family':family,'source':str(glb),'model':model,'capacity':capacity,'full':loaded,'mass':collision['mass'],'minimum':vertices.min(0).tolist(),'maximum':vertices.max(0).tolist(),
      'triangles':sum(len(i) for _,_,i,_ in clouds),'hidden':hidden,'materials':sorted({n['extras']['Material Path'] for n in doc['nodes'] if 'mesh' in n})})
    forms.append({'name':name,'mesh':canonical,'form':next_form+(0 if loaded else 1),'family':title,'record':c['record'],'capacity':capacity,'full':loaded,'mass':collision['mass'],
     'minimum':vertices.min(0).tolist(),'maximum':vertices.max(0).tolist()})
   entry['emptyHideNodes']=payload;assert len(payload)<=16;magazines.append(entry);next_form+=2;sounds.append(sim['sounds'])
   if any(t['anchor']['name']=='WeaponExtra3' and t.get('surface',False) for t in tracks):entry['parkedMagazinePath']='Weapon/WeaponExtra3'
   bolt=sim['boltMotion'];indices=[s['track'] for s in sim['slideTracks']]
   if sim['boltTrack'] not in indices:indices.append(sim['boltTrack'])
   first,last=sim['openFrame'],sim['closedFrame'];assert first<last
   for handle in current['handles']:
    hp=snapshots/(family+'-handle-'+handle['record'].replace(':','-')+'-simulation.json');hs=read(hp);provenance[str(hp)]=hashlib.sha256(hp.read_bytes()).hexdigest()
    htrack=hs['sourceRecipe']['tracks'][hs['slideTrack']];old=matrix(tracks[sim['slideTrack']]['poses'][-1]);new=matrix(htrack['poses'][-1]);shift=new@np.linalg.inv(old)
    variant={'magazine':c['record'],'operatingPart':handle['record'],'recipeId':recipe['id'],'animation':recipe['source']['animation'],'animationSha256':recipe['source']['animationSha256'],
     'duration':recipe['duration']*(last-first)/(recipe['frames']-1),'slideTrack':indices.index(sim['slideTrack']),'boltTrack':indices.index(sim['boltTrack']),'tracks':[],
     'fireCycle':[pose(matrix(p)) for p in bolt['poses']],'fireOpen':bolt['openSample'],'fireDuration':bolt['duration']}
    for index in indices:
     source=tracks[index];poses=source['poses']
     if index==sim['slideTrack']:
      poses=[pose(shift@matrix(p)) for p in sim['derivedHandleMotion']['poses']];source=htrack
     elif index==sim['boltTrack'] and 'derivedBoltMotion' in sim:poses=[pose(matrix(p)) for p in sim['derivedBoltMotion']['poses']]
     a=source['anchor'];variant['tracks'].append({'name':a['name'],'record':a['record'],'model':a['model'],'sourcePath':a['path'],'poses':poses[first:last+1]})
    variant['operatingFingers']=operating_fingers(hs)
    pack['profiles'].append(variant)
  for handle in current['handles']:
   hs=read(snapshots/(family+'-handle-'+handle['record'].replace(':','-')+'-simulation.json'));g=hs['authoredInteractions']['grabLocations'];key='|'.join(g[k].lower().replace('\\','/') for k in ('weapon','group','sourceModel','sourcePath'))
   if key in known:
    assert [p['pointInSource'] for p in known[key]['points']]==[p['pointInSource'] for p in g['points']]
   else:known[key]=g
  write(ROOT/'data'/(title+'.json'),pack);write(ROOT/'data'/(title+'Magazines.json'),{'format':'diamond-magazine-profiles','version':2,'weapon':pack['weapon'],'magazines':magazines})
  write(ROOT/'data'/(title+'Sounds.json'),{'format':'diamond-sound-pack','version':1,'profiles':sounds})
  print(title,len(pack['profiles']),'magazine/handle combinations',flush=True)
 write(ROOT/'data/GrabLocations.json',{'format':'diamond-grab-locations','version':1,'locations':list(known.values())})
 write(args.work/'asset-jobs.json',jobs);write(args.work/'world-forms.json',forms);write(args.work/'source-manifest.json',{'inputsSha256':provenance,'jobs':jobs,'forms':forms})
 print(len(forms),'stable world records;',len(jobs),'unique full/empty meshes',flush=True)
if __name__=='__main__':main()
