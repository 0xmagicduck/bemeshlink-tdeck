# Vendored MeshCore companion code

`MyMesh.*` and `DataStore.*` are copied from `examples/companion_radio` of
[MeshCore](https://github.com/meshcore-dev/MeshCore) tag `companion-v1.19.0` (MIT, see
`docs/MESHCORE-LICENSE.txt`). They keep the MeshCore companion protocol over BLE, so the official
phone apps still work alongside the on-device UI.

Local changes, all marked `BeMeshLink`:
- `MyMesh.h`: `friend class MeshApiBridge;` so `src/core/mesh_bridge.h` can reach private state.
- `MyMesh.h`: `extern MyMesh& the_mesh;` (a reference): `src/main.cpp` builds the object in PSRAM.
- `MyMesh.{h,cpp}`: `contactsDirty()` arms the lazy contacts save without ever postponing it
  (30 s for what the radio hears, 5 s for what a person changes).
- `MyMesh.cpp`: `mesh_reboot_tap` before the `CMD_REBOOT` reboot and the text CLI reboot and
  poweroff.
- `DataStore.cpp`: `prefs.json` is written aside then swapped in, like contacts; `formatFileSystem()`
  suspends the loop watchdog.
- `MyMesh.cpp`: `mesh_rx_tap` at the top of `logRxRaw()` and `mesh_response_tap` at the top of
  `onContactResponse()`.
- `MyMesh.cpp`: `mesh_signed_author` set around `queueMessage()` in `onSignedMessageRecv()` (room posts).

To update: copy the four files from the new tag, re-apply these changes, bump the tag in
`platformio.ini`.
