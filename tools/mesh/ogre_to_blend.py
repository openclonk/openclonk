#!/usr/bin/env python3
"""Reconstruct modern .blend files directly from compiled OpenClonk Ogre .mesh + .skeleton + Scene.material.

Recovers clean editable Blender sources (geometry, normals, UVs, bone hierarchy,
vertex weights, linear-interpolated animation Actions, and Principled BSDF materials).

Usage:
  /path/to/Blender --background --factory-startup \
    --python tools/mesh/ogre_to_blend.py -- \
    --ocd planet/Objects.ocd/Animals.ocd/Bat.ocd \
    --out /path/to/Bat.blend
"""
import argparse
import json
import math
import pathlib
import re
import struct
import sys
import bpy
import mathutils


class BinaryReader:
    def __init__(self, data: bytes):
        self.data = data
        self.pos = 0
        self.end = len(data)
        # Ogre endianness check: 0x1000 header
        if data[:2] == b"\x00\x10":
            self.endian = "<"
        elif data[:2] == b"\x10\x00":
            self.endian = ">"
        else:
            raise ValueError(f"Invalid Ogre binary header: {data[:4]!r}")

    def read_fmt(self, fmt: str):
        sz = struct.calcsize(self.endian + fmt)
        vals = struct.unpack_from(self.endian + fmt, self.data, self.pos)
        self.pos += sz
        return vals[0] if len(vals) == 1 else vals

    def read_string(self) -> str:
        nl = self.data.index(0x0A, self.pos)
        s = self.data[self.pos:nl].decode("utf-8", errors="replace")
        self.pos = nl + 1
        return s

    def read_chunk_header(self):
        cid = self.read_fmt("H")
        clen = self.read_fmt("I")
        return cid, clen  # clen includes the 6-byte header

    def peek_u16(self):
        return struct.unpack_from(self.endian + "H", self.data, self.pos)[0]


def parse_geometry(r: BinaryReader, chunk_end: int) -> dict:
    vcount = r.read_fmt("I")
    elements = []
    buffers = {}
    while r.pos + 6 <= chunk_end:
        cid, clen = r.read_chunk_header()
        sub_end = min(chunk_end, r.pos - 6 + max(clen, 6))
        if cid == 0x5100:  # Vertex Declaration
            while r.pos + 6 <= sub_end:
                ecid, eclen = r.read_chunk_header()
                esub_end = min(sub_end, r.pos - 6 + max(eclen, 6))
                if ecid == 0x5110:
                    source, vtype, semantic, offset, index = r.read_fmt("HHHHH")
                    elements.append((source, vtype, semantic, offset, index))
                r.pos = esub_end
        elif cid == 0x5200:  # Vertex Buffer
            bind_idx, stride = r.read_fmt("HH")
            while r.pos + 6 <= sub_end:
                bcid, bclen = r.read_chunk_header()
                bsub_end = min(sub_end, r.pos - 6 + max(bclen, 6))
                if bcid == 0x5210:
                    buffers[bind_idx] = (stride, r.data[r.pos:bsub_end])
                r.pos = bsub_end
        r.pos = sub_end

    positions = [(0.0, 0.0, 0.0)] * vcount
    normals = None
    uvs = None

    for source, vtype, semantic, offset, index in elements:
        if source not in buffers:
            continue
        stride, buf = buffers[source]
        if semantic == 1 and vtype == 2:  # Position Float3
            positions = [struct.unpack_from(r.endian + "fff", buf, i * stride + offset) for i in range(vcount)]
        elif semantic == 4 and vtype == 2:  # Normals Float3
            normals = [struct.unpack_from(r.endian + "fff", buf, i * stride + offset) for i in range(vcount)]
        elif semantic == 7 and index == 0 and vtype in (1, 2):  # Texcoords Float2/3
            uvs = []
            for i in range(vcount):
                u, v = struct.unpack_from(r.endian + "ff", buf, i * stride + offset)
                uvs.append((u, 1.0 - v))  # Flip V from Ogre (top-left) to Blender (bottom-left)

    return {"vcount": vcount, "positions": positions, "normals": normals, "uvs": uvs}


def parse_ogre_mesh(mesh_path: pathlib.Path) -> dict:
    r = BinaryReader(mesh_path.read_bytes())
    hdr_id = r.read_fmt("H")
    assert hdr_id == 0x1000
    version = r.read_string()

    result = {
        "version": version,
        "shared_geometry": None,
        "shared_bone_assignments": [],
        "submeshes": [],
        "skeleton_link": None,
    }

    while r.pos + 6 <= r.end:
        cid, clen = r.read_chunk_header()
        chunk_end = min(r.end, r.pos - 6 + max(clen, 6))
        if cid == 0x3000:  # Mesh
            _skeletal = r.read_fmt("B")
            while r.pos + 6 <= chunk_end:
                scid, sclen = r.read_chunk_header()
                sub_end = min(chunk_end, r.pos - 6 + max(sclen, 6))
                if scid == 0x5000:  # Shared geometry
                    result["shared_geometry"] = parse_geometry(r, sub_end)
                elif scid == 0x6000:  # Skeleton link
                    result["skeleton_link"] = r.read_string()
                elif scid == 0x7000:  # Mesh bone assignments
                    while r.pos + 10 <= sub_end:
                        vi, bi, w = r.read_fmt("IHf")
                        result["shared_bone_assignments"].append((vi, bi, w))
                elif scid == 0x4000:  # Submesh
                    mat_name = r.read_string()
                    use_shared = bool(r.read_fmt("B"))
                    idx_count = r.read_fmt("I")
                    idx_32 = bool(r.read_fmt("B"))
                    if idx_32:
                        indices = list(struct.unpack_from(r.endian + f"{idx_count}I", r.data, r.pos))
                        r.pos += idx_count * 4
                    else:
                        indices = list(struct.unpack_from(r.endian + f"{idx_count}H", r.data, r.pos))
                        r.pos += idx_count * 2
                    geom = None
                    op = 4  # SO_TriList
                    bone_assigns = []
                    # Parse submesh child chunks sequentially via peek rather than
                    # trusting sclen: legacy Ogre exporters can over-report 0x4000
                    # chunk length (e.g. +32 bytes), causing r.pos = sub_end to land
                    # in the middle of the following submesh.
                    while r.pos + 6 <= chunk_end and r.peek_u16() in (0x5000, 0x4010, 0x4100, 0x4200):
                        sscid, ssclen = r.read_chunk_header()
                        ss_end = min(chunk_end, r.pos - 6 + max(ssclen, 6))
                        if sscid == 0x5000:
                            geom = parse_geometry(r, ss_end)
                        elif sscid == 0x4010:
                            op = r.read_fmt("H")
                        elif sscid == 0x4100:
                            while r.pos + 10 <= ss_end:
                                vi, bi, w = r.read_fmt("IHf")
                                bone_assigns.append((vi, bi, w))
                        r.pos = ss_end
                    result["submeshes"].append({
                        "material": mat_name,
                        "use_shared": use_shared,
                        "indices": indices,
                        "op": op,
                        "geometry": geom,
                        "bone_assignments": bone_assigns,
                    })
                    continue
                r.pos = sub_end
        r.pos = chunk_end
    return result


def parse_ogre_skeleton(skel_path: pathlib.Path) -> dict:
    r = BinaryReader(skel_path.read_bytes())
    hdr_id = r.read_fmt("H")
    assert hdr_id == 0x1000
    version = r.read_string()

    bones = {}
    parents = {}
    animations = []

    while r.pos + 6 <= r.end:
        start_pos = r.pos
        cid, clen = r.read_chunk_header()
        if cid == 0x2000:  # Bone (advance sequentially; some Ogre exporters under-report clen)
            name = r.read_string()
            handle = r.read_fmt("H")
            pos = r.read_fmt("fff")
            qx, qy, qz, qw = r.read_fmt("ffff")
            # Scale is optional (12 bytes); check if remaining bytes before next valid chunk match
            expected_no_scale = 6 + len(name.encode("utf-8")) + 1 + 2 + 28
            if clen >= expected_no_scale + 12 and r.pos + 12 <= r.end:
                scale = r.read_fmt("fff")
            else:
                scale = (1.0, 1.0, 1.0)
            bones[handle] = {
                "name": name,
                "handle": handle,
                "pos": pos,
                "quat_wxyz": (qw, qx, qy, qz),
                "scale": scale,
            }
        elif cid == 0x3000:  # Bone hierarchy
            child, parent = r.read_fmt("HH")
            parents[child] = parent
        elif cid == 0x4000:  # Animation (subchunks follow sequentially via Peek)
            aname = r.read_string()
            duration = r.read_fmt("f")
            # Optional CID_Animation_BaseInfo (0x4010)
            if r.pos + 6 <= r.end and r.peek_u16() == 0x4010:
                bstart = r.pos
                _, bclen = r.read_chunk_header()
                r.pos = bstart + max(bclen, 6)
            tracks = []
            while r.pos + 6 <= r.end and r.peek_u16() == 0x4100:
                _, _tclen = r.read_chunk_header()
                bone_h = r.read_fmt("H")
                keyframes = []
                while r.pos + 6 <= r.end and r.peek_u16() == 0x4110:
                    kstart = r.pos
                    _, kclen = r.read_chunk_header()
                    t = r.read_fmt("f")
                    qx, qy, qz, qw = r.read_fmt("ffff")
                    tr = r.read_fmt("fff")
                    if kclen >= 6 + 4 + 16 + 12 + 12 and r.pos + 12 <= r.end:
                        sc = r.read_fmt("fff")
                    else:
                        sc = (1.0, 1.0, 1.0)
                    keyframes.append({
                        "time": t,
                        "quat_wxyz": (qw, qx, qy, qz),
                        "trans": tr,
                        "scale": sc,
                    })
                tracks.append({"bone": bone_h, "keyframes": keyframes})
            animations.append({"name": aname, "duration": duration, "tracks": tracks})
        else:
            r.pos = start_pos + max(clen, 6)

    return {"version": version, "bones": bones, "parents": parents, "animations": animations}


def parse_material_textures(ocd_dir: pathlib.Path) -> dict[str, pathlib.Path]:
    """Extract material_name -> diffuse texture path from .material files in the .ocd."""
    mat_map = {}
    for mp in sorted(ocd_dir.glob("*.material")):
        text = mp.read_text(errors="replace")
        cur_mat = None
        for line in text.splitlines():
            m = re.match(r"^\s*material\s+([^\s:{]+)", line)
            if m:
                cur_mat = m.group(1)
            elif cur_mat:
                tm = re.match(r"^\s*texture\s+(\S+)", line)
                if tm and cur_mat not in mat_map:
                    tex_path = ocd_dir / tm.group(1)
                    if tex_path.is_file():
                        mat_map[cur_mat] = tex_path
    return mat_map


def indices_to_tris(indices: list[int], op: int) -> list[tuple[int, int, int]]:
    tris = []
    if op == 4:  # SO_TriList
        for i in range(0, len(indices) - 2, 3):
            a, b, c = indices[i], indices[i + 1], indices[i + 2]
            if a != b and b != c and a != c:
                tris.append((a, b, c))
    elif op == 5:  # SO_TriStrip
        for k in range(len(indices) - 2):
            a, b, c = (indices[k], indices[k + 1], indices[k + 2]) if k % 2 == 0 else (indices[k + 1], indices[k], indices[k + 2])
            if a != b and b != c and a != c:
                tris.append((a, b, c))
    elif op == 6:  # SO_TriFan
        for k in range(1, len(indices) - 1):
            a, b, c = indices[0], indices[k], indices[k + 1]
            if a != b and b != c and a != c:
                tris.append((a, b, c))
    return tris


def _iter_action_fcurves(act):
    if hasattr(act, "fcurves"):
        yield from act.fcurves
    elif hasattr(act, "layers"):
        for layer in act.layers:
            for strip in getattr(layer, "strips", ()):
                for cb in getattr(strip, "channelbags", ()):
                    yield from cb.fcurves


def build_blend_from_ocd(ocd_dir: pathlib.Path, out_blend: pathlib.Path, mesh_name: str | None = None) -> dict:
    if mesh_name:
        mesh_path = ocd_dir / mesh_name
        if not mesh_path.is_file():
            raise FileNotFoundError(f"Mesh not found: {mesh_path}")
    else:
        mesh_files = sorted(ocd_dir.glob("*.mesh"))
        if not mesh_files:
            raise FileNotFoundError(f"No .mesh in {ocd_dir}")
        mesh_path = mesh_files[0]
    mesh_data = parse_ogre_mesh(mesh_path)

    skel_data = None
    if mesh_data["skeleton_link"]:
        sp = ocd_dir / mesh_data["skeleton_link"]
        if sp.is_file():
            skel_data = parse_ogre_skeleton(sp)
        else:
            print(
                f"Warning: skeleton link '{mesh_data['skeleton_link']}' not found in {ocd_dir}",
                file=sys.stderr,
            )
    if skel_data is None:
        skels = sorted(ocd_dir.glob("*.skeleton"))
        if skels:
            skel_data = parse_ogre_skeleton(skels[0])

    mat_textures = parse_material_textures(ocd_dir)

    bpy.ops.wm.read_factory_settings(use_empty=True)
    col = bpy.context.scene.collection

    # 1. Build Armature if skeleton exists
    arm_obj = None
    bone_world_mats = {}
    if skel_data and skel_data["bones"]:
        arm = bpy.data.armatures.new(f"{ocd_dir.stem}_Armature")
        arm_obj = bpy.data.objects.new(f"{ocd_dir.stem}_Armature", arm)
        col.objects.link(arm_obj)
        bpy.context.view_layer.objects.active = arm_obj
        bpy.ops.object.mode_set(mode="EDIT")

        bones = skel_data["bones"]
        parents = skel_data["parents"]

        # Ogre is Y-up (right-handed); Blender is Z-up. Convert via +90 deg X rotation
        # so Blender's glTF export (export_yup=True) round-trips back to identical Ogre space.
        ogre_to_bl = mathutils.Matrix.Rotation(math.pi / 2.0, 4, "X")
        ogre_to_bl_3 = ogre_to_bl.to_3x3()

        def compute_world(h):
            if h in bone_world_mats:
                return bone_world_mats[h]
            b = bones[h]
            loc = mathutils.Matrix.Translation(b["pos"])
            rot = mathutils.Quaternion(b["quat_wxyz"]).to_matrix().to_4x4()
            scl = mathutils.Matrix.Diagonal((*b["scale"], 1.0))
            local_m = loc @ rot @ scl
            if h in parents and parents[h] in bones:
                world_m = compute_world(parents[h]) @ local_m
            else:
                world_m = ogre_to_bl @ local_m
            bone_world_mats[h] = world_m
            return world_m

        edit_bones = {}
        for h in sorted(bones.keys()):
            wm = compute_world(h)
            eb = arm.edit_bones.new(bones[h]["name"])
            head = wm.to_translation()
            eb.head = head
            # Point tail along bone +Y axis with a fixed default length
            y_dir = (wm.to_3x3() @ mathutils.Vector((0.0, 1.0, 0.0))).normalized()
            z_dir = (wm.to_3x3() @ mathutils.Vector((0.0, 0.0, 1.0))).normalized()
            eb.tail = head + (y_dir * 0.5 if y_dir.length > 0.001 else mathutils.Vector((0.0, 0.5, 0.0)))
            if z_dir.length > 0.001:
                eb.align_roll(z_dir)
            edit_bones[h] = eb

        for child_h, parent_h in parents.items():
            if child_h in edit_bones and parent_h in edit_bones:
                edit_bones[child_h].parent = edit_bones[parent_h]

        bpy.ops.object.mode_set(mode="OBJECT")

        # Build Actions from skeleton animations (at 30 fps)
        fps = 30.0
        bpy.context.scene.render.fps = int(fps)
        arm_obj.animation_data_create()

        def reset_pose():
            for pb in arm_obj.pose.bones:
                pb.rotation_mode = "QUATERNION"
                pb.location = (0.0, 0.0, 0.0)
                pb.rotation_quaternion = (1.0, 0.0, 0.0, 0.0)
                pb.scale = (1.0, 1.0, 1.0)

        for anim in skel_data["animations"]:
            reset_pose()
            act = bpy.data.actions.new(anim["name"])
            act.use_fake_user = True
            act.use_frame_range = True
            act.frame_start = 1.0
            act.frame_end = max(1.0, 1.0 + anim["duration"] * fps)
            arm_obj.animation_data.action = act
            for track in anim["tracks"]:
                bh = track["bone"]
                if bh not in bones:
                    continue
                binfo = bones[bh]
                pb = arm_obj.pose.bones.get(binfo["name"])
                if not pb:
                    continue
                pb.rotation_mode = "QUATERNION"
                bind_rot_inv = mathutils.Quaternion(binfo["quat_wxyz"]).inverted()
                bsx, bsy, bsz = binfo["scale"]
                prev_q = None
                for kf in track["keyframes"]:
                    frame = 1.0 + kf["time"] * fps
                    # Ogre keyframe translation is in parent space; rotate into bone rest-local space
                    t_local = bind_rot_inv @ mathutils.Vector(kf["trans"])
                    pb.location = (
                        t_local.x / bsx if abs(bsx) > 1e-6 else t_local.x,
                        t_local.y / bsy if abs(bsy) > 1e-6 else t_local.y,
                        t_local.z / bsz if abs(bsz) > 1e-6 else t_local.z,
                    )
                    q = mathutils.Quaternion(kf["quat_wxyz"])
                    if prev_q is not None and q.dot(prev_q) < 0.0:
                        q = -q
                    prev_q = q.copy()
                    pb.rotation_quaternion = q
                    pb.scale = kf["scale"]
                    pb.keyframe_insert(data_path="location", frame=frame)
                    pb.keyframe_insert(data_path="rotation_quaternion", frame=frame)
                    pb.keyframe_insert(data_path="scale", frame=frame)
            # Match Ogre/OpenClonk linear keyframe interpolation (avoid Bezier ease-in/out)
            for fc in _iter_action_fcurves(act):
                for kp in fc.keyframe_points:
                    kp.interpolation = "LINEAR"
        reset_pose()

    # 2. Build Mesh object (merging submeshes with material slots)
    all_verts = []
    all_normals = []
    has_all_normals = True
    all_faces = []
    all_face_mats = []
    all_uvs = []
    all_weights = []  # (global_vi, bone_handle, weight)

    mat_list = []
    mat_to_slot = {}

    def get_mat_slot(mat_name: str) -> int:
        if mat_name in mat_to_slot:
            return mat_to_slot[mat_name]
        mat = bpy.data.materials.new(mat_name or "Material")
        if bpy.app.version < (5, 0, 0):
            mat.use_nodes = True
        nt = mat.node_tree
        nt.nodes.clear()
        out = nt.nodes.new("ShaderNodeOutputMaterial")
        out.location = (300, 0)
        bsdf = nt.nodes.new("ShaderNodeBsdfPrincipled")
        bsdf.location = (0, 0)
        bsdf.inputs["Roughness"].default_value = 0.85
        nt.links.new(bsdf.outputs["BSDF"], out.inputs["Surface"])
        tex_path = mat_textures.get(mat_name)
        if tex_path is None and len(mat_textures) == 1:
            tex_path = next(iter(mat_textures.values()))
        if tex_path is not None:
            # Copy diffuse texture alongside the reconstructed .blend and link relatively
            out_blend.parent.mkdir(parents=True, exist_ok=True)
            local_tex = out_blend.parent / tex_path.name
            if not local_tex.exists():
                import shutil as _shutil
                _shutil.copy2(tex_path, local_tex)
            tex = nt.nodes.new("ShaderNodeTexImage")
            tex.location = (-320, 0)
            tex.image = bpy.data.images.load(str(local_tex), check_existing=True)
            tex.image.filepath = f"//{local_tex.name}"
            nt.links.new(tex.outputs["Color"], bsdf.inputs["Base Color"])
        idx = len(mat_list)
        mat_list.append(mat)
        mat_to_slot[mat_name] = idx
        return idx

    shared_offset = None
    if mesh_data["shared_geometry"]:
        sg = mesh_data["shared_geometry"]
        shared_offset = 0
        all_verts.extend(sg["positions"])
        if sg["normals"] and len(sg["normals"]) == sg["vcount"]:
            all_normals.extend(sg["normals"])
        else:
            has_all_normals = False
        all_uvs.extend(sg["uvs"] if sg["uvs"] else [(0.0, 0.0)] * sg["vcount"])
        all_weights.extend(mesh_data["shared_bone_assignments"])

    for sm in mesh_data["submeshes"]:
        slot = get_mat_slot(sm["material"])
        if sm["use_shared"]:
            base = shared_offset
        else:
            g = sm["geometry"]
            base = len(all_verts)
            all_verts.extend(g["positions"])
            if g["normals"] and len(g["normals"]) == g["vcount"]:
                all_normals.extend(g["normals"])
            else:
                has_all_normals = False
            all_uvs.extend(g["uvs"] if g["uvs"] else [(0.0, 0.0)] * g["vcount"])
            for vi, bi, w in sm["bone_assignments"]:
                all_weights.append((base + vi, bi, w))
        for a, b, c in indices_to_tris(sm["indices"], sm["op"]):
            all_faces.append((base + a, base + b, base + c))
            all_face_mats.append(slot)

    # Convert Ogre Y-up vertex positions to Blender Z-up: (x, y, z) -> (x, -z, y)
    all_verts_bl = [(x, -z, y) for (x, y, z) in all_verts]
    me = bpy.data.meshes.new(ocd_dir.stem)
    me.from_pydata(all_verts_bl, [], all_faces)
    for m in mat_list:
        me.materials.append(m)
    for p, slot in zip(me.polygons, all_face_mats):
        p.material_index = slot
    if all_uvs:
        uv_layer = me.uv_layers.new(name="UVMap")
        for poly in me.polygons:
            for li in poly.loop_indices:
                vi = me.loops[li].vertex_index
                uv_layer.data[li].uv = all_uvs[vi]
    me.shade_smooth()
    me.update()
    if has_all_normals and len(all_normals) == len(all_verts):
        all_normals_bl = []
        for nx, ny, nz in all_normals:
            v = mathutils.Vector((nx, -nz, ny))
            all_normals_bl.append(tuple(v.normalized()) if v.length > 1e-6 else (0.0, 0.0, 1.0))
        me.normals_split_custom_set_from_vertices(all_normals_bl)

    mesh_obj = bpy.data.objects.new(ocd_dir.stem, me)
    col.objects.link(mesh_obj)

    if arm_obj is not None and skel_data:
        bones = skel_data["bones"]
        vgroups = {}
        for h, b in bones.items():
            vgroups[h] = mesh_obj.vertex_groups.new(name=b["name"])
        for vi, bi, w in all_weights:
            if bi in vgroups and w > 0.0:
                vgroups[bi].add([vi], w, "ADD")
        mod = mesh_obj.modifiers.new(name="Armature", type="ARMATURE")
        mod.object = arm_obj
        mesh_obj.parent = arm_obj

    out_blend.parent.mkdir(parents=True, exist_ok=True)
    bpy.context.preferences.filepaths.save_version = 0
    bpy.ops.wm.save_as_mainfile(filepath=str(out_blend), compress=True, relative_remap=False)

    return {
        "ocd": str(ocd_dir),
        "out": str(out_blend),
        "verts": len(me.vertices),
        "faces": len(me.polygons),
        "submeshes": len(mesh_data["submeshes"]),
        "materials": [m.name for m in mat_list],
        "bones": len(skel_data["bones"]) if skel_data else 0,
        "animations": [a["name"] for a in skel_data["animations"]] if skel_data else [],
    }


def main():
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    ap = argparse.ArgumentParser()
    ap.add_argument("--ocd", required=True, help="Path to .ocd directory containing .mesh")
    ap.add_argument("--mesh", default=None, help="Specific .mesh filename inside --ocd (default: first alphabetically)")
    ap.add_argument("--out", required=True, help="Output .blend path")
    args = ap.parse_args(argv)
    res = build_blend_from_ocd(
        pathlib.Path(args.ocd).resolve(),
        pathlib.Path(args.out).resolve(),
        mesh_name=args.mesh,
    )
    print(json.dumps(res, indent=2))


if __name__ == "__main__":
    main()
