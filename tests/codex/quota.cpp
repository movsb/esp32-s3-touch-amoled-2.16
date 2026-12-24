#include <assert.h>
#include <stdlib.h>
#include "quota.hpp"
#include "json.hpp"

int main(void)
{
	setenv("TZ", "CST-8", 1);
	tzset();
	Quota w{};
	assert(!parse_quota(nullptr, w));
	Json obj(cJSON_Parse("{\"rate_limit\":{\"primary_window\":{\"used_percent\":0,"
		"\"limit_window_seconds\":18000,\"reset_at\":1735689600},\"secondary_window\":"
		"{\"used_percent\":100,\"limit_window_seconds\":604800}}}"));
	assert(parse_quota(obj.get(), w));
	assert(w[0].pct == 0 && w[0].minutes == 300 && !strcmp(w[0].reset, "01/01 08:00"));
	char text[24];
	w[0].countdown(text, 1735689600 - 90000);
	assert(!strcmp(text, "1d 01h"));
	w[0].countdown(text, 1735689600 - 3660);
	assert(!strcmp(text, "1h 01m"));
	w[0].countdown(text, 1735689600);
	assert(!strcmp(text, "Due"));
	assert(w[1].pct == 100 && w[1].minutes == 10080);
	obj.reset(cJSON_Parse("{\"rate_limit\":{\"primary_window\":{\"used_percent\":22}}}"));
	assert(parse_quota(obj.get(), w) && w[1].pct == -1 && !strcmp(w[0].reset, "--"));
	w[0].countdown(text, 1735689600);
	assert(!strcmp(text, "--"));
	return 0;
}
