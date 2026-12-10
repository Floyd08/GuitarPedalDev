#ifndef PLATFORM_H
#define PLATFORM_H

// The operating-system services the rest of the program needs: time, threads, and UDP
// sockets on this computer. Each one works the same on Windows, macOS and Linux, so the
// modules that use them (ui_listener.c, scope_tap.c, ...) contain no system-specific code.
// All of that lives in platform.c.
//
// Linking: on Windows, link ws2_32 (-lws2_32 with MinGW; MSVC does it from a pragma in
// platform.c). On macOS and Linux, build with -pthread.
//
// None of these functions are for the audio callback, except plat_now_us(), which is safe
// to call there.

#include <stdint.h>
#include <stddef.h>

// --- Time

// A clock in milliseconds, for timeouts and resends. It wraps around about every 49 days,
// so only ever compare two readings by subtracting them (unsigned subtraction stays correct
// across the wrap):   if (plat_now_ms() - last >= 1000) ...
uint32_t plat_now_ms(void);

// A clock in microseconds, for measuring how long something takes (e.g. the audio callback).
// It doesn't wrap in practice. Safe to call from the audio callback.
uint64_t plat_now_us(void);

// Waits for at least ms milliseconds. Windows may wait up to about 15 ms longer than asked
// (its timer tick); macOS and Linux wait about as long as asked.
void plat_sleep_ms(int ms);

// --- Threads

typedef struct plat_thread plat_thread;     // opaque: defined in platform.c

// Starts a thread that runs fn(arg). Returns NULL if it couldn't be started.
plat_thread *plat_thread_start(void (*fn)(void *arg), void *arg);

// Waits for the thread to finish (fn to return), then frees it. t can't be used after this.
void plat_thread_join(plat_thread *t);

// --- UDP on this computer (127.0.0.1)

typedef uintptr_t plat_socket;
#define PLAT_BAD_SOCKET     ((plat_socket)-1)

#define PLAT_LOOPBACK       0x7F000001u     // 127.0.0.1, in host byte order

// An address: an IPv4 address and a port, both in host byte order (so 127.0.0.1 is
// PLAT_LOOPBACK, and port 9001 is just 9001). Two addresses are the same if both fields are.
typedef struct {
	uint32_t ip;
	uint16_t port;
} plat_addr;

// Opens a UDP socket bound to 127.0.0.1, on the given port, or on any free port if port is 0.
// Returns PLAT_BAD_SOCKET if it couldn't, most often because the port is already in use.
// The socket is ready to use straight away: on Windows this also starts the socket library
// (WSAStartup), and stops "port unreachable" from showing up as receive errors. A child
// process started later doesn't get a copy of it.
plat_socket plat_udp_open(uint16_t port);

// Sends len bytes, as one datagram, to an address. Returns the number of bytes sent, or -1.
// UDP has no delivery guarantee: a datagram nobody is listening for is simply lost.
int plat_udp_send(plat_socket s, const void *buf, size_t len, const plat_addr *to);

// Takes one waiting datagram, up to len bytes. Returns how many bytes it took, or -1 if
// nothing was waiting or something went wrong. If from isn't NULL, it is filled in with the
// sender's address. Call plat_udp_wait() first: this waits if nothing has arrived.
int plat_udp_recv(plat_socket s, void *buf, size_t len, plat_addr *from);

// Waits up to timeout_us microseconds for a datagram to arrive.
// Returns 1 if one is waiting, 0 if the time ran out, -1 on an error.
// macOS and Linux round the time up to whole milliseconds.
int plat_udp_wait(plat_socket s, int timeout_us);

// Closes the socket (and, on Windows, matches the WSAStartup that opening it did).
// Does nothing if s is PLAT_BAD_SOCKET.
void plat_udp_close(plat_socket s);

#endif
