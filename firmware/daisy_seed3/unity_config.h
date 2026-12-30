// unity_config.h: settings for Unity in the Seed test runner.
// Used when Unity and the tests are compiled with -DUNITY_INCLUDE_CONFIG_H.
#ifndef UNITY_CONFIG_H
#define UNITY_CONFIG_H

// Send Unity's output to the runner's own functions instead of putchar,
// because libDaisy provides no _write for putchar to end up in
#define UNITY_OUTPUT_CHAR(c)                     unity_output_char(c)
#define UNITY_OUTPUT_CHAR_HEADER_DECLARATION     unity_output_char(int c)
#define UNITY_OUTPUT_FLUSH()                     unity_output_flush()
#define UNITY_OUTPUT_FLUSH_HEADER_DECLARATION    unity_output_flush(void)

#endif
