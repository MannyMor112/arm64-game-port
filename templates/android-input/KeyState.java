/* KeyState.java - separate key-state banks for independent input sources.
 *
 * Copy/adapt into the Android input glue. Sensor/motion injection writes motion[]; on-screen
 * buttons, taps, scripted keys and physical keys write held[]. The native poll merges them
 * with OR, so a sensor callback (often 80+ Hz) can never erase a button that is still down,
 * and a button release cannot clear a tilt direction. Keep the merge at the game's poll site.
 */
public final class KeyState {
    public static final int DOWN = 0x80;
    private final int[] motion = new int[256];
    private final int[] held = new int[256];

    public void setMotion(int dik, boolean down) {
        if (dik >= 0 && dik < 256) motion[dik] = down ? DOWN : 0;
    }

    public void setHeld(int dik, boolean down) {
        if (dik >= 0 && dik < 256) held[dik] = down ? DOWN : 0;
    }

    public void clearHeld() {
        for (int i = 0; i < held.length; i++) held[i] = 0;
    }

    public void clearMotion() {
        for (int i = 0; i < motion.length; i++) motion[i] = 0;
    }

    public int motion(int dik) { return (dik >= 0 && dik < 256) ? motion[dik] : 0; }
    public int held(int dik) { return (dik >= 0 && dik < 256) ? held[dik] : 0; }

    /** Value the game's DirectInput poll should return for this key. */
    public int merged(int dik) { return motion(dik) | held(dik); }
}
