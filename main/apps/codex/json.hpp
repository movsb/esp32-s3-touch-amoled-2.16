#pragma once
#include <memory>
#include "cJSON.h"

struct JsonDeleter {
	void operator()(cJSON *value) const { cJSON_Delete(value); }
};
using Json = std::unique_ptr<cJSON, JsonDeleter>;
