package dev.byteling.app.ui

import android.os.SystemClock
import android.view.InputDevice
import android.view.KeyEvent

/**
 * Inputs collected between frames, consumed by the next native frame. One shared instance, so
 * the touch buttons, the phone's sensors and a gamepad (a handheld's built-in one, or a
 * controller paired with a phone) all feed the same pet.
 */
object PetInput {
    @Volatile var press = false
    @Volatile var dbl = false
    @Volatile var clear = false
    @Volatile var holdStart = 0L        // select held since (ms), 0 = not held
    @Volatile var tiltL = false
    @Volatile var tiltR = false
    @Volatile var jolt = 0f
    // a finger on the game screen, in frame pixels
    @Volatile var touchDown = false
    @Volatile var touchLatched = false  // went down since the last frame (a tap shorter than a frame still counts)
    @Volatile var touchX = 0
    @Volatile var touchY = 0
    // accelerometer tilt state (same feel as the board)
    var armed = true
    var dir = 0
    var lastStep = 0L
    var gx = 0f
}

/**
 * Gamepad and D-pad keys. On the Pet tab they drive the pet like the board's controls:
 * D-pad steps, A selects (hold 1 s for a new egg on the grave), B goes back, X shakes. L1/R1
 * switch tabs anywhere. Elsewhere the keys are left to Android, which moves focus with the
 * D-pad and treats A as "click" and B as "back".
 */
object Gamepad {
    const val HOLD_CLEAR_MS = 1000L
    private const val REPEAT_MS = 260L
    private var lastRepeat = 0L

    /** Whether a real gamepad is attached: a handheld's built-in controls, or a paired controller. */
    fun present(): Boolean = InputDevice.getDeviceIds().any { id ->
        val d = InputDevice.getDevice(id) ?: return@any false
        !d.isVirtual && (d.sources and InputDevice.SOURCE_GAMEPAD) == InputDevice.SOURCE_GAMEPAD
    }

    private fun fromPad(e: KeyEvent) =
        e.isFromSource(InputDevice.SOURCE_GAMEPAD) || e.isFromSource(InputDevice.SOURCE_JOYSTICK)

    /** Returns true when the key was used. [tab] is the current tab, [setTab] changes it. */
    fun handle(e: KeyEvent, tab: Int, tabs: Int, setTab: (Int) -> Unit): Boolean {
        val down = e.action == KeyEvent.ACTION_DOWN
        val first = down && e.repeatCount == 0
        when (e.keyCode) {
            KeyEvent.KEYCODE_BUTTON_L1 -> { if (first) setTab((tab + tabs - 1) % tabs); return true }
            KeyEvent.KEYCODE_BUTTON_R1 -> { if (first) setTab((tab + 1) % tabs); return true }
        }
        if (tab != 0) return false
        val p = PetInput
        val now = SystemClock.uptimeMillis()
        when (e.keyCode) {
            KeyEvent.KEYCODE_DPAD_LEFT, KeyEvent.KEYCODE_DPAD_UP,
            KeyEvent.KEYCODE_DPAD_RIGHT, KeyEvent.KEYCODE_DPAD_DOWN -> {
                if (!down) return true
                // Held: keep stepping, at a pace the menus can follow.
                if (!first && now - lastRepeat < REPEAT_MS) return true
                lastRepeat = now
                val left = e.keyCode == KeyEvent.KEYCODE_DPAD_LEFT || e.keyCode == KeyEvent.KEYCODE_DPAD_UP
                if (left) p.tiltL = true else p.tiltR = true
                return true
            }
            KeyEvent.KEYCODE_BUTTON_A, KeyEvent.KEYCODE_DPAD_CENTER, KeyEvent.KEYCODE_ENTER,
            KeyEvent.KEYCODE_NUMPAD_ENTER, KeyEvent.KEYCODE_BUTTON_START -> {
                if (first) p.holdStart = now
                else if (e.action == KeyEvent.ACTION_UP && p.holdStart > 0) {
                    val held = now - p.holdStart
                    p.holdStart = 0L
                    if (held >= HOLD_CLEAR_MS) p.clear = true else p.press = true
                }
                return true
            }
            KeyEvent.KEYCODE_BUTTON_B -> { if (first) p.dbl = true; return true }
            // A handheld may send its B button as BACK; the phone's own back gesture still exits.
            KeyEvent.KEYCODE_BACK -> {
                if (!fromPad(e)) return false
                if (first) p.dbl = true
                return true
            }
            KeyEvent.KEYCODE_BUTTON_X -> { if (first) p.jolt = 3f; return true }
        }
        return false
    }
}
