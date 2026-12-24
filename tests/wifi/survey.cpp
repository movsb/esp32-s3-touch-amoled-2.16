#include "survey.hpp"
#include <cassert>
#include <cstring>
#include <cstdio>

int main()
{
	using namespace wifi_survey;
	Survey survey;
	survey.add(missing);
	assert(survey.seen == 0 && survey.lost == 1 && survey.average() == missing);
	survey.add(-55);
	survey.add(-80);
	survey.add(missing);
	assert(survey.count == 4 && survey.lost == 2 && survey.seen == 2);
	assert(survey.weakest == -80 && survey.strongest == -55 && survey.average() == -67);
	assert(std::strcmp(quality(-55), "EXCELLENT") == 0);
	assert(std::strcmp(quality(-56), "GOOD") == 0);
	assert(std::strcmp(quality(-67), "GOOD") == 0);
	assert(std::strcmp(quality(-68), "FAIR") == 0);
	assert(std::strcmp(quality(-75), "FAIR") == 0);
	assert(std::strcmp(quality(-76), "WEAK / DEAD ZONE") == 0);
	assert(std::strcmp(quality(missing), "NO SIGNAL") == 0);
	for (int i = 0; i < 65; ++i)
		survey.add(-90 + i);
	assert(survey.history.front() == -85 && survey.history.back() == -26);
	survey = {};
	assert(!survey.count && !survey.seen && !survey.lost && survey.latest == missing);
	std::puts("WiFi survey: thresholds, missing samples, statistics, rolling history, reset passed");
}
