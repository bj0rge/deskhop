/*
 * custom.c - Custom DeskHop features. Settings: include/custom.h
 */
#include "main.h"
#include "custom.h"

static void log_drain(device_t *state);

/* ==================================================== *
 * Send a key combination (press + release) to a given output,
 * active or not. Same approach as screenlock_hotkey_handler.
 * ==================================================== */
void tap_combo_on_output(device_t *state, uint8_t output, uint8_t modifier, uint8_t key) {
    hid_keyboard_report_t press = {.modifier = modifier, .keycode = {key}};
    hid_keyboard_report_t release = {0};

    if (BOARD_ROLE == output) {
        queue_kbd_report(&press, state);
        queue_kbd_report(&release, state);
    } else {
        queue_packet((uint8_t *)&press, KEYBOARD_REPORT_MSG, KBD_REPORT_LENGTH);
        queue_packet((uint8_t *)&release, KEYBOARD_REPORT_MSG, KBD_REPORT_LENGTH);
    }
}

/* ==================================================== *
 * Action -> shortcut, according to the OS of the active output
 * (each output's OS is set in the web config page)
 * ==================================================== */
void send_action_to_active_output(device_t *state, custom_action_t action) {
    uint8_t out = state->active_output;
    uint8_t mod = 0, key = 0;

    switch (state->config.output[out].os) {
        case MACOS:
            switch (action) {
                case ACTION_DESKTOP_LEFT:  mod = KEYBOARD_MODIFIER_LEFTCTRL; key = HID_KEY_ARROW_LEFT;  break;
                case ACTION_DESKTOP_RIGHT: mod = KEYBOARD_MODIFIER_LEFTCTRL; key = HID_KEY_ARROW_RIGHT; break;
                case ACTION_OVERVIEW:      mod = KEYBOARD_MODIFIER_LEFTCTRL; key = HID_KEY_ARROW_UP;    break;
            }
            break;

        case WINDOWS:
            switch (action) {
                case ACTION_DESKTOP_LEFT:
                    mod = KEYBOARD_MODIFIER_LEFTCTRL | KEYBOARD_MODIFIER_LEFTGUI; key = HID_KEY_ARROW_LEFT;  break;
                case ACTION_DESKTOP_RIGHT:
                    mod = KEYBOARD_MODIFIER_LEFTCTRL | KEYBOARD_MODIFIER_LEFTGUI; key = HID_KEY_ARROW_RIGHT; break;
                case ACTION_OVERVIEW:
                    mod = KEYBOARD_MODIFIER_LEFTGUI; key = HID_KEY_TAB; break;
            }
            break;

        case LINUX: /* GNOME */
            switch (action) {
                case ACTION_DESKTOP_LEFT:  mod = KEYBOARD_MODIFIER_LEFTGUI; key = HID_KEY_PAGE_UP;   break;
                case ACTION_DESKTOP_RIGHT: mod = KEYBOARD_MODIFIER_LEFTGUI; key = HID_KEY_PAGE_DOWN; break;
                case ACTION_OVERVIEW:      mod = 0;                         key = HID_KEY_GUI_LEFT;  break;
            }
            break;

        default:
            return;
    }

    if (key)
        tap_combo_on_output(state, out, mod, key);
}

/* ==================================================== *
 * 1. Monitor input switching
 * Sends F23/F24 to the host that drives the monitor over DDC/CI.
 * ==================================================== */
void monitor_follow_output(device_t *state, uint8_t new_output) {
    if (!MONITOR_FOLLOW_ENABLED)
        return;

    uint8_t key = (new_output == SHARED_MONITOR_MAC_OUTPUT) ? MONITOR_KEY_FOR_MAC : MONITOR_KEY_FOR_PC;
    tap_combo_on_output(state, MONITOR_AGENT_OUTPUT, 0, key);
}

/* ==================================================== *
 * 1b. Shared monitor
 * ==================================================== */

/* Output currently shown on the shared monitor. DeskHop activates output A at boot,
   so the monitor is assumed to show output A too. */
static uint8_t monitor_owner = OUTPUT_A;

/* The other board reports a change (the toggle key is handled on the keyboard's board,
   screen edges on the mouse's board) */
void handle_monitor_owner_msg(uart_packet_t *packet, device_t *state) {
    monitor_owner = packet->data[0];
    custom_log("MONITOR received: shared monitor shows %c", monitor_owner == OUTPUT_A ? 'A' : 'B');
}

/* Toggle key. Returns true when handled here (otherwise the standard behaviour runs). */
bool custom_toggle_hotkey(device_t *state) {
    if (!SHARED_MONITOR_LAYOUT) {
        /* Simple mode: the monitor always follows the output selected with the toggle key */
        monitor_follow_output(state, state->active_output ^ 1);
        return false;
    }

    monitor_owner ^= 1;
    custom_log("TOGGLE: shared monitor now shows %c (active output before=%c)",
               monitor_owner == OUTPUT_A ? 'A' : 'B', state->active_output == OUTPUT_A ? 'A' : 'B');
    send_value(monitor_owner, MONITOR_OWNER_MSG);
    monitor_follow_output(state, monitor_owner);

    /* Keyboard and mouse go to the host now on screen */
    if (state->active_output != monitor_owner)
        set_active_output(state, monitor_owner);

    return true;
}

/* Consumer-control toggle key. usages = the two 16-bit codes of the consumer report.
   Returns true when the report must be swallowed (not forwarded to the host). */
bool custom_consumer_filter(device_t *state, uint16_t *usages) {
    static bool pressed = false;

    if (!SWITCH_CONSUMER_USAGE)
        return false;

    bool now = (usages[0] == SWITCH_CONSUMER_USAGE || usages[1] == SWITCH_CONSUMER_USAGE);

    if (usages[0] || usages[1])
        custom_log("CONSUMER KEY %04x %04x", usages[0], usages[1]);

    if (now && !pressed) {
        pressed = true;
        blink_led(state);
        output_toggle_hotkey_handler(state, NULL);
        return true;
    }

    if (now)
        return true; /* key held: swallow */

    if (pressed) {
        pressed = false;
        return true; /* key released: swallow too */
    }

    return false;
}

/* Shared monitor on macOS and mouse on macOS: relative mouse mode.
   macOS then handles its own screens, exactly like with a trackpad. */
bool custom_mouse_relative(device_t *state) {
    if (!SHARED_MONITOR_LAYOUT)
        return state->relative_mouse;

    bool rel = state->active_output == SHARED_MONITOR_MAC_OUTPUT && monitor_owner == SHARED_MONITOR_MAC_OUTPUT;
    if (rel != state->relative_mouse)
        custom_log("MOUSE mode %s", rel ? "RELATIVE" : "ABSOLUTE");
    return rel;
}

/* Push the macOS cursor onto the screen on the "direction" side (its secondary screen) */
static void push_mac_cursor(device_t *state, int direction) {
    mouse_report_t edge = {
        .x    = (direction == LEFT) ? MIN_SCREEN_COORD : MAX_SCREEN_COORD,
        .y    = MAX_SCREEN_COORD / 2,
        .mode = ABSOLUTE,
    };
    mouse_report_t push = {
        .x    = (direction == LEFT) ? -MAC_PUSH_STEP : MAC_PUSH_STEP,
        .mode = RELATIVE,
    };

    output_mouse_report(&edge, state);
    for (int i = 0; i < MAC_PUSH_COUNT; i++)
        output_mouse_report(&push, state);
}

/* Screen edge reached by the mouse. Returns true when handled here. */
bool custom_screen_switch(device_t *state, int direction) {
    if (!SHARED_MONITOR_LAYOUT)
        return false;

    const uint8_t mac = SHARED_MONITOR_MAC_OUTPUT;
    const uint8_t pc  = 1 - mac;
    output_t *current = &state->config.output[state->active_output];
    bool toward_other = (current->pos != direction);

    custom_log("EDGE %s reached: output=%c monitor_owner=%c toward_other=%d x=%d y=%d",
               direction == LEFT ? "left" : "right", state->active_output == OUTPUT_A ? 'A' : 'B',
               monitor_owner == OUTPUT_A ? 'A' : 'B', toward_other, state->pointer_x, state->pointer_y);

    if (state->active_output == mac) {
        /* Monitor on macOS: relative mouse, macOS handles everything, never switch */
        if (monitor_owner == mac) {
            custom_log("  -> blocked (monitor on macOS, macOS handles its screens)");
            return true;
        }

        /* Monitor on the other output: we are on the macOS secondary screen. Edge toward the other output -> switch to it */
        if (toward_other && !state->mouse_buttons) {
            custom_log("  -> switch to the other output");
            switch_to_another_pc(state, current, pc, direction);
        } else {
            custom_log("  -> blocked");
        }
        return true;
    }

    /* On the other output: only the edge toward macOS matters */
    if (!toward_other)
        return false;

    if (state->mouse_buttons)
        return true;

    /* Switch to macOS and make sure its cursor lands on the secondary screen */
    custom_log("  -> switch to macOS + push to its secondary screen");
    switch_to_another_pc(state, current, mac, direction);
    push_mac_cursor(state, direction);
    return true;
}

/* ==================================================== *
 * 1c. Shared Caps Lock
 * On every output switch, the new output takes the Caps Lock state of the previous one.
 * ==================================================== */
static uint64_t caps_release_at = 0;
static uint8_t caps_release_output;

static void send_kbd_to_output(device_t *state, uint8_t output, hid_keyboard_report_t *report) {
    if (BOARD_ROLE == output)
        queue_kbd_report(report, state);
    else
        queue_packet((uint8_t *)report, KEYBOARD_REPORT_MSG, KBD_REPORT_LENGTH);
}

void custom_after_output_change(device_t *state, uint8_t old_output, uint8_t new_output) {
    custom_log("OUTPUT %c -> %c | leds A=%02x B=%02x | led_indicator=%d",
               old_output == OUTPUT_A ? 'A' : 'B', new_output == OUTPUT_A ? 'A' : 'B',
               state->keyboard_leds_desired[OUTPUT_A], state->keyboard_leds_desired[OUTPUT_B],
               state->config.kbd_led_as_indicator);

    if (!SYNC_CAPS_LOCK || state->config.kbd_led_as_indicator || old_output == new_output)
        return;

    uint8_t old_caps = state->keyboard_leds_desired[old_output] & KEYBOARD_LED_CAPSLOCK;
    uint8_t new_caps = state->keyboard_leds_desired[new_output] & KEYBOARD_LED_CAPSLOCK;

    if (old_caps == new_caps)
        return;

    custom_log("CAPS LOCK: press sent to %c", new_output == OUTPUT_A ? 'A' : 'B');

    /* Press Caps Lock, release it a bit later (macOS ignores presses that are too short) */
    hid_keyboard_report_t press = {.keycode = {HID_KEY_CAPS_LOCK}};
    send_kbd_to_output(state, new_output, &press);
    caps_release_output = new_output;
    caps_release_at     = time_us_64() + CAPS_HOLD_US;
}

/* ==================================================== *
 * Wake both hosts
 * ==================================================== */
static volatile bool wake_pending = false;

/* Called on every keyboard or mouse report received (core 1) */
void custom_on_input(device_t *state) {
    static uint64_t last_input = 0;
    uint64_t now = time_us_64();

    if (WAKE_BOTH && (last_input == 0 || now - last_input > WAKE_IDLE_US)) {
        custom_log("WAKE both hosts (first input after idle)");
        wake_pending = true;
        send_value(1, WAKE_MSG);
    }
    last_input = now;
}

void handle_wake_msg(uart_packet_t *packet, device_t *state) {
    wake_pending = true;
}

/* Runs on core 0, which handles USB to the host */
static void wake_task(device_t *state) {
    if (!wake_pending)
        return;
    wake_pending = false;

    /* Host suspended: standard USB remote wake-up */
    if (tud_suspended()) {
        tud_remote_wakeup();
        return;
    }

    /* Host awake but not active on DeskHop: 1-pixel mouse nudge back and forth
       to turn its display back on */
    if (!CURRENT_BOARD_IS_ACTIVE_OUTPUT) {
        mouse_report_t there = {.x = 1, .mode = RELATIVE};
        mouse_report_t back  = {.x = -1, .mode = RELATIVE};
        queue_mouse_report(&there, state);
        queue_mouse_report(&back, state);
    }
}

/* Periodic task (main.c) */
void custom_task(device_t *state) {
    log_drain(state);
    wake_task(state);

    if (caps_release_at && time_us_64() >= caps_release_at) {
        hid_keyboard_report_t release = {0};
        send_kbd_to_output(state, caps_release_output, &release);
        caps_release_at = 0;
    }
}

/* ==================================================== *
 * 2. Mouse gestures
 * Returns true when the caller must emit a click of the gesture button
 * (button released without being used as a "modifier").
 * ==================================================== */
bool custom_mouse_filter(device_t *state, mouse_values_t *values) {
    static bool held = false, used = false;
    static uint64_t last_switch = 0;
    bool emit_click = false;
    bool down = values->buttons & GESTURE_BUTTON;

    if (down) {
        if (!held) {
            held = true;
            used = false;
        }

        if (values->wheel != 0) {
            uint64_t now = time_us_64();
            if (now - last_switch > GESTURE_WHEEL_COOLDOWN_US) {
                send_action_to_active_output(state, values->wheel > 0 ? ACTION_DESKTOP_LEFT : ACTION_DESKTOP_RIGHT);
                last_switch = now;
            }
            values->wheel = 0;
            used = true;
        }

        /* Wheel tilt (pan) left/right while held = overview */
        if (values->pan != 0) {
            send_action_to_active_output(state, ACTION_OVERVIEW);
            values->pan = 0;
            used = true;
        }
    } else if (held) {
        held = false;
        emit_click = !used;
    }

    /* The gesture button itself is never forwarded to the host */
    values->buttons &= ~GESTURE_BUTTON;
    return emit_click;
}

/* ==================================================== *
 * Keyboard handlers (see the hotkeys[] table in keyboard.c)
 * ==================================================== */
void desktop_left_hotkey_handler(device_t *state, hid_keyboard_report_t *report) {
    send_action_to_active_output(state, ACTION_DESKTOP_LEFT);
}

void desktop_right_hotkey_handler(device_t *state, hid_keyboard_report_t *report) {
    send_action_to_active_output(state, ACTION_DESKTOP_RIGHT);
}

void overview_hotkey_handler(device_t *state, hid_keyboard_report_t *report) {
    send_action_to_active_output(state, ACTION_OVERVIEW);
}

/* ==================================================== *
 * Diagnostic log
 * Each board fills a queue of lines. Board A writes them to its USB serial port;
 * board B sends its lines to board A over the inter-board link.
 * ==================================================== */
#define LOG_LINE_LEN 96
#define LOG_QUEUE_LEN 64

typedef struct {
    char s[LOG_LINE_LEN];
} log_line_t;

uint16_t custom_other_version = 0;

static queue_t log_queue;
static bool log_ready = false;

void custom_log_init(void) {
    queue_init(&log_queue, sizeof(log_line_t), LOG_QUEUE_LEN);
    log_ready = true;
    custom_log("BOOT board %c, custom firmware v%d", BOARD_ROLE == OUTPUT_A ? 'A' : 'B',
               global_state._running_fw.version);
}

void custom_log(const char *format, ...) {
#ifndef DH_DEBUG
    return; /* logging only in the diagnostic build */
#endif
    if (!log_ready)
        return;

    log_line_t line;
    int n = snprintf(line.s, LOG_LINE_LEN, "[%c %8lu] ", BOARD_ROLE == OUTPUT_A ? 'A' : 'B',
                     (unsigned long)(time_us_64() / 1000));

    va_list args;
    va_start(args, format);
    vsnprintf(line.s + n, LOG_LINE_LEN - n, format, args);
    va_end(args);

    queue_try_add(&log_queue, &line);
}

/* Board A: receives line chunks sent by board B */
void handle_log_msg(uart_packet_t *packet, device_t *state) {
    static log_line_t rx;
    static int rx_len = 0;

    for (int i = 0; i < PACKET_DATA_LENGTH; i++) {
        char ch = packet->data[i];

        if (ch == 0 || rx_len >= LOG_LINE_LEN - 1) {
            rx.s[rx_len] = 0;
            if (rx_len > 0)
                queue_try_add(&log_queue, &rx);
            rx_len = 0;
            if (ch == 0)
                return;
        }
        rx.s[rx_len++] = ch;
    }
}

/* Drains the queue, called from custom_task */
static void log_drain(device_t *state) {
    log_line_t line;

    if (BOARD_ROLE == OUTPUT_A) {
        for (int i = 0; i < 8 && queue_try_remove(&log_queue, &line); i++)
            dh_debug_printf("%s\r\n", line.s);
        return;
    }

    /* Board B: one line per call, split into 8-byte packets */
    if (!queue_try_remove(&log_queue, &line))
        return;

    int len = strlen(line.s) + 1; /* including the terminating zero */
    for (int off = 0; off < len; off += PACKET_DATA_LENGTH) {
        uint8_t chunk[PACKET_DATA_LENGTH] = {0};
        int n = (len - off < PACKET_DATA_LENGTH) ? len - off : PACKET_DATA_LENGTH;
        memcpy(chunk, line.s + off, n);
        queue_packet(chunk, LOG_MSG, PACKET_DATA_LENGTH);
    }
}

/* Right Ctrl + 1..9: writes a marker to the log; Right Ctrl + 0: board versions (keys not forwarded) */
bool custom_keyboard_marker(device_t *state, hid_keyboard_report_t *report) {
    static uint8_t last = 0;

    if (!(report->modifier & KEYBOARD_MODIFIER_RIGHTCTRL)) {
        last = 0;
        return false;
    }

    for (int i = 0; i < KEYS_IN_USB_REPORT; i++) {
        uint8_t k = report->keycode[i];
        if (k == HID_KEY_0) {
            if (k != last) {
                uint16_t me = state->_running_fw.version, other = custom_other_version;
                custom_log("VERSIONS: board %c = v0.%d, board %c = v0.%d (both must match)",
                           BOARD_ROLE == OUTPUT_A ? 'A' : 'B', me - 100,
                           BOARD_ROLE == OUTPUT_A ? 'B' : 'A', other ? other - 100 : 0);
            }
            last = k;
            return true;
        }
        if (k >= HID_KEY_1 && k <= HID_KEY_9) {
            if (k != last)
                custom_log("========== MARKER %d ==========", k - HID_KEY_1 + 1);
            last = k;
            return true;
        }
    }

    last = 0;
    return false;
}

/* Mouse position, at most 4 times per second */
void custom_log_mouse(device_t *state, mouse_values_t *values) {
    static uint64_t last = 0;
    static int32_t last_buttons = -1;
    uint64_t now = time_us_64();

    if (values->buttons != last_buttons) {
        custom_log("MOUSE buttons=%02lx", (unsigned long)values->buttons);
        last_buttons = values->buttons;
    }

    if (now - last < 250000)
        return;
    last = now;

    custom_log("MOUSE output=%c x=%d y=%d relative=%d screen_idx=%d monitor_owner=%c",
               state->active_output == OUTPUT_A ? 'A' : 'B', state->pointer_x, state->pointer_y,
               state->relative_mouse, state->config.output[state->active_output].screen_index,
               monitor_owner == OUTPUT_A ? 'A' : 'B');
}
