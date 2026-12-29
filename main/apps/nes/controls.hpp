#pragma once
#include <array>
#include <cstdint>

namespace fc {
class Controls {
	struct Contact { const void *id = nullptr; uint8_t keys = 0; };
	std::array<Contact, 5> contacts{};
public:
	void clear() { contacts = {}; }
	void set(const void *id, uint8_t keys)
	{
		for (auto &contact : contacts) {
			if (contact.id == id) {
				contact = keys ? Contact{id, keys} : Contact{};
				return;
			}
		}
		if (keys) {
			for (auto &contact : contacts) {
				if (!contact.id) {
					contact = {id, keys};
					return;
				}
			}
		}
	}
	uint8_t value() const
	{
		uint8_t result = 0;
		for (const auto &contact : contacts)
			result |= contact.keys;
		return result;
	}
};
}
