"""Build convex collision input from nif_mcp GLB exports (never reads/writes NIF).

Each render piece gets a convex hull. Stick magazines have no through-hole;
keeping the base extension and cartridge separate preserves their stepped edges.
The original NIF retains its render geometry/materials through the MCP pipeline.
"""
import json
import struct
import sys
from pathlib import Path
import numpy as np
from scipy.spatial import ConvexHull
from scipy.spatial.transform import Rotation


def prepare(path):
    data = path.read_bytes()
    length = struct.unpack_from('<I', data, 12)[0]
    doc = json.loads(data[20:20 + length])
    binary = data[28 + length:]
    hulls, report = [], []

    def visit(index, parent):
        node = doc['nodes'][index]
        local = np.eye(4)
        if 'matrix' in node:
            local = np.array(node['matrix']).reshape(4, 4).T
        else:
            local[:3, :3] = Rotation.from_quat(node.get('rotation', [0, 0, 0, 1])).as_matrix() @ np.diag(node.get('scale', [1, 1, 1]))
            local[:3, 3] = node.get('translation', [0, 0, 0])
        world = parent @ local
        if 'mesh' in node:
            for primitive in doc['meshes'][node['mesh']]['primitives']:
                accessor = doc['accessors'][primitive['attributes']['POSITION']]
                assert accessor['componentType'] == 5126 and accessor['type'] == 'VEC3'
                view = doc['bufferViews'][accessor['bufferView']]
                points = np.ndarray((accessor['count'], 3), dtype='<f4', buffer=binary,
                                    offset=view.get('byteOffset', 0) + accessor.get('byteOffset', 0),
                                    strides=(view.get('byteStride', 12), 4)).astype(float)
                points = points @ world[:3, :3].T + world[:3, 3]
                # nif_mcp/NifSkope exports FO4 Z-up as glTF Y-up metres.
                points = points[:, [0, 2, 1]] * np.array([1, -1, 1]) * (64 / .9144)
                points = np.unique(np.round(points, 5), axis=0)
                hull = ConvexHull(points)
                support = points[hull.vertices]
                assert 4 <= len(support) <= 4096
                hulls.append({'points': support.tolist()})
                report.append({'name': node.get('name'), 'points': len(support),
                               'minimum': points.min(axis=0).tolist(), 'maximum': points.max(axis=0).tolist()})
        for child in node.get('children', []):
            visit(child, world)

    for root in doc['scenes'][doc.get('scene', 0)]['nodes']:
        visit(root, np.eye(4))
    capacity = int(path.stem.split('-')[0])
    # Explicit physical tuning, not an ammunition ledger: polymer/steel body
    # plus nominal loaded cartridge mass, proportional to authored capacity.
    mass = .08 + .0015 * capacity + (capacity * .012 if path.stem.endswith('full') else 0)
    payload = {'hulls': hulls, 'havokScale': 70, 'precision': .0001,
               'radius': .0005, 'layer': 4, 'material': 346811165, 'mass': mass}
    path.with_suffix('.hulls.json').write_text(json.dumps(payload, separators=(',', ':')) + '\n')
    path.with_suffix('.geometry.json').write_text(json.dumps({'massKg': mass, 'pieces': report}, indent=2) + '\n')
    print(path.stem, 'hulls', len(hulls), 'points', [len(h['points']) for h in hulls])


if __name__ == '__main__':
    for path in sorted(Path(sys.argv[1]).glob('*.glb')):
        prepare(path)
