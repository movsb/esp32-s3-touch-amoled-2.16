#pragma once
#include "json.hpp"

namespace account {
	struct Result {
		int status;
		Json data;
	};

	Result usage();
	void release();
}
