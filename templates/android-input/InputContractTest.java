/* InputContractTest.java - run on the build host before shipping an interactive build.
 *
 *   javac -d /tmp/input-test templates/android-input/*.java
 *   java -cp /tmp/input-test InputContractTest
 *
 * Adapt the cases to your own app's input glue; the point is that every interleaving that
 * previously cost a phone round is exercised deterministically here in milliseconds.
 */
public final class InputContractTest {
    private static final float G = 9.81f;
    private static int checks = 0;

    private static void check(boolean ok, String what) {
        checks++;
        if (!ok) throw new AssertionError("FAIL: " + what);
    }

    private static void feed(TiltInput t, float gx, float gy, int rot, int n) {
        /* Derive accelerometer values that the rotation map turns into normalized tilt (gx, gy).
         * ROT_0: sx=-gx*G, sy=-gy*G (tx=gx, ty=gy). */
        for (int i = 0; i < n; i++) {
            float ax = -gx * G, ay = -gy * G;
            t.sample(ax, ay, rot);
        }
    }

    private static void testInterleavedSources() {
        KeyState k = new KeyState();
        final int LEFT = 0xCB, UP = 0xC8;
        k.setHeld(LEFT, true);
        k.setMotion(UP, true);
        /* next sensor callback at rest clears only motion; the held button stays down */
        k.setMotion(LEFT, false);
        check(k.merged(LEFT) == KeyState.DOWN, "sensor update must not clear held arrow");
        check(k.merged(UP) == KeyState.DOWN, "motion key still set");
        k.setMotion(UP, false);
        check(k.merged(LEFT) == KeyState.DOWN, "held key survives motion clear");
        k.clearHeld();
        check(k.merged(LEFT) == 0, "clearHeld releases explicit keys");
        k.setMotion(UP, true);
        check(k.merged(UP) == KeyState.DOWN, "clearHeld leaves motion bank alone");
    }

    private static void testRecalibrateOnGameplayEntry() {
        TiltInput t = new TiltInput();
        /* launch/launcher pose: tilted -0.35g in X; menu is active=false, so no output */
        feed(t, -0.35f, 0f, TiltInput.ROT_0, 40);
        check(t.outX() == 0f && t.dirX() == 0, "menus mute tilt");
        /* gameplay starts held in a different pose: 0.30g in X. Must zero against the new pose */
        t.setActive(true);
        feed(t, 0.30f, 0f, TiltInput.ROT_0, 16);
        check(t.isCalibrated(), "calibrated after CAL_SAMPLES gameplay samples");
        check(t.outX() == 0f && t.outY() == 0f && t.dirX() == 0 && t.dirY() == 0,
              "no constant drift from launcher pose after race calibration");
        feed(t, 0.30f, 0f, TiltInput.ROT_0, 30);
        check(t.dirX() == 0 && t.outX() == 0f, "resting racing pose stays neutral");
    }

    private static void testHysteresisAndRotation() {
        TiltInput t = new TiltInput();
        t.setActive(true);
        feed(t, 0f, 0f, TiltInput.ROT_0, 16);
        feed(t, 0.20f, 0f, TiltInput.ROT_0, 20);
        check(t.dirX() == 1 && t.outX() >= TiltInput.MIN_OUT, "tilt right engages");
        feed(t, 0.05f, 0f, TiltInput.ROT_0, 40);
        check(t.dirX() == 1, "hysteresis holds above RELEASE");
        feed(t, 0.01f, 0f, TiltInput.ROT_0, 80);
        check(t.dirX() == 0 && t.outX() == 0f, "returns neutral below RELEASE");
        feed(t, 0.20f, 0f, TiltInput.ROT_0, 20);
        check(t.dirX() == 1, "engages before rotation");
        /* display rotation changes (e.g. portrait launcher -> landscape): baseline discarded */
        t.sample(0f, 0f, TiltInput.ROT_90);
        check(!t.isCalibrated() && t.outX() == 0f && t.dirX() == 0, "rotation resets calibration");
        /* landscape pose baseline, then rest: no lingering direction */
        feed(t, 0f, 0f, TiltInput.ROT_90, 16);
        feed(t, 0f, 0f, TiltInput.ROT_90, 30);
        check(t.dirX() == 0 && t.outX() == 0f, "no drift after rotation recalibration");
        t.setActive(false);
        feed(t, 0.25f, 0f, TiltInput.ROT_90, 20);
        check(t.outX() == 0f && t.outY() == 0f, "deactivating mutes output");
    }

    public static void main(String[] args) {
        testInterleavedSources();
        testRecalibrateOnGameplayEntry();
        testHysteresisAndRotation();
        System.out.println("InputContractTest: PASS " + checks + "/" + checks);
    }
}
