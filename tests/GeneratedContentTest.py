"""Build a real current-format object ESP and load its paired reload content."""
import argparse
import asyncio
import copy
import json
from pathlib import Path
import shutil
import subprocess
import sys
import uuid
import yaml

ROOT=Path(__file__).resolve().parents[1]


async def run(args):
    maker=Path(args.maker).resolve()
    sys.path.insert(0,str(maker/'tools'))
    from product_backend import Backends
    from product_packs import build, digest, write
    work=ROOT/'local/generated-content'/uuid.uuid4().hex
    pack=work/'pack';pack.mkdir(parents=True)
    identity='fixture.generated'
    prefix=f'F4SE/Plugins/DIAMOND/Packs/{identity}/'
    source=ROOT/'data'
    magazines=json.loads((source/'GlockMagazines.json').read_text())
    magazine=next(value for value in magazines['magazines'] if value['capacity']==17)
    record=magazine['record']
    magazines['magazines']=[magazine]
    magazines['version']=3;magazine['emptyHidePrefix']='';magazine['motion']=[]
    profiles=json.loads((source/'Glock.json').read_text())
    profiles['profiles']=[value for value in profiles['profiles'] if value['magazine']==record]
    for slot in profiles['slots']:
        if slot['name']=='Magazine':slot['records']=[record]
    sounds=json.loads((source/'GlockSounds.json').read_text())
    sounds['profiles']=[value for value in sounds['profiles'] if value['magazine']==record]
    grabs=json.loads((source/'GrabLocations.json').read_text())
    grabs['locations']=[value for value in grabs['locations'] if value['weapon'].lower()==profiles['weapon'].lower()]
    files={}
    for name,value in [('profiles',profiles),('magazines',magazines),('sounds',sounds),('grabs',grabs)]:
        path=prefix+name+'.json';write(pack/path,value);files[path]=digest(pack/path)
    objects=[]
    for kind in ('Full','Empty'):
        candidates=list((ROOT/'assets/plugin/DIAMOND_spriggit/MiscItems').glob(f'DiamondGlock17{kind}*.yaml'))
        assert len(candidates)==1,candidates
        value=yaml.safe_load(candidates[0].read_text())
        original=ROOT/'assets/package/Meshes'/value['Model']['File'].replace('\\','/')
        path=f'Meshes/DIAMOND/Packs/{identity}/{kind.lower()}.nif'
        destination=pack/path;destination.parent.mkdir(parents=True,exist_ok=True);shutil.copy2(original,destination)
        files[path]=digest(destination)
        bounds=[int(part.strip()) for key in ('First','Second') for part in value['ObjectBounds'][key].split(',')]
        objects.append(dict(id=identity+'/'+kind.lower(),model=path,name=value['Name']['Value'],bounds=bounds,weight=value['Weight'],value=value['Value']))
    object_path=prefix+'objects.json';write(pack/object_path,objects);files[object_path]=digest(pack/object_path)
    template='pistol.slide-detachable.v1'
    requirements=[dict(receiver=v['receiver'],magazine=v['magazine'],resources=[dict(path=v['source']['animation'].replace('\\','/').lower(),sha256=v['source']['animationSha256'])]) for v in profiles['profiles']]
    manifest=dict(format='diamond-content-pack',version=1,id=identity,revision=1,templates=[template],objects=object_path,files=files,
        weapons=[dict(template=template,profiles=prefix+'profiles.json',magazines=prefix+'magazines.json',sounds=prefix+'sounds.json',grabs=prefix+'grabs.json',
                      sourceRequirements=requirements,
                      magazineObjects=[dict(record=record,full=identity+'/full',empty=identity+'/empty')])])
    write(pack/prefix/'manifest.json',manifest)
    backends=Backends(maker/'build-fast/dist/ReloadMakerV2',work)
    result=await build([pack],work/'installation',backends,True)
    data=work/'Data';shutil.copytree(pack,data);shutil.copytree(Path(result['output']),data,dirs_exist_ok=True)
    process=subprocess.run([str(ROOT/'build-fast/Release/DiamondContentTests.exe'),'--generated',str(data)],capture_output=True,text=True,timeout=60)
    (work/'test.log').write_text(process.stdout+process.stderr)
    assert process.returncode==0,process.stdout+process.stderr
    print(process.stdout.strip())
    print('Evidence:',work)


if __name__=='__main__':
    parser=argparse.ArgumentParser()
    parser.add_argument('--maker',required=True)
    asyncio.run(run(parser.parse_args()))
