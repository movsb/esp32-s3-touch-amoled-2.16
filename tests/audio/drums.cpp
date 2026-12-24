#include "levels.hpp"
#include <array>
#include <cassert>
#include <cstdio>

class Signal {
	meter::Analyzer analyzer;
	uint64_t sample = 0;

public:
	meter::Frame next(float bass_amplitude, float kick_amplitude = 0, float kick_time = 0, float bass_hz = 100, float kick_hz = 65)
	{
		std::array<int16_t, 220> samples;
		for (size_t i = 0; i < samples.size(); ++i, ++sample) {
			const double time = sample / static_cast<double>(meter::sample_rate);
			const double local = kick_time + i / static_cast<double>(meter::sample_rate);
			const double bass = bass_amplitude * std::sin(2 * 3.141592653589793 * bass_hz * time);
			const double kick = kick_amplitude * std::exp(-local / 0.045) * std::sin(2 * 3.141592653589793 * kick_hz * local);
			samples[i] = static_cast<int16_t>(bass + kick);
		}
		return analyzer.process(samples.data(), samples.size());
	}
};

int main()
{
	// The onset-only detector must settle, while the displayed hybrid level
	// still follows continuous bass after its initial onset,
	// including tones whose periods do not fit the 10 ms capture window.
	for (const float hz : {50.0f, 65.0f, 100.0f, 130.0f}) {
		Signal signal;
		float settled_peak = meter::signal_floor_db;
		meter::Frame frame;
		for (int i = 0; i < 300; ++i) {
			frame = signal.next(10000, 0, 0, hz);
			if (i > 100)
				settled_peak = std::max(settled_peak, frame.drum_level);
		}
		assert(frame.bass_rms > -20);
		assert(settled_peak < -55);
		const auto hybrid = frame.band(meter::Band::drums);
		assert(hybrid.rms > -30);
		assert(hybrid.rms >= frame.bass_rms - 8);
		assert(hybrid.rms <= std::max(frame.bass_rms, frame.rms));
	}

	// Four decaying low-frequency bursts over a sustained bass note must
	// produce four distinct needle rises, with room to rebound between hits.
	Signal music;
	meter::Frame backing;
	for (int i = 0; i < 100; ++i)
		backing = music.next(2500);
	const float backing_level = backing.band(meter::Band::drums).rms + 12;
	meter::Ballistics needle;
	for (int hit = 0; hit < 4; ++hit) {
		float crest = meter::floor_db;
		float early = meter::floor_db;
		for (int i = 0; i < 50; ++i) {
			const auto frame = music.next(2500, 9000, i * 220.0f / meter::sample_rate);
			assert(std::isfinite(frame.drum_level));
			needle.update(frame.band(meter::Band::drums), 12, meter::beat, 220.0f / meter::sample_rate);
			crest = std::max(crest, needle.level);
			if (i < 6)
				early = std::max(early, needle.level);
		}
		assert(early > -25);
		assert(crest > backing_level + 6);
		assert(needle.level < crest - 8);
		assert(needle.level > meter::floor_db + 20);
	}

	// A gradual swell must not keep retriggering the hit envelope.
	Signal swell;
	float late_peak = meter::floor_db;
	for (int i = 0; i < 300; ++i) {
		const auto frame = swell.next(std::min(12000.0f, i * 40.0f));
		if (i > 150)
			late_peak = std::max(late_peak, frame.drum_level);
	}
	assert(late_peak < -50);
	const meter::Frame modes{-10, -4, true, true, -28, -20, -32, -31};
	const auto combined = modes.band(meter::Band::drums);
	assert(combined.rms >= modes.drum_level);
	assert(combined.rms >= modes.rms - 14);
	assert(combined.rms <= std::max({modes.rms, modes.bass_rms, modes.drum_level}) + 1);
	assert(combined.peak >= combined.rms);
	assert(meter::rhythm_mix(meter::signal_floor_db, meter::signal_floor_db) == meter::signal_floor_db);
	// A drum-only input is never attenuated, even below the visible floor.
	for (const float level : {-24.0f, -65.0f, -80.0f})
		assert(std::abs(meter::rhythm_mix(meter::signal_floor_db, level) - level) < 0.01f);
	// A gradual change in bass remains visible even without any onset events.
	const float quiet_bass = meter::rhythm_mix(-40, meter::signal_floor_db);
	const float loud_bass = meter::rhythm_mix(-20, meter::signal_floor_db);
	assert(std::abs(loud_bass - quiet_bass - 20) < 0.01f);

	// No bass backing: test low kicks, mid-frequency drums, high-frequency
	// percussion and quiet bursts previously lost before display gain.
	for (const float hz : {65.0f, 180.0f, 1200.0f, 4000.0f}) {
		for (const float volume : {5000.0f, 32.0f}) {
			Signal solo;
			meter::Ballistics meter;
			float crest = meter::floor_db;
			float detected = meter::signal_floor_db;
			for (int i = 0; i < 80; ++i) {
				const auto frame = solo.next(0, volume, i * 220.0f / meter::sample_rate, 100, hz);
				detected = std::max(detected, frame.drum_level);
				meter.update(frame.band(meter::Band::drums), volume < 100 ? 36 : 12, meter::beat, 220.0f / meter::sample_rate);
				crest = std::max(crest, meter.level);
			}
			assert(detected > meter::signal_floor_db + 20);
			assert(crest > -45);
			assert(meter.level < crest - 20);
		}
	}

	// Snare-like decaying broadband noise, with no low sine or bass backing.
	meter::Analyzer snare;
	uint32_t noise = 1;
	for (int hit = 0; hit < 3; ++hit) {
		float peak = meter::signal_floor_db;
		for (int block = 0; block < 50; ++block) {
			std::array<int16_t, 220> samples;
			for (size_t i = 0; i < samples.size(); ++i) {
				noise = noise * 1664525u + 1013904223u;
				const float random = static_cast<int>(noise >> 16) / 32768.0f - 1;
				const float time = (block * samples.size() + i) / static_cast<float>(meter::sample_rate);
				samples[i] = static_cast<int16_t>(5000 * random * std::exp(-time / 0.035f));
			}
			const auto frame = snare.process(samples.data(), samples.size());
			peak = std::max(peak, frame.drum_level);
		}
		assert(peak > -30);
	}
	// Even a missed detector event retains a small full-band fallback.
	const meter::Frame missed{-35, -30, false, true};
	assert(missed.band(meter::Band::drums).rms > -50);
	meter::Ballistics quiet_hit;
	const meter::Frame weak{-70, -65, false, true};
	for (int i = 0; i < 100; ++i)
		quiet_hit.update(weak, 36, meter::beat, 0.02f);
	assert(std::abs(quiet_hit.level + 34) < 0.1f);
	assert(modes.band(meter::Band::drums).clipped);
	std::puts("drums: solo/quiet low-mid-high bursts, snare-like noise, bass bed, rebound and silence passed");
}
