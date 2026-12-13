/**
 * On-screen touch controls: a gamepad drawn over SDL's surface that presents
 * itself to native code as an extra gamepad.
 *
 * <p>Written by <a href="https://github.com/epic-ship-it">epic-ship-it</a> for
 * Goemon64Recomp-Android
 * (<a href="https://github.com/ogdanimal/Goemon64Recomp-Android/pull/25">#25</a>)
 * and ported to Hybrid Heaven: Recompiled, then from there to this app. The native
 * half is {@code src/host/touch_android.c}; the design and what is specific to
 * Final Fantasy Dimensions (the A/B/X/Y diamond in place of the N64 C buttons) are
 * in {@code docs/TOUCH-CONTROLS.md}.
 */
package com.ffdimensions.recomp.touch;
