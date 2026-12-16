#!/usr/bin/env python3
"""
dae_to_collision.py - turn a visual track .dae into a clean collision OBJ for Chrono.
Reads the COLLADA XML directly (triangles, polylist, polygons; node transforms;
skinned meshes in bind pose), so it does not depend on pycollada.

Setup (once):
    pip3 install trimesh numpy
    pip3 install fast-simplification        # optional, only for --target-faces

Step 1 - see what's inside:
    python3 dae_to_collision.py track.dae --list

Step 2 - keep only drivable pieces (regex on piece name OR material name),
         weld, clean, scale, rotate to Z-up, write one OBJ:
    python3 dae_to_collision.py track.dae -o track_collision.obj \
        --keep "road|dirt|grass|sand" --drop "tree|sign|shadow|water|sky" \
        --scale 0.01 --zup

Options:
    --weld 0.001        merge vertices closer than this (source units, before --scale)
    --target-faces N    decimate to roughly N triangles (needs fast-simplification)
    --split             also write one OBJ per kept piece next to the output
    --zup               rotate (x,y,z)->(x,-z,y); only applied if the file says Y_UP
"""
import argparse
import math
import os
import re
import sys
import xml.etree.ElementTree as ET
from collections import Counter

try:
    import numpy as np
    import trimesh
except ImportError:
    sys.exit("missing dependencies: pip3 install trimesh numpy")


# ------------------------------------------------------------------ COLLADA reading
def child(el, name):
    for c in el:
        if c.tag == name:
            return c
    return None


def children(el, name):
    return [c for c in el if c.tag == name]


def node_matrix(node):
    m = np.eye(4)
    for el in node:
        t = el.tag
        if t == "matrix":
            m = m @ np.array(el.text.split(), dtype=float).reshape(4, 4)
        elif t == "translate":
            x, y, z = (float(v) for v in el.text.split()[:3])
            T = np.eye(4)
            T[:3, 3] = (x, y, z)
            m = m @ T
        elif t == "scale":
            x, y, z = (float(v) for v in el.text.split()[:3])
            m = m @ np.diag([x, y, z, 1.0])
        elif t == "rotate":
            ax, ay, az, deg = (float(v) for v in el.text.split()[:4])
            n = math.sqrt(ax * ax + ay * ay + az * az)
            if n > 0:
                ax, ay, az = ax / n, ay / n, az / n
                a = math.radians(deg)
                c, s = math.cos(a), math.sin(a)
                R = np.eye(4)
                R[:3, :3] = [
                    [c + ax * ax * (1 - c), ax * ay * (1 - c) - az * s, ax * az * (1 - c) + ay * s],
                    [ay * ax * (1 - c) + az * s, c + ay * ay * (1 - c), ay * az * (1 - c) - ax * s],
                    [az * ax * (1 - c) - ay * s, az * ay * (1 - c) + ax * s, c + az * az * (1 - c)],
                ]
                m = m @ R
    return m


def geometry_primitives(geom):
    """Return [(material_symbol, verts (n,3), faces (m,3))] for one <geometry>."""
    mesh = child(geom, "mesh")
    if mesh is None:
        return []
    sources = {}
    for s in children(mesh, "source"):
        fa = child(s, "float_array")
        if fa is None or not fa.text:
            continue
        arr = np.array(fa.text.split(), dtype=np.float64)
        acc = None
        tc = child(s, "technique_common")
        if tc is not None:
            acc = child(tc, "accessor")
        stride = int(acc.get("stride", "3")) if acc is not None else 3
        arr = arr[: len(arr) // stride * stride].reshape(-1, stride)
        sources[s.get("id")] = arr[:, :3] if stride >= 3 else None
    vert_to_pos = {}
    for v in children(mesh, "vertices"):
        for inp in children(v, "input"):
            if inp.get("semantic") == "POSITION":
                vert_to_pos[v.get("id")] = inp.get("source").lstrip("#")

    out = []
    for prim in mesh:
        if prim.tag not in ("triangles", "polylist", "polygons"):
            continue
        inputs = children(prim, "input")
        if not inputs:
            continue
        stride = max(int(i.get("offset", "0")) for i in inputs) + 1
        vin = next((i for i in inputs if i.get("semantic") == "VERTEX"), None)
        if vin is None:
            continue
        voff = int(vin.get("offset", "0"))
        src_id = vin.get("source").lstrip("#")
        pos = sources.get(vert_to_pos.get(src_id, src_id))
        if pos is None:
            continue

        def corners(p_el):
            if p_el is None or not p_el.text:
                return np.zeros(0, dtype=np.int64)
            p = np.array(p_el.text.split(), dtype=np.int64)
            return p[: len(p) // stride * stride].reshape(-1, stride)[:, voff]

        faces = []
        if prim.tag == "triangles":
            idx = corners(child(prim, "p"))
            faces = idx[: len(idx) // 3 * 3].reshape(-1, 3).tolist()
        elif prim.tag == "polylist":
            idx = corners(child(prim, "p"))
            vc = [int(x) for x in child(prim, "vcount").text.split()]
            k = 0
            for n in vc:
                poly = idx[k:k + n]
                k += n
                faces += [[poly[0], poly[j], poly[j + 1]] for j in range(1, n - 1)]
        else:  # polygons
            for p_el in children(prim, "p"):
                poly = corners(p_el)
                faces += [[poly[0], poly[j], poly[j + 1]] for j in range(1, len(poly) - 1)]
        if faces:
            out.append((prim.get("material") or "", pos, np.array(faces, dtype=np.int64)))
    return out


def load_pieces(path):
    root = ET.parse(path).getroot()
    for el in root.iter():  # strip XML namespaces
        el.tag = el.tag.split("}")[-1]
    ids = {el.get("id"): el for el in root.iter() if el.get("id")}

    up = root.findtext("asset/up_axis") or "Y_UP"
    unit = child(child(root, "asset"), "unit") if child(root, "asset") is not None else None
    info = {"up_axis": up.strip().upper(),
            "unit": float(unit.get("meter", "1")) if unit is not None else 1.0}

    def resolve_geom_id(inst):
        gid = inst.get("url", "").lstrip("#")
        el = ids.get(gid)
        if el is not None and el.tag == "controller":  # skinned mesh: use bind-pose geometry
            skin = child(el, "skin")
            if skin is not None:
                return skin.get("source", "").lstrip("#")
        return gid

    pieces = []

    def emit(geom_id, m, inst):
        geom = ids.get(geom_id)
        if geom is None or geom.tag != "geometry":
            return
        binds = {}
        if inst is not None:
            for im in inst.iter("instance_material"):
                tgt = im.get("target", "").lstrip("#")
                mat_el = ids.get(tgt)
                binds[im.get("symbol")] = (mat_el.get("name") if mat_el is not None else None) or tgt
        name = geom.get("name") or geom.get("id") or ""
        for sym, pos, faces in geometry_primitives(geom):
            v = pos @ m[:3, :3].T + m[:3, 3]
            pieces.append((name, binds.get(sym, sym), trimesh.Trimesh(v, faces, process=False)))

    def walk(node, parent, seen):
        m = parent @ node_matrix(node)
        for c in node:
            if c.tag in ("instance_geometry", "instance_controller"):
                emit(resolve_geom_id(c), m, c)
            elif c.tag == "instance_node":
                ref = ids.get(c.get("url", "").lstrip("#"))
                if ref is not None and id(ref) not in seen:
                    walk(ref, m, seen | {id(ref)})
            elif c.tag == "node":
                walk(c, m, seen)

    scene = None
    ivs = root.find("scene/instance_visual_scene")
    if ivs is not None:
        scene = ids.get(ivs.get("url", "").lstrip("#"))
    if scene is None:
        scene = root.find("library_visual_scenes/visual_scene")
    if scene is not None:
        for n in children(scene, "node"):
            walk(n, np.eye(4), set())

    if not pieces:  # no usable scene graph: take every geometry untransformed
        for g in root.iter("geometry"):
            emit(g.get("id"), np.eye(4), None)
    return pieces, info, root


def explain_empty(root):
    counts = Counter(el.tag for el in root.iter())
    keys = ["geometry", "mesh", "controller", "node", "instance_geometry", "instance_controller",
            "triangles", "polylist", "polygons", "tristrips", "trifans", "lines", "float_array"]
    print("no triangle meshes found. Element counts in this file:", file=sys.stderr)
    for k in keys:
        print(f"  {k:<20}{counts.get(k, 0)}", file=sys.stderr)
    if counts.get("tristrips") or counts.get("trifans"):
        print("This file uses triangle strips/fans, which this script doesn't read yet.", file=sys.stderr)
    elif not counts.get("geometry"):
        print("There is no <geometry> in the file. It may be an animation-only or "
              "external-reference DAE.", file=sys.stderr)


# ------------------------------------------------------------------ cleanup
def matches(pattern, name, mat):
    return bool(re.search(pattern, name, re.I) or re.search(pattern, mat, re.I))


def clean(mesh, weld):
    m = mesh.copy()
    if weld > 0:
        m.vertices = np.round(m.vertices / weld) * weld  # snap to a grid, then merge
    m.merge_vertices()
    m.update_faces(m.nondegenerate_faces())
    m.update_faces(m.unique_faces())
    m.remove_unreferenced_vertices()
    return m


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("dae")
    ap.add_argument("-o", "--out", default="track_collision.obj")
    ap.add_argument("--list", action="store_true")
    ap.add_argument("--keep", default=None)
    ap.add_argument("--drop", default=None)
    ap.add_argument("--scale", type=float, default=1.0)
    ap.add_argument("--zup", action="store_true")
    ap.add_argument("--weld", type=float, default=0.001)
    ap.add_argument("--target-faces", type=int, default=0)
    ap.add_argument("--split", action="store_true")
    args = ap.parse_args()

    pieces, info, root = load_pieces(args.dae)
    print(f"file says: up_axis={info['up_axis']}, unit={info['unit']} m")
    if not pieces:
        explain_empty(root)
        sys.exit(1)

    if args.list:
        print(f"{'#':>3}  {'faces':>8}  {'size (x,y,z)':<32} name | material")
        for i, (name, mat, g) in enumerate(pieces):
            ext = g.bounds[1] - g.bounds[0]
            print(f"{i:>3}  {len(g.faces):>8}  {ext[0]:9.1f} {ext[1]:9.1f} {ext[2]:9.1f}   {name} | {mat}")
        print(f"\n{len(pieces)} pieces, {sum(len(g.faces) for _, _, g in pieces)} faces total")
        return

    kept = [(n, mt, g) for n, mt, g in pieces
            if (not args.keep or matches(args.keep, n, mt))
            and not (args.drop and matches(args.drop, n, mt))]
    if not kept:
        sys.exit("--keep/--drop removed everything; run with --list to see names")

    A = np.eye(3) * args.scale
    if args.zup:
        if info["up_axis"] == "Y_UP":
            A = args.scale * np.array([[1, 0, 0], [0, 0, -1], [0, 1, 0]], dtype=float)  # (x,y,z)->(x,-z,y)
        else:
            print(f"note: file is {info['up_axis']}; no rotation applied")
    xf = np.eye(4)
    xf[:3, :3] = A

    cleaned = []
    for name, mat, g in kept:
        m = clean(g, args.weld)
        m.apply_transform(xf)
        cleaned.append((name or mat or "piece", m))

    combined = trimesh.util.concatenate([m for _, m in cleaned])
    combined.merge_vertices()
    combined.update_faces(combined.nondegenerate_faces())
    combined.remove_unreferenced_vertices()

    if args.target_faces and len(combined.faces) > args.target_faces:
        try:
            combined = combined.simplify_quadric_decimation(face_count=args.target_faces)
        except Exception as e:  # noqa: BLE001
            print(f"decimation skipped ({e}); try: pip3 install fast-simplification", file=sys.stderr)

    combined.export(args.out)
    print(f"wrote {args.out}: {len(combined.vertices)} verts, {len(combined.faces)} faces, "
          f"extents={np.round(combined.extents, 2).tolist()}")

    if args.split:
        base = os.path.splitext(args.out)[0]
        for i, (name, m) in enumerate(cleaned):
            safe = re.sub(r"[^A-Za-z0-9_.-]+", "_", name)[:40] or "piece"
            m.export(f"{base}_{i:02d}_{safe}.obj")
        print(f"wrote {len(cleaned)} per-piece OBJs")


if __name__ == "__main__":
    main()
