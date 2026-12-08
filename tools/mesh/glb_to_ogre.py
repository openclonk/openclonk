#!/usr/bin/env python3
"""Convert a glTF 2.0 (.glb) file into OpenClonk Ogre binary .mesh + .skeleton.

Zero external dependencies (Python stdlib only). Matches OpenClonk's binary
chunk format defined in src/lib/StdMeshLoaderBinaryChunks.h:
  - Mesh:     [MeshSerializer_v1.41] (little-endian)
  - Skeleton: [Serializer_v1.10]     (little-endian)

Coordinate system: glTF 2.0 (+Y up, right-handed) matches OpenClonk's Ogre
coordinate system identically (verified against WoodenCabin.mesh bounds).
UVs: glTF 2.0 (origin top-left) matches Ogre texture coordinates identically.
"""
from __future__ import annotations

import argparse
import json
import math
import pathlib
import struct
from typing import Any


# --- glTF binary accessor decoding ---

COMPONENT_FMT = {
    5120: ("b", 1),  # BYTE
    5121: ("B", 1),  # UNSIGNED_BYTE
    5122: ("h", 2),  # SHORT
    5123: ("H", 2),  # UNSIGNED_SHORT
    5125: ("I", 4),  # UNSIGNED_INT
    5126: ("f", 4),  # FLOAT
}

TYPE_COUNT = {
    "SCALAR": 1,
    "VEC2": 2,
    "VEC3": 3,
    "VEC4": 4,
    "MAT4": 16,
}


def load_glb(path: pathlib.Path) -> tuple[dict[str, Any], bytes]:
    raw = path.read_bytes()
    magic, version, _length = struct.unpack_from("<III", raw, 0)
    if magic != 0x46546C67 or version != 2:
        raise ValueError(f"Not a glTF 2.0 .glb file: {path}")
    pos = 12
    gltf_json = None
    bin_chunk = b""
    while pos + 8 <= len(raw):
        clen, ctype = struct.unpack_from("<II", raw, pos)
        cdata = raw[pos + 8: pos + 8 + clen]
        if ctype == 0x4E4F534A:  # JSON
            gltf_json = json.loads(cdata.decode("utf-8"))
        elif ctype == 0x004E4942:  # BIN
            bin_chunk = cdata
        pos += 8 + clen
    if gltf_json is None:
        raise ValueError(f"Missing JSON chunk in {path}")
    req_exts = gltf_json.get("extensionsRequired", [])
    if req_exts:
        raise ValueError(f"Unsupported required glTF extensions in {path}: {req_exts}")
    return gltf_json, bin_chunk


def read_accessor(gltf: dict, bin_data: bytes, acc_idx: int) -> list[Any]:
    acc = gltf["accessors"][acc_idx]
    if "sparse" in acc:
        raise ValueError(f"Sparse glTF accessor {acc_idx} is not supported")
    if "bufferView" not in acc:
        raise ValueError(f"Accessor {acc_idx} has no bufferView (zero-filled accessors not supported)")
    bv = gltf["bufferViews"][acc["bufferView"]]
    fmt_char, comp_sz = COMPONENT_FMT[acc["componentType"]]
    n_comp = TYPE_COUNT[acc["type"]]
    count = acc["count"]
    offset = bv.get("byteOffset", 0) + acc.get("byteOffset", 0)
    stride = bv.get("byteStride", comp_sz * n_comp)
    normalized = acc.get("normalized", False)

    out = []
    elem_fmt = "<" + (fmt_char * n_comp)
    ctype = acc["componentType"]
    for i in range(count):
        vals = struct.unpack_from(elem_fmt, bin_data, offset + i * stride)
        if normalized:
            if ctype == 5120:
                vals = tuple(max(v / 127.0, -1.0) for v in vals)
            elif ctype == 5121:
                vals = tuple(v / 255.0 for v in vals)
            elif ctype == 5122:
                vals = tuple(max(v / 32767.0, -1.0) for v in vals)
            elif ctype == 5123:
                vals = tuple(v / 65535.0 for v in vals)
        out.append(vals[0] if n_comp == 1 else vals)
    return out


# --- Math helpers (quaternions in xyzw order, 4x4 column-major / row-major) ---

def quat_inv(q: tuple[float, float, float, float]) -> tuple[float, float, float, float]:
    x, y, z, w = q
    n2 = x * x + y * y + z * z + w * w
    if n2 < 1e-12:
        return (0.0, 0.0, 0.0, 1.0)
    return (-x / n2, -y / n2, -z / n2, w / n2)


def quat_mul(a: tuple[float, float, float, float], b: tuple[float, float, float, float]) -> tuple[float, float, float, float]:
    ax, ay, az, aw = a
    bx, by, bz, bw = b
    return (
        aw * bx + ax * bw + ay * bz - az * by,
        aw * by - ax * bz + ay * bw + az * bx,
        aw * bz + ax * by - ay * bx + az * bw,
        aw * bw - ax * bx - ay * by - az * bz,
    )


def quat_norm(q: tuple[float, float, float, float]) -> tuple[float, float, float, float]:
    x, y, z, w = q
    n = math.sqrt(x * x + y * y + z * z + w * w)
    if n < 1e-12:
        return (0.0, 0.0, 0.0, 1.0)
    return (x / n, y / n, z / n, w / n)


def mat4_identity() -> list[list[float]]:
    return [
        [1.0, 0.0, 0.0, 0.0],
        [0.0, 1.0, 0.0, 0.0],
        [0.0, 0.0, 1.0, 0.0],
        [0.0, 0.0, 0.0, 1.0],
    ]


def mat4_is_identity(m: list[list[float]], eps: float = 1e-4) -> bool:
    ident = mat4_identity()
    return all(abs(m[r][c] - ident[r][c]) <= eps for r in range(4) for c in range(4))


def mat4_mul(a: list[list[float]], b: list[list[float]]) -> list[list[float]]:
    return [
        [sum(a[r][k] * b[k][c] for k in range(4)) for c in range(4)]
        for r in range(4)
    ]


def node_local_matrix(node: dict) -> list[list[float]]:
    if "matrix" in node:
        # glTF matrices are column-major 16-float arrays
        cm = node["matrix"]
        return [[float(cm[c * 4 + r]) for c in range(4)] for r in range(4)]
    tx, ty, tz = [float(x) for x in node.get("translation", [0.0, 0.0, 0.0])]
    qx, qy, qz, qw = quat_norm(tuple(float(x) for x in node.get("rotation", [0.0, 0.0, 0.0, 1.0])))
    sx, sy, sz = [float(x) for x in node.get("scale", [1.0, 1.0, 1.0])]
    xx, yy, zz = qx * qx, qy * qy, qz * qz
    xy, xz, yz = qx * qy, qx * qz, qy * qz
    wx, wy, wz = qw * qx, qw * qy, qw * qz
    return [
        [(1.0 - 2.0 * (yy + zz)) * sx, (2.0 * (xy - wz)) * sy, (2.0 * (xz + wy)) * sz, tx],
        [(2.0 * (xy + wz)) * sx, (1.0 - 2.0 * (xx + zz)) * sy, (2.0 * (yz - wx)) * sz, ty],
        [(2.0 * (xz - wy)) * sx, (2.0 * (yz + wx)) * sy, (1.0 - 2.0 * (xx + yy)) * sz, tz],
        [0.0, 0.0, 0.0, 1.0],
    ]


def transform_point(m: list[list[float]], p: tuple[float, float, float]) -> tuple[float, float, float]:
    x, y, z = p
    return (
        m[0][0] * x + m[0][1] * y + m[0][2] * z + m[0][3],
        m[1][0] * x + m[1][1] * y + m[1][2] * z + m[1][3],
        m[2][0] * x + m[2][1] * y + m[2][2] * z + m[2][3],
    )


def transform_normal(m: list[list[float]], n: tuple[float, float, float]) -> tuple[float, float, float]:
    x, y, z = n
    nx = m[0][0] * x + m[0][1] * y + m[0][2] * z
    ny = m[1][0] * x + m[1][1] * y + m[1][2] * z
    nz = m[2][0] * x + m[2][1] * y + m[2][2] * z
    ln = math.sqrt(nx * nx + ny * ny + nz * nz)
    return (nx / ln, ny / ln, nz / ln) if ln > 1e-12 else (0.0, 1.0, 0.0)


# --- Ogre binary chunk builder ---

def pack_str(s: str) -> bytes:
    return s.encode("utf-8") + b"\x0a"


def pack_chunk(cid: int, payload: bytes) -> bytes:
    return struct.pack("<HI", cid, 6 + len(payload)) + payload


def build_geometry_chunk(
    positions: list[tuple[float, float, float]],
    normals: list[tuple[float, float, float]],
    uvs: list[tuple[float, float]],
) -> bytes:
    vcount = len(positions)
    elems = b"".join([
        pack_chunk(0x5110, struct.pack("<HHHHH", 0, 2, 1, 0, 0)),   # Pos Float3 @ 0
        pack_chunk(0x5110, struct.pack("<HHHHH", 0, 2, 4, 12, 0)),  # Norm Float3 @ 12
        pack_chunk(0x5110, struct.pack("<HHHHH", 0, 1, 7, 24, 0)),  # UV0 Float2 @ 24
    ])
    vdecl = pack_chunk(0x5100, elems)

    vdata = bytearray(vcount * 32)
    for i in range(vcount):
        px, py, pz = positions[i]
        nx, ny, nz = normals[i]
        u, v = uvs[i]
        struct.pack_into("<ffffffff", vdata, i * 32, px, py, pz, nx, ny, nz, u, v)

    vb_data = pack_chunk(0x5210, bytes(vdata))
    vb = pack_chunk(0x5200, struct.pack("<HH", 0, 32) + vb_data)
    return pack_chunk(0x5000, struct.pack("<I", vcount) + vdecl + vb)


def build_ogre_skeleton(gltf: dict, bin_data: bytes, skin_idx: int) -> tuple[bytes, dict[int, int], list[str]]:
    """Build Ogre [Serializer_v1.10] .skeleton bytes from a glTF skin + animations."""
    skin = gltf["skins"][skin_idx]
    joints: list[int] = skin["joints"]
    nodes = gltf.get("nodes", [])

    node_to_handle = {node_idx: h for h, node_idx in enumerate(joints)}

    node_parent: dict[int, int] = {}
    for p_idx, node in enumerate(nodes):
        for c_idx in node.get("children", []):
            node_parent[c_idx] = p_idx

    # Validate that any non-joint parent above root joints has identity transform
    for n_idx in joints:
        p = node_parent.get(n_idx)
        while p is not None and p not in node_to_handle:
            if not mat4_is_identity(node_local_matrix(nodes[p])):
                raise ValueError(
                    f"Armature ancestor node '{nodes[p].get('name', p)}' has a non-identity transform; "
                    "apply transforms on the Armature object in Blender before exporting."
                )
            p = node_parent.get(p)

    bind_trs: dict[int, tuple[tuple[float, float, float], tuple[float, float, float, float], tuple[float, float, float]]] = {}
    chunks = [struct.pack("<H", 0x1000) + pack_str("[Serializer_v1.10]")]

    for h, n_idx in enumerate(joints):
        node = nodes[n_idx]
        name = node.get("name", f"Bone_{h}")
        pos = tuple(float(x) for x in node.get("translation", [0.0, 0.0, 0.0]))
        rot = quat_norm(tuple(float(x) for x in node.get("rotation", [0.0, 0.0, 0.0, 1.0])))
        scl = tuple(float(x) for x in node.get("scale", [1.0, 1.0, 1.0]))
        bind_trs[n_idx] = (pos, rot, scl)

        payload = pack_str(name) + struct.pack("<H", h) + struct.pack("<fff", *pos) + struct.pack("<ffff", *rot)
        if any(abs(s - 1.0) > 1e-4 for s in scl):
            payload += struct.pack("<fff", *scl)
        chunks.append(pack_chunk(0x2000, payload))

    # Bone hierarchy (0x3000)
    for h, n_idx in enumerate(joints):
        p_node = node_parent.get(n_idx)
        if p_node in node_to_handle:
            chunks.append(pack_chunk(0x3000, struct.pack("<HH", h, node_to_handle[p_node])))

    # Animations (0x4000 -> 0x4100 -> 0x4110), with chunk sizes including child subchunks
    anim_names: list[str] = []
    for anim in gltf.get("animations", []):
        aname = anim.get("name", "Animation")
        samplers = anim.get("samplers", [])
        per_node: dict[int, dict[str, tuple[list[float], list[Any], str]]] = {}
        min_time = float("inf")
        max_time = 0.0
        for ch in anim.get("channels", []):
            tgt = ch.get("target", {})
            n_idx = tgt.get("node")
            path = tgt.get("path")
            if n_idx not in node_to_handle or path not in ("translation", "rotation", "scale"):
                continue
            samp = samplers[ch["sampler"]]
            interp = samp.get("interpolation", "LINEAR")
            if interp == "CUBICSPLINE":
                raise ValueError(f"CUBICSPLINE interpolation on animation '{aname}' is not supported; bake/sample to LINEAR")
            times = [float(t) for t in read_accessor(gltf, bin_data, samp["input"])]
            vals = read_accessor(gltf, bin_data, samp["output"])
            if times:
                min_time = min(min_time, times[0])
                max_time = max(max_time, times[-1])
            per_node.setdefault(n_idx, {})[path] = (times, vals, interp)

        if not per_node:
            continue

        if min_time == float("inf"):
            min_time = 0.0
        duration = max(0.0, max_time - min_time)
        anim_names.append(aname)

        track_chunks = []
        for n_idx, ch_map in per_node.items():
            h = node_to_handle[n_idx]
            b_pos, b_rot, b_scl = bind_trs[n_idx]
            b_rot_inv = quat_inv(b_rot)

            all_t = sorted({round(t, 5) for times, _, _ in ch_map.values() for t in times})
            if not all_t:
                continue

            def sample_channel(path: str, t: float, default):
                if path not in ch_map:
                    return default
                times, vals, interp = ch_map[path]
                if t <= times[0]:
                    return vals[0]
                if t >= times[-1]:
                    return vals[-1]
                for i in range(len(times) - 1):
                    if times[i] <= t <= times[i + 1]:
                        if interp == "STEP":
                            return vals[i]
                        span = times[i + 1] - times[i]
                        alpha = (t - times[i]) / span if span > 1e-8 else 0.0
                        a, b = vals[i], vals[i + 1]
                        if path == "rotation":
                            dot = sum(x * y for x, y in zip(a, b))
                            if dot < 0.0:
                                b = tuple(-y for y in b)
                            return quat_norm(tuple(x * (1.0 - alpha) + y * alpha for x, y in zip(a, b)))
                        return tuple(x * (1.0 - alpha) + y * alpha for x, y in zip(a, b))
                return vals[-1]

            kf_chunks = []
            for t in all_t:
                kf_pos = sample_channel("translation", t, b_pos)
                kf_rot = quat_norm(sample_channel("rotation", t, b_rot))
                kf_scl = sample_channel("scale", t, b_scl)

                d_rot = quat_norm(quat_mul(b_rot_inv, kf_rot))
                d_pos = (kf_pos[0] - b_pos[0], kf_pos[1] - b_pos[1], kf_pos[2] - b_pos[2])
                d_scl = (
                    kf_scl[0] / b_scl[0] if abs(b_scl[0]) > 1e-6 else 1.0,
                    kf_scl[1] / b_scl[1] if abs(b_scl[1]) > 1e-6 else 1.0,
                    kf_scl[2] / b_scl[2] if abs(b_scl[2]) > 1e-6 else 1.0,
                )
                kf_payload = struct.pack("<f", max(0.0, t - min_time)) + struct.pack("<ffff", *d_rot) + struct.pack("<fff", *d_pos)
                if any(abs(s - 1.0) > 1e-4 for s in d_scl):
                    kf_payload += struct.pack("<fff", *d_scl)
                kf_chunks.append(pack_chunk(0x4110, kf_payload))

            track_chunks.append(pack_chunk(0x4100, struct.pack("<H", h) + b"".join(kf_chunks)))

        chunks.append(pack_chunk(0x4000, pack_str(aname) + struct.pack("<f", duration) + b"".join(track_chunks)))

    return b"".join(chunks), node_to_handle, anim_names


def convert_glb_to_ogre(
    glb_path: pathlib.Path,
    out_mesh: pathlib.Path,
    out_skeleton: pathlib.Path | None = None,
) -> dict[str, Any]:
    gltf, bin_data = load_glb(glb_path)
    meshes = gltf.get("meshes", [])
    nodes = gltf.get("nodes", [])
    if not meshes:
        raise ValueError(f"No meshes in {glb_path}")
    materials = gltf.get("materials", [])
    skins = gltf.get("skins", [])
    if len(skins) > 1:
        raise ValueError(f"Multiple glTF skins ({len(skins)}) in {glb_path}; OpenClonk supports one skeleton per mesh")

    has_skin = len(skins) == 1
    skel_filename = None
    anim_names: list[str] = []
    node_to_handle: dict[int, int] = {}
    bone_count = 0

    if has_skin:
        if out_skeleton is None:
            out_skeleton = out_mesh.with_suffix(".skeleton")
        skel_bytes, node_to_handle, anim_names = build_ogre_skeleton(gltf, bin_data, 0)
        out_skeleton.parent.mkdir(parents=True, exist_ok=True)
        out_skeleton.write_bytes(skel_bytes)
        skel_filename = out_skeleton.name
        bone_count = len(skins[0]["joints"])

    # Walk scene nodes to compute world transforms & parent joint links
    node_parent: dict[int, int] = {}
    for p_idx, node in enumerate(nodes):
        for c_idx in node.get("children", []):
            node_parent[c_idx] = p_idx

    world_mats: dict[int, list[list[float]]] = {}

    def get_world_mat(n_idx: int) -> list[list[float]]:
        if n_idx in world_mats:
            return world_mats[n_idx]
        lm = node_local_matrix(nodes[n_idx])
        p = node_parent.get(n_idx)
        wm = mat4_mul(get_world_mat(p), lm) if p is not None else lm
        world_mats[n_idx] = wm
        return wm

    # Determine root nodes from default scene (or all nodes with mesh if no scene)
    mesh_node_indices = [i for i, n in enumerate(nodes) if "mesh" in n]
    if not mesh_node_indices:
        raise ValueError(f"No mesh-instantiating nodes in {glb_path}")

    submesh_chunks = []
    all_positions = []
    used_materials = []
    total_verts = 0
    total_tris = 0

    for n_idx in mesh_node_indices:
        node = nodes[n_idx]
        m = meshes[node["mesh"]]
        is_skinned_node = "skin" in node
        wm = get_world_mat(n_idx)

        # Check if an unskinned mesh is rigidly parented to a skeleton joint
        rigid_joint_handle = None
        if not is_skinned_node and has_skin:
            p = node_parent.get(n_idx)
            if p in node_to_handle:
                rigid_joint_handle = node_to_handle[p]

        for prim in m.get("primitives", []):
            mode = prim.get("mode", 4)
            if mode != 4:
                raise ValueError(f"Unsupported glTF primitive mode {mode} on node '{node.get('name', n_idx)}' (triangles only)")
            attrs = prim["attributes"]
            positions = read_accessor(gltf, bin_data, attrs["POSITION"])
            vcount = len(positions)
            if vcount == 0:
                continue
            normals = (
                read_accessor(gltf, bin_data, attrs["NORMAL"])
                if "NORMAL" in attrs
                else [(0.0, 1.0, 0.0)] * vcount
            )
            uvs = (
                read_accessor(gltf, bin_data, attrs["TEXCOORD_0"])
                if "TEXCOORD_0" in attrs
                else [(0.0, 0.0)] * vcount
            )

            # Bake world transform into unskinned primitives (including rigid bone children)
            if not is_skinned_node and not mat4_is_identity(wm):
                positions = [transform_point(wm, p) for p in positions]
                normals = [transform_normal(wm, n) for n in normals]

            if "indices" in prim:
                indices = read_accessor(gltf, bin_data, prim["indices"])
            else:
                indices = list(range(vcount))

            mat_name = "Material"
            if "material" in prim and prim["material"] < len(materials):
                mat_name = materials[prim["material"]].get("name", "Material")
            if mat_name not in used_materials:
                used_materials.append(mat_name)

            all_positions.extend(positions)
            total_verts += vcount
            total_tris += len(indices) // 3

            idx_32 = any(i > 65535 for i in indices)
            idx_bytes = struct.pack("<" + (f"{len(indices)}I" if idx_32 else f"{len(indices)}H"), *indices)

            geom_chunk = build_geometry_chunk(positions, normals, uvs)
            op_chunk = pack_chunk(0x4010, struct.pack("<H", 4))  # SO_TriList

            bone_assign_chunks = []
            if is_skinned_node and has_skin and "JOINTS_0" in attrs and "WEIGHTS_0" in attrs:
                joints0 = read_accessor(gltf, bin_data, attrs["JOINTS_0"])
                weights0 = read_accessor(gltf, bin_data, attrs["WEIGHTS_0"])
                ba = bytearray()
                for vi in range(vcount):
                    kept = [(int(bi), float(w)) for bi, w in zip(joints0[vi], weights0[vi]) if w > 1e-5]
                    wsum = sum(w for _, w in kept)
                    if wsum > 1e-6:
                        for bi, w in kept:
                            ba += struct.pack("<IHf", vi, bi, w / wsum)
                if ba:
                    bone_assign_chunks.append(pack_chunk(0x4100, bytes(ba)))
            elif rigid_joint_handle is not None:
                ba = bytearray()
                for vi in range(vcount):
                    ba += struct.pack("<IHf", vi, rigid_joint_handle, 1.0)
                bone_assign_chunks.append(pack_chunk(0x4100, bytes(ba)))

            sm_payload = (
                pack_str(mat_name)
                + struct.pack("<B", 0)  # vertices_shared = false
                + struct.pack("<I", len(indices))
                + struct.pack("<B", 1 if idx_32 else 0)
                + idx_bytes
                + geom_chunk
                + op_chunk
                + b"".join(bone_assign_chunks)
            )
            submesh_chunks.append(pack_chunk(0x4000, sm_payload))

    if not all_positions:
        raise ValueError(f"No geometry vertices found in {glb_path}")

    xs = [p[0] for p in all_positions]
    ys = [p[1] for p in all_positions]
    zs = [p[2] for p in all_positions]
    bmin = (min(xs), min(ys), min(zs))
    bmax = (max(xs), max(ys), max(zs))
    rad = max(math.sqrt(x * x + y * y + z * z) for x, y, z in all_positions)
    bounds_chunk = pack_chunk(0x9000, struct.pack("<fffffff", *bmin, *bmax, rad))

    mesh_body = bytearray()
    mesh_body += struct.pack("<B", 1 if has_skin else 0)
    for sc in submesh_chunks:
        mesh_body += sc
    if skel_filename:
        mesh_body += pack_chunk(0x6000, pack_str(skel_filename))
    mesh_body += bounds_chunk

    mesh_bytes = (
        struct.pack("<H", 0x1000)
        + pack_str("[MeshSerializer_v1.41]")
        + pack_chunk(0x3000, bytes(mesh_body))
    )
    out_mesh.parent.mkdir(parents=True, exist_ok=True)
    out_mesh.write_bytes(mesh_bytes)

    return {
        "glb": str(glb_path),
        "mesh": str(out_mesh),
        "skeleton": str(out_skeleton) if skel_filename else None,
        "verts": total_verts,
        "tris": total_tris,
        "submeshes": len(submesh_chunks),
        "materials": used_materials,
        "bones": bone_count,
        "animations": anim_names,
        "bounds_min": [round(x, 2) for x in bmin],
        "bounds_max": [round(x, 2) for x in bmax],
    }


def main():
    ap = argparse.ArgumentParser(description="Convert glTF 2.0 (.glb) to OpenClonk Ogre binary .mesh + .skeleton")
    ap.add_argument("--glb", required=True, help="Input .glb file")
    ap.add_argument("--mesh", required=True, help="Output .mesh file (e.g. Graphics.mesh)")
    ap.add_argument("--skeleton", default=None, help="Output .skeleton file (optional; defaults next to .mesh)")
    args = ap.parse_args()
    res = convert_glb_to_ogre(
        pathlib.Path(args.glb).resolve(),
        pathlib.Path(args.mesh).resolve(),
        pathlib.Path(args.skeleton).resolve() if args.skeleton else None,
    )
    print(json.dumps(res, indent=2))


if __name__ == "__main__":
    main()
