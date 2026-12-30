#ifndef WVUI_PORT_INPUT_H
#define WVUI_PORT_INPUT_H

/* ============================================================================
 * Input port - Connect a touchscreen or buttons to WVUI
 * ----------------------------------------------------------------------------
 * The input port has a single callback: read the current touch point and fill `{x, y, pressed}`. Responsibilities are fixed:
 *
 *   Port: read hardware and fill `{x, y, pressed}`; pass coordinates through the calibration matrix, and
 *         Clamp to screen bounds in read_hardware() (out-of-range coordinates do not hit any widget).
 *   Framework: hit testing, press sequence, long press, click, drag and swipe detection.
 *
 * Adding extra checks in the port itself would make the same UI respond inconsistently across boards.
 * Mechanical contact debouncing is handled by the touch IC config flags or application button handling; not done here.
 *
 *   Sample implementations for both devices (touchscreen / button -> screen point) are in the .c file.
 * ==========================================================================*/

#include "wvui_input_port.h"

/* Get the input port handle for `wvui_driver_bind_input()`.
 *   The only function to modify is read_hardware() in the implementation file. */
const wvui_input_port_t *wvui_port_input(void);

#endif /* WVUI_PORT_INPUT_H */
