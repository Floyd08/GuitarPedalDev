#ifndef METRICS_REPORTER_H
#define METRICS_REPORTER_H

#include "metrics.h"

#define REPORTER_SLEEPINESS		670
#define METRICS_PORT            8125            // The UDP port the scope panel listens on	

int start_metrics_reporter(callback_metrics* metrics);
void stop_metrics_reporter(void);
static void metrics_setup_failure(void);

#endif