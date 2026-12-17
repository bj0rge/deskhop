/*
 * custom.h - Custom DeskHop features. Every setting lives in this file.
 *
 *  1. Shared monitor: on each switch, DeskHop sends an "invisible" key (F23 / F24)
 *     to the host that drives the monitor input over DDC/CI.
 *  2. Per-OS actions: the same gesture (keyboard or mouse) sends the right shortcut
 *     for the OS of the active output (macOS, Windows, GNOME).
 */
#pragma once

#include "main.h"

/* ==================================================== *
 * 1. Monitor input switching (DDC/CI, driven by a host script)
 * ==================================================== */

/* Set to 0 to disable monitor switching entirely */
#define MONITOR_FOLLOW_ENABLED 1

/* Output connected to the host that runs the DDC/CI script */
#define MONITOR_AGENT_OUTPUT OUTPUT_A

/* Key sent to that host when the monitor must show the macOS output / the other output.
   No physical keyboard has F23/F24, so they never clash with real keys. */
#define MONITOR_KEY_FOR_MAC HID_KEY_F23
#define MONITOR_KEY_FOR_PC  HID_KEY_F24

/* ==================================================== *
 * 1b. One monitor shared by both outputs, with a secondary screen on the macOS output
 *
 *   Physical layout:   [ macOS secondary screen ] [ shared monitor ]
 *   The shared monitor shows either the macOS output or the other output.
 *
 *   - The toggle key switches what the shared monitor shows AND sends keyboard/mouse
 *     to the host now on screen.
 *   - Monitor on macOS:      relative mouse, macOS handles its own screens (like a
 *                            trackpad); the mouse never jumps to the other output.
 *   - Monitor on the other:  the mouse moves between the macOS secondary screen and
 *                            the other output, without ever switching the monitor.
 *
 *   Web config: other output = Windows, position Right, 1 screen;
 *               macOS output = macOS, position Left, 1 screen.
 * ==================================================== */

/* Set to 0 to go back to the standard DeskHop behaviour */
#define SHARED_MONITOR_LAYOUT 1

/* Output connected to the macOS host (the one with the secondary screen) */
#define SHARED_MONITOR_MAC_OUTPUT OUTPUT_B

/* Relative push that moves the macOS cursor onto its secondary screen when arriving from the other output */
#define MAC_PUSH_STEP  2000
#define MAC_PUSH_COUNT 6

/* Consumer-control key that triggers the toggle (in addition to Left Ctrl + Caps Lock).
   0x018A = "Mail" key (AL Email Reader). It is never forwarded to the hosts, so no
   mail client opens. Set to 0 to disable.
   Other examples: 0x0192 = Calculator, 0x0194 = Local browser, 0x0223 = Browser home. */
#define SWITCH_CONSUMER_USAGE 0x018A

/* Wake both hosts: after WAKE_IDLE_US without keyboard or mouse input, the first event
   wakes both hosts (system sleep and display off). Nothing is sent while you work, so
   each host keeps its own sleep and auto-lock. Set WAKE_BOTH to 0 to disable. */
#define WAKE_BOTH    1
#define WAKE_IDLE_US (60ULL * 1000 * 1000)

/* Caps Lock state shared between both hosts (0 to disable) */
#define SYNC_CAPS_LOCK 1
#define CAPS_HOLD_US   (200 * 1000) /* macOS ignores Caps Lock presses that are too short */

/* ==================================================== *
 * 2. Mouse gestures
 * ==================================================== */

/* "Back" side button. Held + wheel = switch virtual desktop.
   Released without using the wheel = normal "back" click.
   Other values: MOUSE_BUTTON_FORWARD (0x10), MOUSE_BUTTON_MIDDLE (0x04). */
#define GESTURE_BUTTON 0x08

/* Minimum delay between two desktop switches with the wheel (µs) */
#define GESTURE_WHEEL_COOLDOWN_US (250 * 1000)

/* ==================================================== *
 * Abstract actions, translated for the OS of the active output
 * ==================================================== */
typedef enum {
    ACTION_DESKTOP_LEFT,   /* Previous virtual desktop          */
    ACTION_DESKTOP_RIGHT,  /* Next virtual desktop              */
    ACTION_OVERVIEW,       /* Mission Control / Task View       */
} custom_action_t;

void tap_combo_on_output(device_t *state, uint8_t output, uint8_t modifier, uint8_t key);
void send_action_to_active_output(device_t *state, custom_action_t action);
void monitor_follow_output(device_t *state, uint8_t new_output);
bool custom_mouse_filter(device_t *state, mouse_values_t *values);
bool custom_toggle_hotkey(device_t *state);
bool custom_consumer_filter(device_t *state, uint16_t *usages);
bool custom_screen_switch(device_t *state, int direction);
bool custom_mouse_relative(device_t *state);
void custom_after_output_change(device_t *state, uint8_t old_output, uint8_t new_output);
void custom_task(device_t *state);
void custom_on_input(device_t *state);
void handle_wake_msg(uart_packet_t *packet, device_t *state);
void handle_monitor_owner_msg(uart_packet_t *packet, device_t *state);

/* Diagnostic log: readable on output A's host (USB serial "DeskHop Debug", DH_DEBUG builds only) */
void custom_log_init(void);
extern uint16_t custom_other_version;
void custom_log(const char *format, ...);
void handle_log_msg(uart_packet_t *packet, device_t *state);
bool custom_keyboard_marker(device_t *state, hid_keyboard_report_t *report);
void custom_log_mouse(device_t *state, mouse_values_t *values);

/* Handlers for the hotkeys[] table (keyboard.c) */
void desktop_left_hotkey_handler(device_t *state, hid_keyboard_report_t *report);
void desktop_right_hotkey_handler(device_t *state, hid_keyboard_report_t *report);
void overview_hotkey_handler(device_t *state, hid_keyboard_report_t *report);
