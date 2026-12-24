#pragma once
#include <array>
#include <cstdio>
#include <time.h>
#include <string.h>
#include "cJSON.h"

struct Window {
	int pct, minutes;
	char reset[16];
	time_t resets_at{};

	void countdown(char (&out)[24], time_t now) const
	{
		if (!resets_at || pct < 0) {
			strcpy(out, "--");
			return;
		}
		const auto mins = (resets_at - now + 59) / 60;
		if (resets_at <= now)
			strcpy(out, "Due");
		else if (mins >= 1440)
			snprintf(out, sizeof out, "%dd %02dh", int(mins / 1440), int(mins / 60 % 24));
		else
			snprintf(out, sizeof out, "%dh %02dm", int(mins / 60), int(mins % 60));
	}
};
using Quota = std::array<Window, 2>;

inline bool parse_quota(const cJSON *data, Quota &w)
{
	cJSON *limits = cJSON_GetObjectItemCaseSensitive(data, "rate_limit");
	if (!limits)
		limits = cJSON_GetObjectItemCaseSensitive(data, "rate_limits");
	for (int i = 0; i < 2; i++) {
		cJSON *obj = cJSON_GetObjectItemCaseSensitive(limits, i ? "secondary_window" : "primary_window");
		double pct = cJSON_GetNumberValue(cJSON_GetObjectItemCaseSensitive(obj, "used_percent"));
		double secs = cJSON_GetNumberValue(cJSON_GetObjectItemCaseSensitive(obj, "limit_window_seconds"));
		double reset = cJSON_GetNumberValue(cJSON_GetObjectItemCaseSensitive(obj, "reset_at"));
		w[i].pct = pct >= 0 && pct <= 100 ? static_cast<int>(pct + 0.5) : -1;
		w[i].minutes = secs > 0 && secs < 31536000 ? static_cast<int>(secs / 60) : 0;
		w[i].resets_at = 0;
		strcpy(w[i].reset, "--");
		if (reset > 0 && reset < 4102444800.) {
			time_t t = static_cast<time_t>(reset);
			w[i].resets_at = t;
			struct tm tm;
			localtime_r(&t, &tm);
			strftime(w[i].reset, sizeof w[i].reset, "%m/%d %H:%M", &tm);
		}
	}
	return w[0].pct >= 0 || w[1].pct >= 0;
}
