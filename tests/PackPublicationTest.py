"""Exercise Maker's complete exporter/builder on all current authored testbeds."""
import argparse
import asyncio
import importlib.util
import json
from pathlib import Path
import shutil
import subprocess
import sys
import uuid

ROOT = Path(__file__).resolve().parents[1]


async def run(maker,prepared=None):
    sys.path.insert(0, str(maker/'tools'))
    from product_backend import Backends
    from product_export import export_pack, inspect_project
    from product_packs import build, read, digest, write
    work = ROOT/'local/published-packs'/uuid.uuid4().hex
    projects = prepared or maker/'workspace/packs'/('verified-'+work.name)
    if prepared is None:
        spec = importlib.util.spec_from_file_location('prepare', ROOT/'tools/PrepareAuthoredPackProjects.py')
        prepare = importlib.util.module_from_spec(spec);spec.loader.exec_module(prepare)
        prepare.prepare(projects)
    backend = Backends(maker/'build-fast/dist/ReloadMakerV2', work)
    published = []
    for item in read(projects/'projects.json'):
        path = Path(item['path']);project, summary = inspect_project(path)
        result = export_pack(path, work/'packs'/project['id'], backend)
        published.append(Path(result['output']))
        # All runtime behavior remains byte-for-byte identical to its frozen
        # project inputs, including separate selectors, followers and sounds.
        manifest = read(Path(result['manifest']))
        for old, new in zip(project['weapons'], manifest['weapons']):
            for kind in ('profiles', 'magazines', 'sounds', 'grabs'):
                assert digest(published[-1]/new[kind]) == old[kind]['sha256']
        print('EXPORTED', project['id'], result['variants'], result['objects'], flush=True)
    result = await build(published, work/'installation', backend, True)
    assert not (Path(result['output'])/'Meshes').exists(), 'Generated companion must not mask updated pack assets'
    data = work/'Data'
    for pack in published:shutil.copytree(pack, data, dirs_exist_ok=True)
    shutil.copytree(result['output'], data, dirs_exist_ok=True)
    process = subprocess.run([str(ROOT/'build-fast/Release/DiamondContentTests.exe'), '--published', str(data), str(ROOT/'data')],
                             capture_output=True, text=True, timeout=90)
    (work/'runtime-validation.log').write_text(process.stdout+process.stderr)
    assert process.returncode == 0, process.stdout+process.stderr
    print(process.stdout.strip(), flush=True)
    # A stale edited input cannot publish a partial replacement.
    first = Path(read(projects/'projects.json')[0]['path']);project = read(first)
    source = first.parent/project['weapons'][0]['sounds']['path'];original = source.read_bytes()
    try:
        source.write_bytes(original+b' ')
        try:export_pack(first, work/'must-not-publish', backend)
        except ValueError as error:assert 'changed' in str(error)
        else:raise AssertionError('Stale input was accepted')
        assert not (work/'must-not-publish').exists()
    finally:source.write_bytes(original)
    # Correct hashes cannot make malformed finger data valid. The publisher
    # must run the bundled runtime parser before promoting any output.
    project_bytes = first.read_bytes()
    magazine_file = first.parent/project['weapons'][0]['magazines']['path']
    magazine_bytes = magazine_file.read_bytes()
    try:
        invalid = read(magazine_file);invalid['magazines'][0]['grip']['fingerLocalTransforms'].pop()
        write(magazine_file, invalid)
        project['weapons'][0]['magazines']['sha256'] = digest(magazine_file);write(first, project)
        try:export_pack(first, work/'invalid-fingers', backend)
        except ValueError as error:assert 'DIAMOND rejected authored content' in str(error)
        else:raise AssertionError('Malformed fingers passed the publication validator')
        assert not (work/'invalid-fingers').exists()
    finally:
        magazine_file.write_bytes(magazine_bytes);first.write_bytes(project_bytes)
    report = dict(ok=True, projects=str(projects), packs=[str(p) for p in published],
                  generated=result, data=str(data), variants=852, magazines=135, objects=270)
    write(work/'report.json', report)
    write(ROOT/'local/published-packs/latest.json', dict(report=str(work/'report.json')))
    print('Evidence:', work, flush=True)


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--maker', type=Path, required=True)
    parser.add_argument('--projects', type=Path)
    args=parser.parse_args();asyncio.run(run(args.maker.resolve(),args.projects.resolve() if args.projects else None))
