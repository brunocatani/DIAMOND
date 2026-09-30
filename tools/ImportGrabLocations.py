"""Import saved Maker grab locations; validate with DIAMOND before replacement.

Accepts a grab-location export, a simulation/reload bundle, or a saved project.
Run the normal custom-fast build afterwards to deploy the validated catalog.
"""
import argparse
import json
import os
import subprocess
import uuid
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def key(record):
    return '|'.join(record[k].replace('\\', '/').lower()
                    for k in ('weapon', 'group', 'sourceModel', 'sourcePath'))


def records(document):
    if document.get('format') == 'reload-maker-grab-locations':
        return [document]
    if document.get('kind') == 'reload-maker-v2-project':
        return list(document['grabLocations'].values())
    interaction = document.get('authoredInteractions', {})
    if interaction.get('version') == 2 and 'grabLocations' in interaction:
        return [interaction['grabLocations']]
    raise ValueError('Input has no saved authored grab locations')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('inputs', nargs='+', type=Path)
    parser.add_argument('--output', type=Path, default=ROOT / 'data/GrabLocations.json')
    parser.add_argument('--checker', type=Path, default=ROOT / 'build-fast/Release/DiamondProfileCheck.exe')
    args = parser.parse_args()
    if not args.checker.is_file():
        raise ValueError('Build DiamondProfileCheck before importing')
    # Validate the existing catalog too; do not mask corrupt or duplicate input.
    existing = {'format': 'diamond-grab-locations', 'version': 1, 'locations': []}
    if args.output.exists():
        subprocess.run([str(args.checker), '--grab-locations', str(args.output), str(ROOT / 'data')], check=True)
        existing = json.loads(args.output.read_text(encoding='utf-8'))
    merged = {key(r): r for r in existing['locations']}
    incoming = {}
    for path in args.inputs:
        if path.stat().st_size > 64 * 1024 * 1024:
            raise ValueError(f'Input exceeds 64 MiB: {path}')
        for record in records(json.loads(path.read_text(encoding='utf-8'))):
            identity = key(record)
            if identity in incoming and incoming[identity] != record:
                raise ValueError('Conflicting input exports for the same operating part')
            incoming[identity] = record
    if not incoming:
        raise ValueError('Save at least one operating-part policy in Maker first')
    merged.update(incoming)
    result = {'format': 'diamond-grab-locations', 'version': 1, 'locations': list(merged.values())}
    # Same directory as destination ensures an atomic same-volume replacement.
    args.output.parent.mkdir(parents=True, exist_ok=True)
    candidate = args.output.with_name(args.output.name + '.' + uuid.uuid4().hex + '.incoming')
    try:
        candidate.write_text(json.dumps(result, indent=2, allow_nan=False) + '\n', encoding='utf-8')
        subprocess.run([str(args.checker), '--grab-locations', str(candidate), str(ROOT / 'data')], check=True)
        os.replace(candidate, args.output)
    finally:
        candidate.unlink(missing_ok=True)
    print(f'Imported {len(incoming)} authored operating parts into {args.output}')
    print('Run the normal custom-fast build to deploy. Source motion and poses were not changed.')


if __name__ == '__main__':
    main()
