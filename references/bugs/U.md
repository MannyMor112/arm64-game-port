# U. Unity runtime swap and asset conversion (run 8, Project Digimon Rumble Arena Remake; companion to [15](../15-unity-games.md))
Device: Galaxy S23. Builds 1-5 found these; build 6 is device-run without them. Tools: [`kit/unity-swap/`](../../kit/unity-swap/README.md).
- **U1. Lazy reader, truncated source**: `open(path, "wb")` before UnityPy had copied the unmodified objects wrote them as 0 bytes (`globalgamemanagers` 12.6 MB -> 5 KB);
  black screen. Detect: `audit_objects.py`, file size. Fix: serialise first, check, `os.replace`.
- **U2. Windows managed DLLs in an Android player**: engine modules and class library differ per platform. Fix: `unity_swap_managed.py`.
- **U3. OBB silently not mounted**: `unity_obb_guid` in the wrong place. It must be at the zip root and equal the APK's copy.
- **U4. OBB over 2 GiB**: the 32-bit zip reader seeks with a signed long. Fix: main + patch, `.splitN` for big assets.
- **U5. Serialized files keep the desktop platform id** (19 instead of 13): patch every file, not only the global one.
- **U6. Injected keys do nothing**: `KeyEvent` with source 0 is dropped by the native input code. Use `SOURCE_KEYBOARD` on the virtual keyboard.
- **U7. `Internal-ErrorShader.shader could not be loaded`, then SIGSEGV on the main thread**: `unity default resources` is looked up at the Data root and must be Unity's Android file.
- **U8. Valid GLSL in the wrong container**: separate vertex and fragment programs, stage count 2, wrong matrix and texture types. Crash or nothing drawn. Fix:
  `unity_shaders_gles3.py`; gate against Unity's own output (T31).
- **U9. Smeared, repeated or cropped UI after shrinking textures**: sprite rects are in texture pixels (7,104 sprites). Detect: `check_sprites.py`. Fix: `unity_scale_sprites.py`
  (rects, borders, offsets, uvTransform, pixels per unit).
- **U10. `mediump` from a source without precision**: 16-bit depth and position maths on phones, exact on desktop GPUs. Detect: grep the converted source. Fix: `highp`.
  The effect on the device was not isolated (T32).
- **U11. Reversed-Z leftovers**: D3D11 depth conventions in shadow cascades, fog and screen-space shadows. Fix: `depth_conventions()` in the converter.
- **U12. Scenery replaced by huge dark planes, characters fine**: the rebuilt `.resS` held only textures, but meshes and cubemaps stream from it too (5,749 of 6,996 meshes).
  Characters keep their data inline, which hid it. Detect: `check_streams.py`, `render_stage.py`. Fix: the converter keeps them now; `unity_restore_streams.py` repairs old data.
- **U13. New data in the APK has no effect**: OBBs are searched first.
- **U14. Top and bottom of menus cut off on a long phone**: `CanvasScaler` match-width at 4:3 reference. Fix: 16:9 view, centred.
- **U15. "Stuck" menu that is waiting for player 2**: the versus mode needs the second player's Start. Read the input actions; give one pad a player switch.
- **U16. `Resources$NotFoundException` in the `UnityPlayer` constructor**: a hand-made APK lacks the string `game_view_content_description` (and the id `unitySurfaceView`) that
  Unity's build normally adds. Fix: `kit/unity-swap/android/res/values/`.
