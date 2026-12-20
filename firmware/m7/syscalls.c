#include <errno.h>
#include <unistd.h>

extern char end;            // defined in the renode linker script: where the heap starts
extern char _heap_limit;    // defined in the renode linker script: where the heap must stop

// Overrides for system calls we do need, but don't behave as we need them to
void* _sbrk(ptrdiff_t incr) {

	static char* brk = NULL;    // where the used heap ends now
	char *new_brk, *old_brk;

	if (brk == NULL) {
		brk = &end;
	}

	new_brk = brk + incr;

	if (new_brk > &_heap_limit) {
		errno = ENOMEM;
		return (void*)-1;
	}
	
	old_brk = brk;
	brk = new_brk;
	return old_brk;
}

// System calls newlib expects from an OS, but aren't needed by the firmware. They report 'not implemented'
ssize_t _read (int fd, void* buf, size_t len) {

	(void)fd;
	(void)buf;
	(void)len;

	return 0;
}

pid_t _getpid(void) {

	return 1;               // the only "process" there is
}

int _close (int fd) {

	(void)fd;

	errno = ENOSYS;

	return -1;
}

int _kill (pid_t pid, int sig) {

	(void)pid;
	(void)sig;

	errno = ENOSYS;

	return -1;
}

off_t _lseek (int fd, off_t offset, int whence) {

	(void)fd;
	(void)offset;
	(void)whence;

	errno = ENOSYS;

	return -1;
}