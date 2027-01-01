# BatchRendererGroup prototype

Sample 36 draws 20,736 columns using one persistent buffer and four material groups.
Run these commands from the OneDudeEngine root on Windows with OpenGL 4.6.

```powershell
cmake --build build --config RelWithDebInfo --target Sandbox BatchRendererTests
.\Bin\Sandbox.exe 36
```

Press **G** for compute culling, **F** for traditional draws and **P** to pause
the moving strip. The panel shows the most recent camera. GPU candidates count
inputs, since inspecting the final count would require a readback. Shadow
commands accumulate over the splits of that camera.

Pass `cpu`, `gpu`, `deferred` or `fallback` after 36 to select a starting mode.
An optional absolute PNG path freezes the scene, captures the viewport and exits.

```powershell
.\Bin\Sandbox.exe 36 gpu "$PWD\build\brg.png"
.\Bin\BatchRendererTests.exe --gtest_filter=BatchRendererGroupTest.*
.\Bin\BatchRendererTests.exe --gtest_filter=BatchRendererGraphicsTest.*
```

## Adding a group

```cpp
#include <OD/RenderPipeline/BatchRendererGroup.h>

auto owner = scene.AddEntity("Trees");
auto group = OD::BatchRendererGroup::Attach(scene, owner);
auto batch = group->AddBatch();
group->ReserveInstances(batch, 50000);
auto slot = group->AddInstance(batch, mesh, material, chunkId, worldMatrix, worldAabb);
group->UpdateInstance(batch, slot, newMatrix, newAabb);
group->RemoveInstance(batch, slot);
```

Use resource-manager mesh and material references for rendering. Numeric IDs
alone support the CPU benchmark and command builder. The component is runtime
only. Rebuild it when loading a scene. Owner transforms do not affect the
world-space entries. Attach to an auto-collecting static cluster before its first
update to move its collected targets into the group. Unattached clusters keep
their existing behavior.

Batch and slot IDs are local and never reused. Removal leaves a hole to keep
other IDs stable. Recreate the batch when churn is high. Submit mutations before
rendering. Each pre-created batch can have one writer during parallel population.
Finish writing before culling. Culling calls on a group are serialized.

## Visibility and rendering

The default CPU path tests chunks and individual bounds in Taskflow. Use
`settings.gpuCulling = true` to cache candidate ranges and run compute frustum
tests per view. The GPU path participates in camera Hi-Z when the pipeline has
occluders and the material supports it. Shadow splits use their own frusta
and scratch buffers. Set `settings.shadowMaterial` for a custom depth pass.

For custom CPU visibility or LOD selection, assign `onCull`. The callback
receives the camera pass, current frustum and shadow flag. Write local slot
indices to `visibleInstances` and append commands with a registered batch,
mesh and material, plus the starting offset and count. Several commands can
reference the same slot. The callback takes precedence over compute culling.

The default indirect layout is a 96-byte record with a model matrix and two
vec4s for world bounds center and extents. Leave both w components zero.
Binding 0 stores instances and binding 3 stores visible indices. Engine-owned
buffers grow automatically and upload contiguous dirty ranges. With
`SetExternalBuffer`, the caller owns all uploads and must keep the CPU
mirror synchronized. Pass a null buffer to restore automatic uploads.

Use indexed meshes and opaque materials with an INDIRECT variant, such as
`Engine/Shaders/Lit.glsl`. An unsupported mesh, shader or device sends the
whole group through conventional RenderData collection using the registered
instances and standard visibility rules. Keep incompatible materials in a
separate group. Skinned rendering and per-instance editor picking are outside
this prototype.
