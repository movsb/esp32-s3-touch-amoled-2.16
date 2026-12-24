#include "levels.hpp"
#include <array>
#include <cassert>
#include <cstdio>

// Average many short capture windows: low tones need not fit an integer
// number of periods in the approximately 10 ms frame used on the device.
static meter::Frame measure(float frequency, bool mixed = false)
{
	meter::Analyzer analyzer;
	std::array<int16_t, 220> samples;
	double full_energy = 0;
	double bass_energy = 0;
	for (int block = 0; block < 200; ++block) {
		for (size_t i = 0; i < samples.size(); ++i) {
			const double time = (block * samples.size() + i) / static_cast<double>(meter::sample_rate);
			const double low = (mixed ? 3000 : 12000) * std::sin(2 * 3.141592653589793 * frequency * time);
			const double high = mixed ? 12000 * std::sin(2 * 3.141592653589793 * 1000 * time) : 0;
			samples[i] = static_cast<int16_t>(low + high);
		}
		const auto frame = analyzer.process(samples.data(), samples.size());
		assert(std::isfinite(frame.rms) && std::isfinite(frame.bass_rms));
		if (block >= 100) {
			full_energy += std::pow(10.0, frame.rms / 10.0);
			bass_energy += std::pow(10.0, frame.bass_rms / 10.0);
		}
	}
	meter::Frame result;
	result.rms = meter::db(std::sqrt(full_energy / 100));
	result.bass_rms = meter::db(std::sqrt(bass_energy / 100));
	return result;
}

int main()
{
	std::array<int16_t, 441> samples{};
	meter::Analyzer silence;
	auto frame = silence.process(samples.data(), samples.size());
	assert(frame.online && !frame.clipped);
	assert(frame.rms == meter::signal_floor_db && frame.peak == meter::signal_floor_db);
	assert(frame.bass_rms == meter::signal_floor_db && frame.bass_peak == meter::signal_floor_db);
	assert(!silence.process(samples.data(), 0).online);

	// A half-scale sine has -9.03 dBFS RMS, even with a DC offset.
	meter::Analyzer sine;
	for (int block = 0; block < 30; ++block) {
		for (size_t i = 0; i < samples.size(); ++i)
			samples[i] = static_cast<int16_t>(4000 + 16384 * std::sin(2 * 3.141592653589793 * 1000 * (block * 441 + i) / 22050));
		frame = sine.process(samples.data(), samples.size());
	}
	assert(std::abs(frame.rms + 9.03f) < 0.15f);
	assert(!frame.clipped);

	meter::Analyzer dc;
	samples.fill(12000);
	for (int block = 0; block < 30; ++block)
		frame = dc.process(samples.data(), samples.size());
	assert(frame.rms == meter::signal_floor_db && frame.bass_rms == meter::signal_floor_db);
	samples.fill(-32768);
	assert(dc.process(samples.data(), samples.size()).clipped);

	// Bass is retained; vocals/cymbals and subsonic motion are suppressed.
	const auto kick = measure(100);
	assert(std::abs(kick.bass_rms - kick.rms) < 1);
	for (const float hz : {60.0f, 150.0f}) {
		const auto tone = measure(hz);
		assert(std::abs(tone.bass_rms - tone.rms) < 2);
	}
	const auto treble = measure(1000);
	assert(kick.bass_rms - treble.bass_rms > 25);
	assert(kick.bass_rms - measure(4000).bass_rms > 40);
	assert(kick.bass_rms - measure(10).bass_rms > 20);
	// Loud treble must not drown out a bass tone 12 dB quieter.
	const auto mixed = measure(100, true);
	assert(std::abs(mixed.bass_rms - (kick.bass_rms - 12.04f)) < 1);
	const meter::Frame bands{-10, -4, true, true, -28, -20};
	assert(bands.band(meter::Band::full).rms == -10 && bands.band(meter::Band::bass).rms == -28);
	assert(bands.band(meter::Band::bass).peak == -20 && bands.band(meter::Band::bass).clipped);

	meter::Ballistics dynamics;
	const meter::Frame loud{-12, -6, false, true};
	for (int i = 0; i < 100; ++i)
		dynamics.update(loud, 0, meter::slow, 0.02f);
	assert(std::abs(dynamics.level + 12) < 0.1f);
	assert(dynamics.peak == -6);
	for (int i = 0; i < 40; ++i)
		dynamics.update({}, 0, meter::slow, 0.02f);
	assert(dynamics.level < -20 && dynamics.peak == -6);
	for (int i = 0; i < 100; ++i)
		dynamics.update({}, 0, meter::slow, 0.02f);
	assert(dynamics.peak < -20);

	meter::Ballistics fast, slow, saturated;
	for (int i = 0; i < 15; ++i) {
		fast.update(loud, 0, meter::fast, 0.02f);
		slow.update(loud, 0, meter::slow, 0.02f);
	}
	assert(fast.level > slow.level + 1);
	for (int i = 0; i < 200; ++i)
		saturated.update(loud, 36, meter::fast, 0.02f);
	assert(saturated.level <= 0 && saturated.level > -0.01f && saturated.peak == 0);
	// A 10 ms drum hit must register on the next 20 ms UI frame and
	// rebound before the next eighth-note at a synthetic 120 BPM.
	meter::Ballistics beat;
	for (int hit = 0; hit < 8; ++hit) {
		beat.update(loud, 0, meter::fast, 0.02f);
		assert(beat.level > -13.0f);
		const float crest = beat.level;
		for (int i = 0; i < 10; ++i)
			beat.update({}, 0, meter::fast, 0.02f);
		assert(beat.level < crest - 20);
		assert(beat.peak < -9);
	}
	// Digital gain must never turn numerical silence into a visible floor.
	meter::Ballistics quiet;
	for (int i = 0; i < 100; ++i)
		quiet.update({}, 36, meter::fast, 0.02f);
	assert(quiet.level == meter::floor_db);
	std::puts("levels: RMS, bass rejection/selectivity, DC, clipping, fast response and peak hold passed");
}
