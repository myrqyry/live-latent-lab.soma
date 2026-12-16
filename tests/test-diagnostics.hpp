#pragma once
#include <cstdio>

// Named failure diagnostics for the script-style test binaries. Keeps the
// existing integer exit code stable while reporting where it came from.
#define SOMA_TEST_FAIL(code)                                                      \
	do {                                                                      \
		std::fprintf(stderr, "soma test failed: code=%d file=%s line=%d\n", \
			     int(code), __FILE__, __LINE__);                      \
		return (code);                                                    \
	} while (0)
