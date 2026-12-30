// unity_output.cpp: catches Unity's output one character at a time, and sends it
// over USB serial through libDaisy's logger, one line at a time.
#include "daisy_seed.h"

using namespace daisy;

// Unity's lines are usually short, but a long file path can make one longer
// than this; a full buffer is simply sent early, and the line carries on.
// libDaisy's logger formats into a 128-byte buffer, so stay safely below that.
static char   line[100];
static size_t line_len = 0;

// Sends whatever is in the buffer, without adding a newline
static void send_partial() {
	
	if(line_len > 0)
	{
		line[line_len] = '\0';
		DaisySeed::Print("%s", line);
		line_len = 0;
	}
}

// Called by Unity for every character it prints
extern "C" void unity_output_char(int c) {
	
	if(c == '\n')
	{
		line[line_len] = '\0';
		DaisySeed::PrintLine("%s", line);   // PrintLine adds the line ending itself
		line_len = 0;
		return;
	}
	if(c == '\r')
	{
		return;                             // PrintLine already ends lines properly
	}
	if(line_len == sizeof(line) - 1)        // keep one byte for the '\0'
	{
		send_partial();
	}
	line[line_len++] = (char)c;
}

// Called by Unity at the end of each test and of the run: send any part line
extern "C" void unity_output_flush(void) {
	
	send_partial();
}

extern "C" int _write(int fd, char* ptr, int len) {
	
	(void)fd;								// stdout and stderr both go to USB
	for (int i = 0; i < len; i++) {
		unity_output_char(ptr[i]);			// the same line buffering as Unity's output
	}
	return len;
}
