# Meshy models for OpenClonk

Use this route when the user has Meshy and wants a generated 3D asset. Follow [Custom objects](custom-objects.md) for the definition and [Wrapping](wrapping.md) for movement.

1. Check the connected account and the cost of each generation. Keep task IDs so you can resume polling or download again without spending credits on another generation.
2. Start with a clear, isolated reference. For a fish, show a straight body in side view with separate fins, an extended tail and no water, bubbles or glow. Check the silhouette at game size before generating the mesh.
3. Generate a textured, low-poly model. A few thousand triangles are a useful starting point for a small creature. Inspect both sides, UVs and actual triangle count. Keep the source GLB and any conversion scripts outside the runtime group.
4. Check that the rigging service supports the anatomy. For unsupported shapes, rig the downloaded model locally. A fish can use four joints from head to tail. Blend weights along the body, include the fins, and delay each joint's bend a little more toward the tail. Match the first and last pose for a seamless loop.
5. Size the model in game pixels. In the final Ogre mesh, +Y points up and -Z points screen right. Check orientation in game before adjusting the rig. Rotate normals with positions and keep joints in the same coordinate system.
6. Use [the Blender exporter](../../mesh/export_asset.py) for a rigged Blender scene or [the GLB converter](../../mesh/glb_to_ogre.py) for a compatible GLB. Match the skeleton filename embedded in `Graphics.mesh`, the clip names used by `PlayAnimation`, and the material and texture names in `Scene.material`. Check filename case.
7. [Capture in game](testing.md) at two animation phases and both facings. Check scale, clipping, transparent surfaces and lighting against the real landscape. Use `SetClrModulation` for variable opacity and particles for short flashes so they can respond to gameplay.
