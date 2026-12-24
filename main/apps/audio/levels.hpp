#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace meter {
constexpr float floor_db = -60.0f; // Visible scale floor.
constexpr float signal_floor_db = -96.0f; // Preserve quiet input until after display gain.
constexpr unsigned sample_rate = 22050;
constexpr float bass_boost_db = 6.0f;

enum class Band { drums, bass, full };

inline float db(float amplitude)
{
	return amplitude > 0 ? std::max(signal_floor_db, 20.0f * std::log10(amplitude)) : signal_floor_db;
}

// Keep the transient path at unity. Small continuous bass/full-band beds
// supply context even when the onset detector misses a hit. Combine envelope
// powers rather than averaging dB, and preserve weak inputs before gain.
inline float rhythm_mix(float bass_db, float drum_db, float full_db = signal_floor_db)
{
	const auto amplitude = [](float value) {
		return value > signal_floor_db ? std::pow(10.0f, value / 20.0f) : 0.0f;
	};
	const float bass = 0.4f * amplitude(bass_db);
	const float drum = amplitude(drum_db);
	const float full = 0.2f * amplitude(full_db);
	return db(std::sqrt(bass * bass + drum * drum + full * full));
}

struct Frame {
	float rms = signal_floor_db;
	float peak = signal_floor_db;
	bool clipped = false;
	bool online = false;
	float bass_rms = signal_floor_db;
	float bass_peak = signal_floor_db;
	float drum_level = signal_floor_db;
	float drum_peak = signal_floor_db;

	Frame band(Band selected) const
	{
		if (selected == Band::drums)
			return {rhythm_mix(bass_rms, drum_level, rms), rhythm_mix(bass_peak, drum_peak, peak), clipped, online};
		return {selected == Band::bass ? bass_rms : rms, selected == Band::bass ? bass_peak : peak, clipped, online};
	}
};

// Second-order Butterworth sections, using transposed direct form II.
// The two sections isolate bass without buffering a long FFT window.
class Biquad {
	float b0, b1, b2, a1, a2;
	float z1 = 0;
	float z2 = 0;

	Biquad(float cutoff, bool highpass)
	{
		const float omega = 2 * 3.14159265358979323846f * cutoff / sample_rate;
		const float cosine = std::cos(omega);
		const float alpha = std::sin(omega) / std::sqrt(2.0f);
		const float a0 = 1 + alpha;
		b0 = (highpass ? 1 + cosine : 1 - cosine) / (2 * a0);
		b1 = (highpass ? -2 : 2) * b0;
		b2 = b0;
		a1 = -2 * cosine / a0;
		a2 = (1 - alpha) / a0;
	}

public:
	static Biquad lowpass(float cutoff) { return {cutoff, false}; }
	static Biquad highpass(float cutoff) { return {cutoff, true}; }

	float process(float input)
	{
		const float output = b0 * input + z1;
		z1 = b1 * input - a1 * output + z2;
		z2 = b2 * input - a2 * output;
		return output;
	}
};

// Follow band power quickly, then compare with its slower local background.
// Sustained bass settles into the background instead of keeping the needle up.
class DrumDetector {
	float fast_power = 0;
	float background_power = 0;
	float pulse = 0;
	float cooldown = 0;
	bool armed = true;

public:
	float process(float power, float dt)
	{
		const float follow = power > fast_power ? 0.004f : 0.022f;
		fast_power += (power - fast_power) * (1 - std::exp(-dt / follow));
		pulse *= std::exp(-dt / 0.080f);
		cooldown = std::max(0.0f, cooldown - dt);
		if (cooldown == 0 && fast_power <= background_power * 1.2f)
			armed = true;
		// Require a clear rise above the recent background and ignore very low input.
		if (armed && cooldown == 0 && fast_power > std::max(0.0000000001f, background_power * 1.35f)) {
			pulse = std::max(pulse, std::sqrt(fast_power - background_power));
			cooldown = 0.090f;
			armed = false;
		}
		background_power += (power - background_power) * (1 - std::exp(-dt / 0.180f));
		return pulse;
	}
};

// Stateful DC blocker, so mic bias cannot masquerade as sound energy.
class Analyzer {
	float previous = 0;
	float highpass = 0;
	Biquad bass_high = Biquad::highpass(40);
	Biquad bass_low = Biquad::lowpass(200);
	Biquad drum_high = Biquad::highpass(45);
	Biquad drum_low = Biquad::lowpass(150);
	DrumDetector drums;
	DrumDetector wide_drums;

public:
	Frame process(const int16_t *samples, size_t count)
	{
		if (!count)
			return {};
		double energy = 0;
		double bass_energy = 0;
		double drum_energy = 0;
		float peak = 0;
		float bass_peak = 0;
		bool clipped = false;
		for (size_t i = 0; i < count; ++i) {
			const float input = samples[i] / 32768.0f;
			highpass = input - previous + 0.995f * highpass;
			previous = input;
			energy += highpass * highpass;
			peak = std::max(peak, std::abs(highpass));
			const float bass = bass_low.process(bass_high.process(input));
			bass_energy += bass * bass;
			bass_peak = std::max(bass_peak, std::abs(bass));
			const float drum = drum_low.process(drum_high.process(input));
			drum_energy += drum * drum;
			clipped |= std::abs(static_cast<int>(samples[i])) >= 32700;
		}
		const float dt = static_cast<float>(count) / sample_rate;
		const float low_hit = drums.process(drum_energy / count, dt);
		const float wide_hit = wide_drums.process(energy / count, dt);
		const float hit = std::max(low_hit, wide_hit);
		return {db(std::sqrt(energy / count)), db(peak), clipped, true,
			db(std::sqrt(bass_energy / count)), db(bass_peak), db(hit), db(hit)};
	}
};

struct Response {
	float attack_ms;
	float release_ms;
	float peak_hold_ms;
	float peak_fall_db_per_second;
};

inline constexpr Response fast{8, 65, 120, 90};
inline constexpr Response beat{20, 100, 120, 60};
inline constexpr Response normal{45, 140, 400, 36};
inline constexpr Response slow{150, 350, 1200, 12};

class Ballistics {
	float envelope = 0;
	float held = floor_db;
	float hold_left = 0;

public:
	float level = floor_db;
	float peak = floor_db;

	void update(const Frame &frame, float gain_db, const Response &response, float dt)
	{
		const float target_db = std::clamp(frame.rms, signal_floor_db, 0.0f);
		const float target = target_db > signal_floor_db ? std::pow(10.0f, target_db / 20.0f) : 0.0f;
		const float tau = (target > envelope ? response.attack_ms : response.release_ms) * 0.001f;
		envelope += (target - envelope) * (1.0f - std::exp(-dt / tau));
		// Apply display gain after smoothing, so over-range input retains its decay.
		level = envelope > 0 ? std::clamp(20.0f * std::log10(envelope) + gain_db, floor_db, 0.0f) : floor_db;
		const float incoming = std::clamp(frame.peak + gain_db, floor_db, 0.0f);
		if (incoming >= held) {
			held = incoming;
			hold_left = response.peak_hold_ms * 0.001f;
		} else if (hold_left > 0) {
			hold_left -= dt;
		} else {
			held = std::max(incoming, held - response.peak_fall_db_per_second * dt);
		}
		peak = held;
	}
};
} // namespace meter
