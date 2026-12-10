#ifndef METRICS_REPORTER_H
#define METRICS_REPORTER_H

#include "metrics.h"

// Builds on Windows, macOS and Linux. Its socket, thread and sleeping come from platform.c,
// so build and link that too (see platform.h for the link flags each system needs).

#define REPORTER_SLEEPINESS		670
#define METRICS_PORT            8125            // The UDP port 

int start_metrics_reporter(callback_metrics* metrics);
void stop_metrics_reporter(void);

#endif
