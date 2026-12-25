# templates/android-input

Small, dependency-free Java templates for the parts of Android touch/motion input that are fully testable on the build host
(gate **GH**, docs 08 s3c, bug classes A45-A49/T37). Copy/adapt into the app's input glue; they import no Android classes.

| File | What it shows |
|---|---|
| `KeyState.java` | Separate `motion[]` and `held[]` key banks. Sensor callbacks write only `motion`; touch/tap/physical/scripted keys write only `held`; the game's poll reads `merged(dik) = motion | held`. A sensor update can never clear a held button. Clear each bank only from its own source. |
| `TiltInput.java` | Host-testable tilt calibration/filter: active only during gameplay (zero in menus), ~16-sample (~200 ms) baseline of the actual hold pose on gameplay entry, baseline discarded on display-rotation change or resume, hysteresis (engage/release), output zero during calibration and while menus are shown, direction map by display rotation. |
| `InputContractTest.java` | Deterministic cases for every interleaving that cost a device round: sensor callback during a held button, gameplay entry from a different pose than launch, rotation reset, hysteresis, menu mute, no constant drift. |

```sh
javac -d /tmp/input-test templates/android-input/*.java
java -cp /tmp/input-test InputContractTest
# InputContractTest: PASS 16/16
```

Adapt `InputContractTest.java` to your own app glue (button map, mode switch, pause/resume) and add a layout test that checks
overlay hit rectangles in the view's local coordinates at 16:9, 20:9 and with a display-cutout inset. Label the result
**functionally tested (host)**. This does not replace the device gate (G9): the phone still verifies touch hardware, panel,
audio and feel.
