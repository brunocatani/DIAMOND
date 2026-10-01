"""Refresh M14 magazine fits and pre-feed world geometry from current Maker exports.

Preserves all existing record identities, rails and operating mechanisms.
NIF conversion/Elric and plugin serialization are separate approved tool steps.
"""
import argparse,hashlib,math
from pathlib import Path
import numpy as np
from ImportWeapons import ROOT,read,write,matrix,pose,geometry,save_glb,hulls

def main():
 parser=argparse.ArgumentParser(description=__doc__);parser.add_argument('snapshots',type=Path);parser.add_argument('work',type=Path);args=parser.parse_args()
 document=read(ROOT/'data/M1AMagazines.json');pack=read(ROOT/'data/M1A.json');jobs=[];inputs={}
 for mag in document['magazines']:
  suffix=mag['record'].split(':')[1];sp=args.snapshots/f'M1A-{suffix}-simulation.json';bp=args.snapshots/f'M1A-{suffix}-reload_bundle.json';sim,bundle=read(sp),read(bp)
  recipe=sim['sourceRecipe'];assert recipe==bundle['recipe'];tracks=recipe['tracks'];rail=sim['magazineInteraction'];full=tracks[rail['fullTrack']];loaded=sim['loadedMagazineFrame'];empty=sim['emptyMagazineFrame']
  variant=next(v for v in pack['profiles'] if v['magazine']==mag['record']);assert variant['animationSha256']==recipe['source']['animationSha256']
  assert 0<loaded<sim['openFrame'] and 0<=empty<loaded
  assignments={b['hand']:b['gripId'] for b in bundle['magazineGrabBindings'] if b['ownerRecord']==mag['record']};assert set(assignments)=={'left','right'}
  grips={g['pose']['id']:g['pose'] for g in bundle['grips']};mag['grip']=grips[assignments['left']];mag['rightGrip']=grips[assignments['right']]
  seat=matrix(mag['seat']);normalize=lambda t,f:pose(seat@np.linalg.inv(matrix(full['poses'][f]))@matrix(t['poses'][f]))
  mag['parts']=[{'name':t['anchor']['name'],'pose':normalize(t,loaded)} for t in tracks if t['anchor']['name'].startswith('WeaponMagazine') and min(t['poses'][loaded][7:])>1e-5]
  mag['emptyParts']=[{'name':t['anchor']['name'],'pose':normalize(t,empty)} for t in tracks if t['anchor']['name'].startswith('WeaponMagazineChild') and min(t['poses'][empty][7:])>1e-5]
  mag['sourceRecipeId']=recipe['id'];mag['loadedMagazineFrame']=loaded
  original=ROOT/'local/multiweapon/exports'/(Path(mag['model'].replace('\\','/')).stem+'.glb')
  for path in (sp,bp,original):inputs[str(path)]=hashlib.sha256(path.read_bytes()).hexdigest()
  for full_state in (True,False):
   name=f'M1A{suffix.upper()}{"Full" if full_state else "Empty"}'
   doc,binary,clouds,hidden=geometry(mag['model'],recipe,rail,not full_state,empty,source_path=original,loaded_frame=loaded)
   assert all(not cartridge for _,_,_,cartridge in clouds) if not full_state else any(cartridge for _,_,_,cartridge in clouds)
   save_glb(args.work/'exports'/(name+'.glb'),doc,binary);collision,points=hulls(clouds,mag['capacity'],full_state,'M1A')
   write(ROOT/'assets/collision'/(name+'.json'),collision)
   form=int(mag['worldFull' if full_state else 'worldEmpty'].split(':')[1],16)
   jobs.append({'name':name,'form':form,'full':full_state,'loadedMagazineFrame':loaded,'emptyMagazineFrame':empty,'minimum':points.min(0).tolist(),'maximum':points.max(0).tolist(),
    'triangles':sum(len(i) for _,_,i,_ in clouds),'hidden':hidden,'cartridges':[n for n,_,_,c in clouds if c],'source':str(original)})
   path=ROOT/'assets/plugin/DIAMOND_spriggit/MiscItems'/f'Diamond{name} - {form:06X}_DIAMOND.esp.yaml'
   text=path.read_text();lines=text.splitlines();lines=[('  First: '+', '.join(str(math.floor(n)) for n in points.min(0))) if l.startswith('  First:') else ('  Second: '+', '.join(str(math.ceil(n)) for n in points.max(0))) if l.startswith('  Second:') else l for l in lines];path.write_text('\n'.join(lines)+'\n')
  print('Corrected',mag['record'],'loaded frame',loaded,flush=True)
 write(ROOT/'data/M1AMagazines.json',document);write(args.work/'asset-jobs.json',jobs);write(args.work/'source-manifest.json',{'inputsSha256':inputs,'jobs':jobs})
if __name__=='__main__':main()
