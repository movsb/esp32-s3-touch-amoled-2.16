#include "spectrum.hpp"
#include <array>
#include <cassert>
#include <cstdio>

static spectrum::Frame tone(float frequency, float amplitude = 8192, float second_frequency = 0)
{
	spectrum::Analyzer analyzer;
	std::array<int16_t, 220> samples;
	for (size_t block = 0; block < 35; ++block) {
		for (size_t i = 0; i < samples.size(); ++i) {
			const double time = (block * samples.size() + i) / static_cast<double>(meter::sample_rate);
			const double value = amplitude * std::sin(2 * 3.141592653589793 * frequency * time)
				+ (second_frequency ? amplitude * std::sin(2 * 3.141592653589793 * second_frequency * time) : 0);
			samples[i] = static_cast<int16_t>(value);
		}
		analyzer.push(samples.data(), samples.size());
	}
	assert(analyzer.latest().valid);
	return analyzer.latest();
}

int main()
{
	spectrum::Analyzer analyzer;
	std::array<int16_t, spectrum::fft_size> samples{};
	assert(!analyzer.latest().valid);
	assert(!analyzer.push(samples.data(), spectrum::fft_size - 1));
	assert(analyzer.push(samples.data(), 1));
	for (float db : analyzer.latest().levels)
		assert(db == meter::signal_floor_db);
	assert(!analyzer.push(samples.data(), spectrum::hop_size - 1));
	assert(analyzer.push(samples.data(), 1));
	analyzer.reset();
	assert(!analyzer.latest().valid);
	samples.fill(8192);
	assert(analyzer.push(samples.data(), samples.size()));
	for (float db : analyzer.latest().levels)
		assert(db <= -90);

	// Every bar must correspond to its actual frequency range.
	for (size_t band = 0; band < spectrum::band_count; ++band) {
		const float center = std::sqrt(spectrum::edges[band] * spectrum::edges[band + 1]);
		const auto frame = tone(center);
		const size_t strongest = std::max_element(frame.levels.begin(), frame.levels.end()) - frame.levels.begin();
		assert(strongest == band);
	}
	// A quarter-scale sine has about -15.05 dBFS RMS, including off-bin tones.
	for (const float hz : {1183.0f, 1234.0f, 3300.0f}) {
		const auto frame = tone(hz);
		const float peak = *std::max_element(frame.levels.begin(), frame.levels.end());
		assert(std::abs(peak + 15.05f) < 0.2f);
	}
	const auto mixed = tone(300, 4096, 2400);
	assert(std::abs(mixed.levels[6] + 21.07f) < 0.2f);
	assert(std::abs(mixed.levels[12] + 21.07f) < 0.2f);
	// Weak signals survive until the UI applies sensitivity gain.
	const auto weak = tone(1200, 16);
	assert(weak.levels[10] > -71 && weak.levels[10] < -69);
	std::puts("spectrum: silence, DC, overlap, all 16 bands, RMS normalization, mixed tones and weak input passed");
}
