// Builds on Windows, macOS and Linux. Everything that differs between them (the socket, the
// thread and the clock) comes from platform.c, so this file is the same everywhere.

#include <stdio.h>
#include <stdarg.h>
#include <stdint.h>
#include <string.h>
#include <math.h>
#include <stdatomic.h>
#include "ui_listener.h"
#include "platform.h"

#define CONTROL_PORT            9001            // The UDP port number the UI will send control signals to
#define MAX_NAME_LENGTH         15              // The longest control name that parse_message can read (it reads 15 characters)
#define MAX_EFFECT_NAME_LENGTH  47              // The longest effect name. Commands carry it, and they must fit in the listener's 256 byte buffer
#define LISTEN_TIMEOUT_US       20000           // How long the listener waits for a message before checking for display values to send (20 ms)
#define DISPLAY_RESEND_MS       1000            // Every display value, and every effect's state, is re-sent this often, in case a UDP packet was lost
#define MAX_ROTARY_POSITIONS    100             // The most positions a rotary control can have. Values travel with 3 decimals, which keeps this many apart
#define DESCRIPTION_MAX         8192            // The most one effect's description may take, in bytes. It goes in a single UDP datagram,
                                                // and macOS refuses datagrams over 9216 bytes unless told otherwise
#define NO_REQUEST              (-1)            // In g_effect_request: the panel hasn't asked for anything

//The combined list of every control registered by every effect
//Slot i of each array belongs to control i. An effect's controls take consecutive slots
static const ControlDef *g_defs[MAX_CONTROLS];  // each control's definition. These point into the effects' own tables
static int g_effect_of[MAX_CONTROLS];           // which effect each control belongs to
static int g_count = 0;                         // how many controls are registered

//The effects. Each call to register_controls() adds one. The UI lists every effect in its Effects
//menu, and draws an outline around each switched-on effect's controls, with its name on the top left
static effects_engine *g_effects[MAX_UI_EFFECTS];   // each effect's engine. engine->name is the effect's key on the wire
static int g_effect_first[MAX_UI_EFFECTS];          // the slot of the effect's first control
static int g_effect_controls[MAX_UI_EFFECTS];       // how many controls it has. It may have none
static int g_effect_count = 0;                      // how many effects are registered

//Variables shared between the UI listener thread, and the callback thread
//These variables are written to by the listener thread, and read by the callback thread
static _Atomic float g_values[MAX_CONTROLS];    // the latest value of each control
static _Atomic int g_effect_request[MAX_UI_EFFECTS];    // what the panel last asked for each effect: NO_REQUEST, 0 (off) or 1 (on)
static _Atomic int g_requests_pending = 0;      // set to 1 when a request is stored, cleared when the callback looks for them

//Going the other way: written by the callback thread (set_display_value, set_effect_active), read by the listener thread
static _Atomic float g_display[MAX_CONTROLS];   // the value each setter last applied, in real units. NAN = not known yet
static _Atomic int g_effect_active[MAX_UI_EFFECTS];     // whether each effect is actually in the chain

static _Atomic int g_running = 0;           // Listener loop runs while g_running = 1
static plat_socket g_sock = PLAT_BAD_SOCKET;    // holds the socket
static plat_thread *g_thread = NULL;        // holds the thread. NULL while the listener isn't running. Only the main thread touches it

//Only the listener thread touches these, so they need no atomics
static plat_addr g_ui_addr;                 // where the UI's last valid message came from, so we know where to reply
static int g_have_ui = 0;                   // 1 once a valid message has arrived
static float g_sent[MAX_CONTROLS];          // the display value last sent for each control
static int g_active_sent[MAX_UI_EFFECTS];   // the state last sent for each effect. -1 = not sent yet
static uint32_t g_session = 0;              // marks this run's descriptions, so the UI can tell them from an earlier run's

//An effect's name is its key on the wire: "!effect on harmonic tremolo". It can contain spaces,
//but not at either end (they would be lost when a command is read), and nothing invisible
static int valid_effect_name(const char *name) {

	if (name == NULL) {
		return 0;
	}
	size_t n = strlen(name);
	if (n == 0 || n > MAX_EFFECT_NAME_LENGTH || name[0] == ' ' || name[n - 1] == ' ') {
		return 0;
	}
	for (size_t i = 0; i < n; i++) {
		if ((unsigned char)name[i] < 0x20) {
			return 0;                       // a tab, a line break or another invisible character
		}
	}
	return 1;
}

//Registering an effect and its controls
//All the checks happen before anything is added, so a bad table never leaves an effect half registered
int register_controls(effects_engine* engine) {

	if (g_thread != NULL) {
		fprintf(stderr, "register_controls: must be called before start_control_listener()\n");
		return -1;
	}
	if (engine == NULL) {
		fprintf(stderr, "register_controls: the engine is NULL\n");
		return -1;
	}
	if (!valid_effect_name(engine->name)) {
		fprintf(stderr, "register_controls: an effect has an invalid name (it must be 1 to %d characters, with no spaces at either end)\n", MAX_EFFECT_NAME_LENGTH);
		return -1;
	}
	if (find_effect(engine->name) >= 0) {
		fprintf(stderr, "register_controls: the effect \"%s\" is already registered\n", engine->name);
		return -1;
	}
	if (g_effect_count >= MAX_UI_EFFECTS) {
		fprintf(stderr, "register_controls: too many effects (the maximum is %d)\n", MAX_UI_EFFECTS);
		return -1;
	}

	const ControlDef* defs = engine->controls;
	int count = engine->num_controls;

	if (count < 0 || (count > 0 && defs == NULL)) {
		fprintf(stderr, "register_controls: the control table of \"%s\" is missing\n", engine->name);
		return -1;
	}
	if (g_count + count > MAX_CONTROLS) {
		fprintf(stderr, "register_controls: too many controls (the maximum is %d)\n", MAX_CONTROLS);
		return -1;
	}

	for (int i = 0; i < count; i++) {
		const char *name = defs[i].name;

		//The name has to be something parse_message can read back: 1 to 15 characters, no spaces
		//It can't start with "!", which marks a command from the UI (see THE MESSAGES in ui_listener.h)
		if (name == NULL || name[0] == '\0' || name[0] == '!' || strlen(name) > MAX_NAME_LENGTH || strpbrk(name, " \t\r\n") != NULL) {
			fprintf(stderr, "register_controls: control %d of \"%s\" has an invalid name (it must be 1 to %d characters, with no spaces, and not start with !)\n", i, engine->name, MAX_NAME_LENGTH);
			return -1;
		}
		if (defs[i].row < 0) {
			fprintf(stderr, "register_controls: control \"%s\" has a negative row\n", name);
			return -1;
		}
		if (!(defs[i].default_value >= 0.0f && defs[i].default_value <= 1.0f)) {    //written this way so NaN fails too
			fprintf(stderr, "register_controls: control \"%s\" has a default outside 0.0 to 1.0\n", name);
			return -1;
		}
		if (defs[i].type == CTRL_ROTARY && (defs[i].positions < 2 || defs[i].positions > MAX_ROTARY_POSITIONS)) {
			fprintf(stderr, "register_controls: rotary control \"%s\" needs 2 to %d positions\n", name, MAX_ROTARY_POSITIONS);
			return -1;
		}

		//Names are the key on the wire, so each one must be unique across ALL effects
		for (int j = 0; j < g_count; j++) {
			if (strcmp(name, g_defs[j]->name) == 0) {
				fprintf(stderr, "register_controls: the control name \"%s\" in \"%s\" is already used by \"%s\"\n",
						name, engine->name, g_effects[g_effect_of[j]]->name);
				return -1;
			}
		}
		for (int j = 0; j < i; j++) {
			if (strcmp(name, defs[j].name) == 0) {
				fprintf(stderr, "register_controls: the control name \"%s\" appears twice in \"%s\"\n", name, engine->name);
				return -1;
			}
		}
	}

	//Everything checked out, so add the effect and its controls
	int e = g_effect_count;
	g_effects[e] = engine;
	g_effect_first[e] = g_count;
	g_effect_controls[e] = count;
	atomic_store_explicit(&g_effect_request[e], NO_REQUEST, memory_order_relaxed);
	atomic_store_explicit(&g_effect_active[e], 0, memory_order_relaxed);        //off, until set_effect_active() says otherwise
	g_effect_count++;

	for (int i = 0; i < count; i++) {

		int slot = g_count + i;
		g_defs[slot] = &defs[i];																		//Adds a Control Def object to the list held above
		g_effect_of[slot] = e;																			//Records which effect the control belongs to
		atomic_store_explicit(&g_values[slot], defs[i].default_value, memory_order_relaxed);			//Sets the value in the shared params array
		atomic_store_explicit(&g_display[slot], NAN, memory_order_relaxed);								//Nothing to show until the setter has run
		update_funcs[slot] = defs[i].update_func;
		e_points[slot] = engine;
	}
	g_count += count;

	return 0;
}

//Atomic access to the shared variables
//These do nothing other than wrap access to these variables
float get_control(int index) {

	if (index < 0 || index >= g_count) {
		return 0.0f;                        // not a valid control
	}
	return atomic_load_explicit(&g_values[index], memory_order_relaxed);
}

const char *get_control_name(int index) {

	if (index < 0 || index >= g_count) {
		return "?";
	}
	return g_defs[index]->name;
}

param_update get_control_func(int index) {

	if (index < 0 || index >= g_count) {
		return NULL;                        // not a valid control
	}
	return update_funcs[index];
}

int get_control_count(void) {

	return g_count;
}

void set_display_value(int index, float value) {

	if (index < 0 || index >= g_count) {
		return;                             // not a valid control
	}
	atomic_store_explicit(&g_display[index], value, memory_order_relaxed);
}

//The effects
int get_effect_count(void) {

	return g_effect_count;
}

const char *get_effect_name(int index) {

	if (index < 0 || index >= g_effect_count) {
		return "?";
	}
	return g_effects[index]->name;
}

effects_engine *get_effect_engine(int index) {

	if (index < 0 || index >= g_effect_count) {
		return NULL;
	}
	return g_effects[index];
}

int find_effect(const char *name) {

	if (name == NULL) {
		return -1;
	}
	for (int i = 0; i < g_effect_count; i++) {
		if (strcmp(name, g_effects[i]->name) == 0) {
			return i;
		}
	}
	return -1;
}

//Switching effects, the callback's side. Taking the flag and clearing it is one step, so a request
//that arrives while the callback is looking can't be missed: it sets the flag again, for next time
int effect_requests_pending(void) {

	return atomic_exchange_explicit(&g_requests_pending, 0, memory_order_acquire);
}

int take_effect_request(int index) {

	if (index < 0 || index >= g_effect_count) {
		return NO_REQUEST;
	}
	return atomic_exchange_explicit(&g_effect_request[index], NO_REQUEST, memory_order_relaxed);
}

void set_effect_active(int index, int active) {

	if (index < 0 || index >= g_effect_count) {
		return;                             // not a valid effect
	}
	atomic_store_explicit(&g_effect_active[index], active ? 1 : 0, memory_order_relaxed);
}

int get_effect_active(int index) {

	if (index < 0 || index >= g_effect_count) {
		return 0;
	}
	return atomic_load_explicit(&g_effect_active[index], memory_order_relaxed);
}

//parse a control value from the UI
//Returns 1 if it named a registered control, 0 if it was ignored
static int parse_message(const char *message) {

	char name[16];
	float value;

	if (sscanf(message, "%15s %f", name, &value) != 2){
		return 0;                           //message string is malformed, ignore it
	}
	if (!isfinite(value)) {
		return 0;                           //check for NaN or infinite values
	}
	if (value < 0.0f) {
		value = 0.0f;                       //This should be impossible
	}
	if (value > 1.0f) {
		value = 1.0f;                       //but better safe than sorry...
	}

	//Look the name up in the combined list. If a control matches, store the value in its slot
	//This loops over every registered control, so it knows nothing about any particular effect
	for (int i = 0; i < g_count; i++) {
		if (strcmp(name, g_defs[i]->name) == 0) {
			atomic_store_explicit(&g_values[i], value, memory_order_relaxed);
			return 1;
		}
	}
	//No control matched, so the name is unknown and the message is ignored
	return 0;
}

/*  Describing the effects
*   The UI builds itself from a description of every effect, which it asks for by sending
*   "!describe". Each effect's description goes back as its own datagram, as JSON (a plain text
*   format that Python can read directly), like this:
*   {"session": 12345, "effect": 0, "effects": 14, "name": "compressor", "colour": "#3b8ed0", "active": true, "controls": [
*     {"name": "cmp_thresh", "label": "Threshold", "type": "knob", "row": 0, "default": 0.500, "value": 0.620, "units": "dB"},
*     {"name": "stages", "label": "Stages", "type": "rotary", "row": 0, "default": 0.000, "value": 0.000, "positions": 12, "units": ""},
*     ...
*   ]}
*   "effect" is this effect's number and "effects" how many there are, so the UI knows when it has
*   them all. "value" is the control's current value, so a UI that is restarted, or rebuilds
*   itself, picks up where the controls are instead of resetting them to their defaults.
*   The descriptions are built in g_desc, by the main thread when the listener starts (to check
*   their size) and by the listener thread after that. Never by both at once.
*/
static char g_desc[DESCRIPTION_MAX];
static int g_desc_len = 0;                  // how many bytes of g_desc are used
static int g_desc_full = 0;                 // 1 if the description didn't fit

static const char *type_name(ControlType t) {

	switch (t) {
		case CTRL_SWITCH:   return "switch";
		case CTRL_ROTARY:   return "rotary";
		default:            return "knob";
	}
}

//Adds text to the end of the description, printf style. If it doesn't fit, nothing is added
//and g_desc_full is set, so build_description() can report it
static void put(const char *format, ...) {

	int room = DESCRIPTION_MAX - g_desc_len;
	va_list args;
	va_start(args, format);
	int n = vsnprintf(g_desc + g_desc_len, (size_t)room, format, args);
	va_end(args);

	if (n < 0 || n >= room) {
		g_desc_full = 1;
		g_desc[g_desc_len] = '\0';          //drop the part that didn't fit
		return;
	}
	g_desc_len += n;
}

//Adds a C string as a JSON string: in quotes, with " and \ escaped, and any invisible
//control characters written as \uXXXX. Without this, a quote in a label would break the JSON
static void put_json_string(const char *s) {

	put("\"");
	for (; *s; s++) {
		unsigned char c = (unsigned char)*s;
		if (c == '"' || c == '\\') {
			put("\\%c", c);
		}
		else if (c < 0x20) {
			put("\\u%04x", c);
		}
		else {
			put("%c", c);
		}
	}
	put("\"");
}

//The same, but a NULL string is written as JSON's null, which tells the UI "not set"
static void put_json_string_or_null(const char *s) {

	if (s != NULL) {
		put_json_string(s);
	}
	else {
		put("null");
	}
}

//Builds effect e's description into g_desc. Returns 0, or -1 if it didn't fit in DESCRIPTION_MAX
static int build_description(int e) {

	g_desc_len = 0;
	g_desc_full = 0;

	const effects_engine *engine = g_effects[e];
	put("{\"session\": %lu, \"effect\": %d, \"effects\": %d, \"name\": ", (unsigned long)g_session, e, g_effect_count);
	put_json_string(engine->name);
	put(", \"colour\": ");
	put_json_string_or_null(engine->colour);                    //null tells the UI to use its default colour
	put(", \"active\": %s, \"controls\": [", atomic_load_explicit(&g_effect_active[e], memory_order_relaxed) ? "true" : "false");

	int first = g_effect_first[e];
	for (int i = first; i < first + g_effect_controls[e]; i++) {
		const ControlDef *d = g_defs[i];

		put(i > first ? ",\n  " : "\n  ");                      //commas go BETWEEN entries
		put("{\"name\": ");
		put_json_string(d->name);
		put(", \"label\": ");
		put_json_string(d->label ? d->label : d->name);
		put(", \"type\": \"%s\", \"row\": %d, \"default\": %.3f, \"value\": %.3f",
			type_name(d->type), d->row, d->default_value, atomic_load_explicit(&g_values[i], memory_order_relaxed));
		if (d->type == CTRL_ROTARY) {
			put(", \"positions\": %d", d->positions);           //only a rotary has fixed positions
		}
		put(", \"units\": ");
		put_json_string_or_null(d->units);                      //null tells the UI not to show a value line
		put("}");
	}
	put("]}");

	return g_desc_full ? -1 : 0;
}

//Sends every effect's description to whoever asked. Called from the listener thread only
static void send_descriptions(const plat_addr *to) {

	for (int e = 0; e < g_effect_count; e++) {
		if (build_description(e) == 0) {
			plat_udp_send(g_sock, g_desc, (size_t)g_desc_len, to);
		}
	}
}

//Reads a command from the UI: a message starting with "!" (see THE MESSAGES in ui_listener.h)
//Returns 1 if it was a valid command, 0 if it was ignored
static int parse_command(char *message, const plat_addr *from) {

	//Drop line breaks and spaces from the end, in case the sender added any
	size_t n = strlen(message);
	while (n > 0 && (message[n - 1] == '\n' || message[n - 1] == '\r' || message[n - 1] == ' ' || message[n - 1] == '\t')) {
		message[--n] = '\0';
	}

	if (strcmp(message, "!describe") == 0) {
		send_descriptions(from);
		return 1;
	}

	//"!effect on <name>" or "!effect off <name>". The name is everything after the second space
	int on;
	const char *name;
	if (strncmp(message, "!effect on ", 11) == 0) {
		on = 1;
		name = message + 11;
	}
	else if (strncmp(message, "!effect off ", 12) == 0) {
		on = 0;
		name = message + 12;
	}
	else {
		return 0;                           //not a command we know
	}

	int e = find_effect(name);
	if (e < 0) {
		return 0;                           //no effect has that name
	}

	//The request is stored first, then the flag that tells the callback to look. Release on
	//the flag makes sure the callback sees the request by the time it sees the flag
	atomic_store_explicit(&g_effect_request[e], on, memory_order_relaxed);
	atomic_store_explicit(&g_requests_pending, 1, memory_order_release);
	return 1;
}

/*  Sending display values back to the UI
*   Each one goes as its own datagram, in the same "name value" form the UI sends us:
*       "trm_rate 1.57"
*   Only controls with units are sent, and only once the setter has reported a value.
*   With force = 0, only values that changed since they were last sent go out.
*   With force = 1, everything goes out (the periodic resend, or a new UI appeared).
*   Called from the listener thread only.
*/
static void send_display_values(int force) {

	if (!g_have_ui) {
		return;                             //nobody to send to yet
	}

	char msg[64];
	for (int i = 0; i < g_count; i++) {
		if (g_defs[i]->units == NULL) {
			continue;                       //this control has no value line on the UI
		}
		float v = atomic_load_explicit(&g_display[i], memory_order_relaxed);
		if (!isfinite(v)) {
			continue;                       //not known yet
		}
		if (!force && v == g_sent[i]) {
			continue;                       //unchanged
		}

		int len = snprintf(msg, sizeof msg, "%s %.6g", g_defs[i]->name, v);
		if (len > 0 && len < (int)sizeof msg) {
			plat_udp_send(g_sock, msg, (size_t)len, &g_ui_addr);
		}
		g_sent[i] = v;                      //a failed send is caught by the next periodic resend
	}
}

/*  Sending each effect's state back to the UI, as "!active 1 <name>" or "!active 0 <name>"
*   With force = 0, only states that changed since they were last sent go out.
*   With force = 1, every state goes out. Called from the listener thread only.
*/
static void send_effect_states(int force) {

	if (!g_have_ui) {
		return;                             //nobody to send to yet
	}

	char msg[MAX_EFFECT_NAME_LENGTH + 16];
	for (int e = 0; e < g_effect_count; e++) {
		int active = atomic_load_explicit(&g_effect_active[e], memory_order_relaxed);
		if (!force && active == g_active_sent[e]) {
			continue;                       //unchanged
		}

		int len = snprintf(msg, sizeof msg, "!active %d %s", active, g_effects[e]->name);
		if (len > 0 && len < (int)sizeof msg) {
			plat_udp_send(g_sock, msg, (size_t)len, &g_ui_addr);
		}
		g_active_sent[e] = active;          //a failed send is caught by the next periodic resend
	}
}

/*  The listener thread
*   Runs until g_running is 0. Nothing is passed into the thread, so arg is unused
*/
static void listener_loop(void *arg) {

	char buf[256];
	(void)arg;

	uint32_t last_resend = plat_now_ms();

	while (atomic_load_explicit(&g_running, memory_order_relaxed)) {

		//Wait a moment for a message. Waking up regularly, even with none, is what lets the
		//changed display values and effect states below go out promptly
		if (plat_udp_wait(g_sock, LISTEN_TIMEOUT_US) > 0) {

			plat_addr from;
			int n = plat_udp_recv(g_sock, buf, sizeof buf - 1, &from);

			if (n > 0) {
				buf[n] = '\0';
				//A message starting with "!" is a command, anything else is a control's value
				int valid = (buf[0] == '!') ? parse_command(buf, &from) : parse_message(buf);
				if (valid) {
					//A valid message tells us where the UI is. If it's a new UI (or the panel
					//was restarted on a new port), send it everything straight away
					int is_new = !g_have_ui || from.port != g_ui_addr.port || from.ip != g_ui_addr.ip;
					g_ui_addr = from;
					g_have_ui = 1;
					if (is_new) {
						send_display_values(1);
						send_effect_states(1);
						last_resend = plat_now_ms();
					}
				}
			}
		}

		//Whether or not a message arrived, pass on anything the callback has changed
		//Unsigned subtraction keeps this correct when the clock wraps (every 49 days)
		uint32_t now = plat_now_ms();
		int force = (now - last_resend >= DISPLAY_RESEND_MS);
		if (force) {
			last_resend = now;
		}
		send_display_values(force);
		send_effect_states(force);
	}
}

//Starts the listener thread

int start_control_listener(void) {

	if (g_thread != NULL) {             // checks if the thread is running
		return 0;
	}
	if (g_effect_count == 0) {
		fprintf(stderr, "start_control_listener: no effects are registered. Call register_controls() first\n");
		return -1;
	}

	//Check that every effect's description fits in one datagram. Its size depends only on the
	//control tables (the values are always written with 3 decimals), so checking once here is enough
	for (int e = 0; e < g_effect_count; e++) {
		if (build_description(e) != 0) {
			fprintf(stderr, "start_control_listener: the description of \"%s\" is over %d bytes. Shorten its labels, or raise DESCRIPTION_MAX\n",
					g_effects[e]->name, DESCRIPTION_MAX);
			return -1;
		}
	}

	// Listen on the port defined above, on this computer only (127.0.0.1).
	// This fails if another program (or another copy of this one) already has the port
	g_sock = plat_udp_open(CONTROL_PORT);
	if (g_sock == PLAT_BAD_SOCKET) {
		return -1;
	}

	//Forget any UI from a previous run, and mark this run's descriptions as new
	g_have_ui = 0;
	g_session = plat_now_ms();
	for (int e = 0; e < g_effect_count; e++) {
		g_active_sent[e] = -1;
	}

	//If we've reached this point, socket setup has been successful
	//Now we start the listener thread
	atomic_store_explicit(&g_running, 1, memory_order_relaxed);
	g_thread = plat_thread_start(listener_loop, NULL);
	if (g_thread == NULL) {
		atomic_store_explicit(&g_running, 0, memory_order_relaxed);
		plat_udp_close(g_sock);
		g_sock = PLAT_BAD_SOCKET;
		return -1;
	}

	return 0;
}

//stop and clean up the thread
void stop_control_listener(void) {

	if (g_thread == NULL) {                     // if the thread ain't running, don't stop it
		return;
	}

	atomic_store(&g_running, 0);                // set the loop flag to allow the thread to end
	plat_thread_join(g_thread);                 // wait for the listener thread to exit, and release it
	g_thread = NULL;
	plat_udp_close(g_sock);                     // close the socket
	g_sock = PLAT_BAD_SOCKET;
}
