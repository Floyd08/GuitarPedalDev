// The operating-system services described in platform.h. Every function here has a Windows
// version and a macOS/Linux version, chosen when the file is compiled. Nothing outside this
// file needs to know which.

// On Linux, compiling with -std=c11 hides clock_gettime(), nanosleep() and the POSIX thread and
// socket functions, unless this is defined before the first #include. macOS shows them anyway
#if !defined(_WIN32) && !defined(__APPLE__) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#include <stdlib.h>
#include <string.h>
#include "platform.h"

#ifdef _WIN32
	#include <winsock2.h>
	#include <ws2tcpip.h>
	#include <windows.h>
	#ifdef _MSC_VER
		#pragma comment(lib, "ws2_32.lib")
	#endif

	// Windows reports "port unreachable" on a UDP socket as an error on the NEXT recvfrom, which
	// would happen every time we send to a panel that has closed. This ioctl turns that off.
	// MinGW doesn't always define it, so it is spelled out here.
	#ifndef SIO_UDP_CONNRESET
	#define SIO_UDP_CONNRESET _WSAIOW(IOC_VENDOR, 12)
	#endif
#else
	#include <errno.h>
	#include <fcntl.h>
	#include <poll.h>
	#include <pthread.h>
	#include <sys/types.h>
	#include <sys/socket.h>
	#include <netinet/in.h>
	#include <arpa/inet.h>
	#include <time.h>
	#include <unistd.h>
#endif


/*  Time
*/
uint32_t plat_now_ms(void) {

#ifdef _WIN32
	return (uint32_t)GetTickCount();
#else
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (uint32_t)((uint64_t)t.tv_sec * 1000u + (uint64_t)t.tv_nsec / 1000000u);
#endif
}

uint64_t plat_now_us(void) {

#ifdef _WIN32
	LARGE_INTEGER frequency, count;
	QueryPerformanceFrequency(&frequency);      // ticks per second. Fixed at boot, and cheap to ask for
	QueryPerformanceCounter(&count);
	uint64_t ticks = (uint64_t)count.QuadPart;
	uint64_t per_second = (uint64_t)frequency.QuadPart;
	//Whole seconds and the remainder separately, so the multiplication can't overflow
	return (ticks / per_second) * 1000000u + (ticks % per_second) * 1000000u / per_second;
#else
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (uint64_t)t.tv_sec * 1000000u + (uint64_t)t.tv_nsec / 1000u;
#endif
}

void plat_sleep_ms(int ms) {

	if (ms <= 0) {
		return;
	}
#ifdef _WIN32
	Sleep((DWORD)ms);
#else
	struct timespec t = {ms / 1000, (long)(ms % 1000) * 1000000L};
	//A signal can cut the sleep short. nanosleep() then leaves the time still to go in t,
	//so carry on with that
	while (nanosleep(&t, &t) == -1 && errno == EINTR) {
	}
#endif
}


/*  Threads
*   Each system wants a thread function of its own shape, so the thread really runs a small
*   function of that shape (thread_main), which calls the caller's fn(arg).
*/
struct plat_thread {

#ifdef _WIN32
	HANDLE handle;
#else
	pthread_t handle;
#endif
	void (*fn)(void *arg);
	void *arg;
};

#ifdef _WIN32
static DWORD WINAPI thread_main(LPVOID self) {

	plat_thread *t = (plat_thread *)self;
	t->fn(t->arg);
	return 0;
}
#else
static void *thread_main(void *self) {

	plat_thread *t = (plat_thread *)self;
	t->fn(t->arg);
	return NULL;
}
#endif

plat_thread *plat_thread_start(void (*fn)(void *arg), void *arg) {

	if (fn == NULL) {
		return NULL;
	}
	plat_thread *t = (plat_thread *)malloc(sizeof *t);
	if (t == NULL) {
		return NULL;
	}
	t->fn = fn;
	t->arg = arg;

#ifdef _WIN32
	t->handle = CreateThread(NULL, 0, thread_main, t, 0, NULL);
	if (t->handle == NULL) {
		free(t);
		return NULL;
	}
#else
	if (pthread_create(&t->handle, NULL, thread_main, t) != 0) {
		free(t);
		return NULL;
	}
#endif
	return t;
}

void plat_thread_join(plat_thread *t) {

	if (t == NULL) {
		return;
	}
#ifdef _WIN32
	WaitForSingleObject(t->handle, INFINITE);
	CloseHandle(t->handle);
#else
	pthread_join(t->handle, NULL);
#endif
	free(t);
}


/*  UDP on this computer
*   A plat_socket holds the system's own socket: a SOCKET on Windows (which is already an
*   unsigned integer the size of a pointer), and a file descriptor elsewhere.
*/
#ifdef _WIN32
	typedef SOCKET os_socket;
	#define OS_BAD_SOCKET   INVALID_SOCKET
	#define os_close        closesocket
#else
	typedef int os_socket;
	#define OS_BAD_SOCKET   (-1)
	#define os_close        close
#endif

static os_socket to_os(plat_socket s) {

	return (os_socket)s;
}

//Converts between plat_addr (host byte order) and the system's sockaddr_in (network byte order)
static struct sockaddr_in to_sockaddr(const plat_addr *a) {

	struct sockaddr_in addr;
	memset(&addr, 0, sizeof addr);
	addr.sin_family = AF_INET;
	addr.sin_port = htons(a->port);
	addr.sin_addr.s_addr = htonl(a->ip);
	return addr;
}

static plat_addr from_sockaddr(const struct sockaddr_in *addr) {

	plat_addr a;
	a.ip = ntohl(addr->sin_addr.s_addr);
	a.port = ntohs(addr->sin_port);
	return a;
}

plat_socket plat_udp_open(uint16_t port) {

#ifdef _WIN32
	// Windows requires this before any socket function. Each one is matched by the WSACleanup
	// in plat_udp_close (or below, if opening fails). Windows counts them, so several sockets
	// can be open at once
	WSADATA wsa;
	if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
		return PLAT_BAD_SOCKET;
	}
#endif

	// Create a UDP socket (SOCK_DGRAM = UDP, AF_INET = IPv4)
	os_socket s = socket(AF_INET, SOCK_DGRAM, 0);
	if (s == OS_BAD_SOCKET) {
#ifdef _WIN32
		WSACleanup();
#endif
		return PLAT_BAD_SOCKET;
	}

	// Bind it to this computer only (127.0.0.1). Nothing on the network can reach it, and
	// no firewall asks about it
	plat_addr local = {PLAT_LOOPBACK, port};
	struct sockaddr_in addr = to_sockaddr(&local);
	if (bind(s, (struct sockaddr *)&addr, sizeof addr) != 0) {
		os_close(s);
#ifdef _WIN32
		WSACleanup();
#endif
		return PLAT_BAD_SOCKET;
	}

	// Don't let a child process inherit the socket. If one did, it would keep the port in use
	// after this program exits, and the next run couldn't open it
#ifdef _WIN32
	SetHandleInformation((HANDLE)s, HANDLE_FLAG_INHERIT, 0);

	// Stop a closed panel from turning into recvfrom errors (see SIO_UDP_CONNRESET above).
	// If this fails nothing breaks: the odd failed receive is just ignored
	BOOL report_reset = FALSE;
	DWORD bytes_returned = 0;
	WSAIoctl(s, SIO_UDP_CONNRESET, &report_reset, sizeof report_reset, NULL, 0, &bytes_returned, NULL, NULL);
#else
	fcntl(s, F_SETFD, FD_CLOEXEC);
#endif

	return (plat_socket)s;
}

int plat_udp_send(plat_socket s, const void *buf, size_t len, const plat_addr *to) {

	if (s == PLAT_BAD_SOCKET || buf == NULL || to == NULL) {
		return -1;
	}
	struct sockaddr_in addr = to_sockaddr(to);
	return (int)sendto(to_os(s), (const char *)buf, (int)len, 0, (const struct sockaddr *)&addr, sizeof addr);
}

int plat_udp_recv(plat_socket s, void *buf, size_t len, plat_addr *from) {

	if (s == PLAT_BAD_SOCKET || buf == NULL) {
		return -1;
	}
	struct sockaddr_in addr;
	socklen_t addr_len = sizeof addr;
	memset(&addr, 0, sizeof addr);
	int n = (int)recvfrom(to_os(s), (char *)buf, (int)len, 0, (struct sockaddr *)&addr, &addr_len);
	if (n >= 0 && from != NULL) {
		*from = from_sockaddr(&addr);
	}
	return n;
}

int plat_udp_wait(plat_socket s, int timeout_us) {

	if (s == PLAT_BAD_SOCKET) {
		return -1;
	}
	if (timeout_us < 0) {
		timeout_us = 0;
	}
#ifdef _WIN32
	fd_set fds;
	FD_ZERO(&fds);
	FD_SET(to_os(s), &fds);
	struct timeval tv = {timeout_us / 1000000, timeout_us % 1000000};
	int ready = select(0, &fds, NULL, NULL, &tv);      // Windows ignores the first argument
#else
	//poll() rather than select(): select() can't watch a file descriptor numbered 1024 or
	//above, which a busy program can reach. Its timeout is in milliseconds, rounded up here
	struct pollfd p = {to_os(s), POLLIN, 0};
	int ready = poll(&p, 1, (timeout_us + 999) / 1000);
	if (ready < 0 && errno == EINTR) {
		return 0;                               //a signal cut the wait short: treat it as a timeout
	}
#endif
	if (ready < 0) {
		return -1;
	}
	return ready > 0 ? 1 : 0;
}

void plat_udp_close(plat_socket s) {

	if (s == PLAT_BAD_SOCKET) {
		return;
	}
	os_close(to_os(s));
#ifdef _WIN32
	WSACleanup();                               //matches the WSAStartup in plat_udp_open
#endif
}
