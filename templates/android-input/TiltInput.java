/* TiltInput.java - host-testable tilt filter and calibration state machine.
 *
 * Pure Java (no Android imports) so the same logic can be unit-tested on the build host before
 * any phone round. In the Activity, feed Sensor.TYPE_ACCELEROMETER values (m/s^2) and the
 * display rotation (Surface.ROTATION_0/90/180/270 = 0/1/2/3); map dirX()/dirY() to the game's
 * own direction bindings.
 *
 * Contract learned the hard way:
 *  - Calibrate only while gameplay is active, averaging CAL_SAMPLES of the pose the player
 *    actually holds. Launch/launcher/menu pose is not the racing pose.
 *  - Re-zero when entering gameplay and whenever display rotation changes or the app resumes.
 *  - Output zero during calibration and while menus are up (setActive(false)).
 *  - Hysteresis: ENGAGE to start, RELEASE to stop; output never below MIN_OUT (above the
 *    native/game deadband) so the game sees a clean direction.
 */
public final class TiltInput {
    public static final int ROT_0 = 0, ROT_90 = 1, ROT_180 = 2, ROT_270 = 3;
    public static final float ENGAGE = 0.080f;    /* ~4.6 deg */
    public static final float RELEASE = 0.045f;   /* ~2.6 deg */
    public static final float MIN_OUT = 0.060f;
    public static final float ALPHA = 0.65f;
    public static final float DEADBAND = 0.040f;
    private static final int CAL_SAMPLES = 16;    /* ~200 ms at 80 Hz */

    private boolean active = false;
    private int rotation = -1;
    private int calN = 0;
    private float calX = 0, calY = 0, baseX = 0, baseY = 0;
    private float fx = 0, fy = 0;
    private boolean haveBase = false;
    private int dirX = 0, dirY = 0;
    private float outX = 0, outY = 0;

    private void resetCalibration() {
        calN = 0; calX = 0; calY = 0; haveBase = false;
        dirX = 0; dirY = 0; fx = 0; fy = 0; outX = 0; outY = 0;
    }

    /** Call with true when gameplay starts (menu pad hidden) and false while menus are shown. */
    public void setActive(boolean on) {
        if (on == active) return;
        active = on;
        resetCalibration();
    }

    public boolean isActive() { return active; }
    public boolean isCalibrated() { return active && haveBase; }
    public int dirX() { return dirX; }
    public int dirY() { return dirY; }
    public float outX() { return outX; }
    public float outY() { return outY; }

    /** Feed one accelerometer sample (m/s^2) and current display rotation. */
    public void sample(float ax, float ay, int rot) {
        if (rot != rotation) {
            rotation = rot;
            resetCalibration();
        }
        if (!active) {
            outX = outY = 0;
            return;
        }
        float sx, sy;
        switch (rot) {
            case ROT_90:  sx = -ay; sy = ax;  break;
            case ROT_180: sx = -ax; sy = -ay; break;
            case ROT_270: sx = ay;  sy = -ax; break;
            default:      sx = ax;  sy = ay;  break;
        }
        /* Screen right edge down -> sx negative, invert for "tilt right positive". */
        float tx = -sx / 9.81f, ty = -sy / 9.81f;
        if (!haveBase) {
            calX += tx; calY += ty; calN++;
            if (calN >= CAL_SAMPLES) {
                baseX = calX / calN; baseY = calY / calN;
                haveBase = true;
            }
            outX = outY = 0;
            return;
        }
        float dx = tx - baseX, dy = ty - baseY;
        fx += (dx - fx) * ALPHA;
        fy += (dy - fy) * ALPHA;
        if (dirX > 0) { if (fx < -ENGAGE) dirX = -1; else if (fx < RELEASE) dirX = 0; }
        else if (dirX < 0) { if (fx > ENGAGE) dirX = 1; else if (fx > -RELEASE) dirX = 0; }
        else if (fx > ENGAGE) dirX = 1; else if (fx < -ENGAGE) dirX = -1;
        if (dirY > 0) { if (fy < -ENGAGE) dirY = -1; else if (fy < RELEASE) dirY = 0; }
        else if (dirY < 0) { if (fy > ENGAGE) dirY = 1; else if (fy > -RELEASE) dirY = 0; }
        else if (fy > ENGAGE) dirY = 1; else if (fy < -ENGAGE) dirY = -1;
        outX = (dirX == 0 || Math.abs(fx) < DEADBAND) ? 0f : dirX * Math.max(MIN_OUT, Math.abs(fx));
        outY = (dirY == 0 || Math.abs(fy) < DEADBAND) ? 0f : dirY * Math.max(MIN_OUT, Math.abs(fy));
    }
}
