#pragma once
#include "levels.hpp"
#include <array>
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace spectrum {
constexpr size_t band_count = 16;
constexpr size_t fft_size = 2048;
constexpr size_t hop_size = 512;
inline constexpr std::array<float, band_count + 1> edges{
	32, 45, 63, 90, 125, 180, 250, 355, 500, 710, 1000, 1400, 2000, 2800, 4000, 5600, 8000
};

struct Frame {
	std::array<float, band_count> levels;
	bool valid = false;

	Frame() { levels.fill(meter::signal_floor_db); }
};

// Streaming Hann-windowed, radix-2 FFT. All buffers are owned by the analyzer:
// instantiate it statically on the MCU, never on a small FreeRTOS task stack.
class Analyzer {
	std::array<float, fft_size> ring{};
	std::array<float, fft_size> real{};
	std::array<float, fft_size> imag{};
	std::array<float, fft_size> window{};
	std::array<float, fft_size / 2> cosine{};
	std::array<float, fft_size / 2> sine{};
	size_t write = 0;
	size_t filled = 0;
	size_t since_fft = 0;
	float previous = 0;
	float highpass = 0;
	bool primed = false;
	float power_scale = 0;
	Frame output;

	void analyze()
	{
		for (size_t i = 0; i < fft_size; ++i) {
			real[i] = ring[(write + i) & (fft_size - 1)] * window[i];
			imag[i] = 0;
		}
		for (size_t i = 1, reversed = 0; i < fft_size; ++i) {
			size_t bit = fft_size >> 1;
			while (reversed & bit) {
				reversed ^= bit;
				bit >>= 1;
			}
			reversed ^= bit;
			if (i < reversed) {
				std::swap(real[i], real[reversed]);
				std::swap(imag[i], imag[reversed]);
			}
		}
		for (size_t length = 2; length <= fft_size; length <<= 1) {
			const size_t half = length / 2;
			const size_t stride = fft_size / length;
			for (size_t base = 0; base < fft_size; base += length) {
				for (size_t offset = 0; offset < half; ++offset) {
					const size_t first = base + offset;
					const size_t second = first + half;
					const size_t twiddle = offset * stride;
					const float re = cosine[twiddle] * real[second] - sine[twiddle] * imag[second];
					const float im = sine[twiddle] * real[second] + cosine[twiddle] * imag[second];
					real[second] = real[first] - re;
					imag[second] = imag[first] - im;
					real[first] += re;
					imag[first] += im;
				}
			}
		}
		for (size_t band = 0; band < band_count; ++band) {
			const size_t first = std::max<size_t>(1, std::ceil(edges[band] * fft_size / meter::sample_rate));
			const size_t end = std::min<size_t>(fft_size / 2, std::ceil(edges[band + 1] * fft_size / meter::sample_rate));
			double power = 0;
			for (size_t bin = first; bin < end; ++bin)
				power += real[bin] * real[bin] + imag[bin] * imag[bin];
			output.levels[band] = meter::db(std::sqrt(power * power_scale));
		}
		output.valid = true;
	}

public:
	Analyzer()
	{
		static_assert((fft_size & (fft_size - 1)) == 0);
		double window_power = 0;
		for (size_t i = 0; i < fft_size; ++i) {
			window[i] = 0.5f - 0.5f * std::cos(2 * 3.14159265358979323846 * i / (fft_size - 1));
			window_power += window[i] * window[i];
		}
		// One-sided Parseval normalization, compensating Hann window power.
		power_scale = 2.0 / (fft_size * window_power);
		for (size_t i = 0; i < fft_size / 2; ++i) {
			const double angle = -2 * 3.14159265358979323846 * i / fft_size;
			cosine[i] = std::cos(angle);
			sine[i] = std::sin(angle);
		}
	}

	void reset()
	{
		write = filled = since_fft = 0;
		previous = highpass = 0;
		primed = false;
		output = {};
	}

	bool push(const int16_t *samples, size_t count)
	{
		bool produced = false;
		for (size_t i = 0; i < count; ++i) {
			const float input = samples[i] / 32768.0f;
			if (!primed) {
				previous = input;
				primed = true;
			}
			highpass = input - previous + 0.995f * highpass;
			previous = input;
			ring[write] = highpass;
			write = (write + 1) & (fft_size - 1);
			filled = std::min(fft_size, filled + 1);
			++since_fft;
			if (filled == fft_size && since_fft >= hop_size) {
				analyze();
				since_fft = 0;
				produced = true;
			}
		}
		return produced;
	}

	const Frame &latest() const { return output; }
};
} // namespace spectrum
