#include <plugin-support.h>
#include <util/base.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char message[4096];
static int level;
static int calls;
static int fail_alloc;
#ifdef TEST_WRAP_MALLOC
void *__real_malloc(size_t size);
void *__wrap_malloc(size_t size)
{
	return fail_alloc ? NULL : __real_malloc(size);
}
#endif

static void capture(int lvl, const char *format, va_list args, void *data)
{
	(void)data;
	level = lvl;
	++calls;
	vsnprintf(message, sizeof message, format, args);
}

int main(int argc, char **argv)
{
	base_set_log_handler(capture, NULL);
	char expected[4096];
	char format[1500];
	memset(format, 'x', sizeof format - 1);
	format[sizeof format - 1] = 0;
	void (*log_dynamic)(int, const char *, ...) = obs_log;
	if (argc > 1 && strcmp(argv[1], "oom") == 0) {
		fail_alloc = 1;
		obs_log(LOG_WARNING, "%s: %d%%", "short", 42);
		snprintf(expected, sizeof expected, "[%s] short: 42%%", PLUGIN_NAME);
		if (strcmp(message, expected) != 0 || calls != 1 || level != LOG_WARNING)
			return 1;
		log_dynamic(LOG_INFO, format);
		if (strcmp(message, format) != 0 || calls != 2 || level != LOG_INFO)
			return 2;
		return 0;
	}
	obs_log(LOG_WARNING, "%s: %d%%", "short", 42);
	snprintf(expected, sizeof expected, "[%s] short: 42%%", PLUGIN_NAME);
	if (strcmp(message, expected) != 0 || calls != 1 || level != LOG_WARNING)
		return 3;
	log_dynamic(LOG_INFO, format);
	snprintf(expected, sizeof expected, "[%s] %s", PLUGIN_NAME, format);
	if (strcmp(message, expected) != 0 || calls != 2 || level != LOG_INFO)
		return 4;
	return 0;
}
