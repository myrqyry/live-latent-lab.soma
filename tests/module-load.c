#include <obs.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool registered_type(const char *suffix, bool filter)
{
	const char *id;
	char expected[192];
	snprintf(expected, sizeof expected, "%s.%s", SOMA_MODULE_ID, suffix);
	for (size_t i = 0; filter ? obs_enum_filter_types(i, &id) : obs_enum_input_types(i, &id); ++i)
		if (strcmp(id, expected) == 0)
			return true;
	return false;
}

static bool check_type(const char *suffix, bool filter, bool expected)
{
	if (registered_type(suffix, filter) == expected)
		return true;
	fprintf(stderr, "Unexpected registration for %s (expected %d)\n", suffix, (int)expected);
	return false;
}

int main(int argc, char **argv)
{
	if (argc != 3)
		return 1;
	if (!obs_startup("en-US", NULL, NULL))
		return 2;
	obs_module_t *module = NULL;
	const char *binary = argv[1], *data = argv[2];
	const char *staged_binary = getenv("STARTER_TEST_MODULE_BINARY");
	const char *staged_data = getenv("STARTER_TEST_MODULE_DATA");
	if (!!staged_binary != !!staged_data || (staged_binary && (!*staged_binary || !*staged_data))) {
		obs_shutdown();
		return 1;
	}
	if (staged_binary) {
		binary = staged_binary;
		data = staged_data;
	}
	int result = obs_open_module(&module, binary, data);
	if (result != MODULE_SUCCESS || !module) {
		fprintf(stderr, "obs_open_module failed: %d\n", result);
		obs_shutdown();
		return 3;
	}
	if (!obs_init_module(module)) {
		obs_shutdown();
		return 4;
	}
	const char *name = NULL;
	const char *description = NULL;
	if (!obs_module_get_locale_string(module, "Plugin.Name", &name) || !name ||
	    !obs_module_get_locale_string(module, "Plugin.Description", &description) || !description ||
	    !obs_get_module_name(module) || strcmp(obs_get_module_name(module), name) ||
	    !obs_get_module_description(module) || strcmp(obs_get_module_description(module), description)) {
		fprintf(stderr, "Missing or incorrect localized plugin metadata\n");
		obs_shutdown();
		return 5;
	}
	// Ensure none of the historical demo source/filter IDs are registered.
	bool valid = true;
	valid = check_type("cuda-gl-edge", true, false) && valid;
	valid = check_type("gpu-worker-filter", true, false) && valid;
	valid = check_type("gpu-capture", true, false) && valid;
	valid = check_type("async-video-filter", true, false) && valid;
	valid = check_type("async-video", false, false) && valid;
	valid = check_type("audio-gain", true, false) && valid;
	valid = check_type("audio-analysis", true, false) && valid;
	valid = check_type("solid-source", false, false) && valid;
	valid = check_type("video-dim", true, false) && valid;
	obs_shutdown();
	if (!valid)
		return 6;
	fprintf(stderr, "Soma module registration and locale: PASS\n");
	return 0;
}
