#ifndef UI_LISTENER_H
#define UI_LISTENER_H

#include "control_def.h"
#include "effects_engine.h"

#define MAX_CONTROLS    128         // the most controls that can be registered, across all effects
#define MAX_UI_EFFECTS  32          // the most effects that can be registered

// Builds on Windows, macOS and Linux. Its sockets, thread and clock come from platform.c,
// so build and link that too (see platform.h for the link flags each system needs).

extern param_update update_funcs[MAX_CONTROLS];
extern effects_engine* e_points[MAX_CONTROLS];

// HOW TO USE
//
//     // 1. At startup, once every effect's engine exists, register EVERY effect, including those
//     //    that start switched off (the UI's Effects menu lists exactly what is registered).
//     //    Then say which ones are switched on:
//     register_controls(engine);                          // once per effect
//     set_effect_active(find_effect("compressor"), 1);    // once per effect that starts switched on
//
//     // 2. Start the listener, then open and start the audio stream.
//     start_control_listener();
//
//     // 3. In the audio callback, when control i has changed, call its setter and report
//     //    the value it applied, so the UI can show it in real units:
//     float shown = get_control_func(i)(e_points[i], get_control(i));
//     set_display_value(i, shown);
//
//     // 4. Also in the audio callback (at the start of each block), carry out any effect
//     //    switches the UI has asked for, and report what happened:
//     if (effect_requests_pending()) {
//         for (int i = 0; i < get_effect_count(); i++) {
//             int want = take_effect_request(i);          // -1 = nothing asked, 0 = off, 1 = on
//             if (want == 1 && add_fx(get_effect_name(i)) == 0)    set_effect_active(i, 1);
//             if (want == 0 && remove_fx(get_effect_name(i)) == 0) set_effect_active(i, 0);
//         }
//         rebuild_fxchain(&chain);
//     }
//
//     // 5. When shutting down, stop the audio stream first, then:
//     stop_control_listener();

// Registers an effect: its name, its colour and its controls. Effects are numbered in the
// order they are registered, from 0; find_effect() gives an effect's number from its name.
// Returns 0, or -1 if nothing was registered (the reason is printed to stderr). It fails if:
//   - the listener has already started
//   - engine is NULL, or the effect has already been registered, or MAX_UI_EFFECTS have been
//   - engine->name is empty, longer than 47 characters, has a space at either end, or holds
//     an invisible character (a tab or a line break, say). It is the effect's key in the UI's
//     messages ("!effect on harmonic tremolo"), and the label the UI shows
//   - num_controls is negative, controls is NULL while num_controls isn't 0, or the
//     controls would exceed MAX_CONTROLS
//   - a control name is empty, longer than 15 characters, contains a space, or starts with "!"
//   - a control name is already used, by this effect or an earlier one (names are the key on the wire)
//   - a row is negative, or a default value is outside 0.0 to 1.0
//   - a CTRL_ROTARY control has fewer than 2 or more than 100 positions
// An effect with no controls (num_controls is 0) is fine: it appears in the UI's Effects
// menu, but has nothing to show on the panel.
//
// On the panel, each switched-on effect's controls sit inside an outline, with
// engine->name as a label on the top left. engine->colour sets the colour of both the outline
// and the label. It is "#rrggbb" or a colour name such as "orange"; NULL gives the UI's
// default grey.
//
// Rows are used exactly as the table gives them. A set is placed on the panel at its lowest
// row, sets that start on the same row sit side by side, and a set whose controls use
// several rows shows them as rows inside its outline.
// Every control holds its default value as soon as it is registered, and every effect starts
// switched off (as far as the UI knows) until set_effect_active() says otherwise.
// The engine, its name, colour and control table must stay valid for as long as the listener is used.
// Call this from one thread, before starting the audio stream. It is not thread-safe.
int register_controls(effects_engine* engine);

// Creates the socket, binds it, and starts the listener thread. The UI asks the listener for
// a description of every registered effect, over the socket, to build itself (no file is written).
// Returns 0 on success (or if it is already running) and -1 on failure, for example if
// nothing is registered, an effect's description is too large, or the port is already in use.
int start_control_listener(void);

// Stops the thread and closes the socket.
// Safe to call even if start_control_listener() was never called or failed.
void stop_control_listener(void);

// --- Controls

// The latest value of a control, 0.0 to 1.0. Lock-free, so it is safe to call from the
// audio callback. A switch is 0.0 (off) or 1.0 (on). A rotary with N positions gives
// position i (counting from 0) as i / (N - 1), rounded to 3 decimals, so convert it back
// with roundf(value * (N - 1)). An invalid index returns 0.0.
float get_control(int index);

// The text name of a control (e.g. "gain"), handy for printing. An invalid index returns "?".
const char *get_control_name(int index);

// The setter a control's table gave it. An invalid index returns NULL.
param_update get_control_func(int index);

// Reports the value a control's setter actually applied, in the control's units (the
// setter's return value). The listener thread sends it to the UI, which shows it under
// the percentage. Lock-free, so it is safe to call from the audio callback, and it does
// no networking itself. Only controls whose ControlDef has units are sent.
// An invalid index is ignored.
void set_display_value(int index, float value);

// How many controls are registered so far.
int get_control_count(void);

// --- Effects

// How many effects are registered.
int get_effect_count(void);

// An effect's name (engine->name), or "?" for an invalid number.
const char *get_effect_name(int index);

// An effect's engine, or NULL for an invalid number.
effects_engine *get_effect_engine(int index);

// The number of the effect with this name, or -1 if there is none.
int find_effect(const char *name);

// Whether the UI has asked to switch any effect on or off since this was last called.
// Returns 1 or 0, and clears itself. Lock-free, and costs one atomic operation, so call it
// at the start of every block in the audio callback (see HOW TO USE).
int effect_requests_pending(void);

// What the UI last asked for one effect: 1 = switch it on, 0 = switch it off, -1 = nothing.
// Taking the request clears it. Lock-free, so it is safe to call from the audio callback.
int take_effect_request(int index);

// Tells the UI whether an effect is actually in the chain (1) or not (0). Call it at startup
// for the effects that start switched on, and in the callback after carrying out a request.
// The UI shows an effect as switched on only once this says so. If a request can't be carried
// out, don't call it: after a few seconds the UI puts its tick back and says the effect didn't
// switch. Lock-free, so it is safe to call from the audio callback. An invalid number is ignored.
void set_effect_active(int index, int active);

// Whether an effect is in the chain, as last reported with set_effect_active().
int get_effect_active(int index);

// THE MESSAGES
//
// Everything travels as UDP datagrams on 127.0.0.1, port 9001. Messages from the UI:
//
//     "gain 0.500"                 a control's new value, 0.0 to 1.0 (as before)
//     "!describe"                  asks for every effect's description
//     "!effect on <name>"          asks for an effect to be switched on
//     "!effect off <name>"         ... or off. <name> is the rest of the line, spaces included
//
// A message starting with "!" is a command, which is why no control name may start with "!".
//
// Messages to the UI (sent to wherever the last valid message came from):
//
//     "trm_rate 1.57"              a control's applied value, in its units (as before)
//     {"session": ...}             one effect's description, as JSON, in reply to "!describe".
//                                  One datagram per effect (see build_description in ui_listener.c)
//     "!active 1 <name>"           an effect's actual state: 1 = in the chain, 0 = not.
//                                  Sent whenever it changes, and every second
//
// The UI keeps asking for an effect to be switched until "!active" confirms it, so a lost
// datagram only delays the switch. Asking for the state an effect is already in does nothing.

#endif
