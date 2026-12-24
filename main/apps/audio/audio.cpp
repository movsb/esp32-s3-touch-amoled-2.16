#include "audio.hpp"
#include <atomic>
#include <memory>
#include <new>
#include "bsp/esp-bsp.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/task.h"

namespace audio {
namespace {
portMUX_TYPE mutex = portMUX_INITIALIZER_UNLOCKED;
meter::Frame frame;
float pending_rms = meter::signal_floor_db;
float pending_bass_rms = meter::signal_floor_db;
float pending_drum_level = meter::signal_floor_db;
int64_t last_read = 0;
esp_codec_dev_handle_t mic;
EventGroupHandle_t activity;
TaskHandle_t capture_task;
constexpr EventBits_t running = BIT0;
constexpr EventBits_t paused = BIT1;
constexpr EventBits_t started = BIT2;
constexpr EventBits_t failed = BIT3;
constexpr EventBits_t terminate = BIT4;
constexpr EventBits_t finished = BIT5;
std::atomic<bool> spectrum_enabled{false};
std::unique_ptr<spectrum::Analyzer> frequency_analyzer;
spectrum::Frame frequency_frame;
int64_t last_spectrum = 0;

void capture(void *)
{
	int16_t samples[220]; // About 10 ms at 22.05 kHz; mono.
	meter::Analyzer analyzer;
	bool announced = false;
	bool was_spectrum_enabled = false;
	bool spectrum_announced = false;
	bool codec_open = true;
	for (;;) {
		if (xEventGroupGetBits(activity) & terminate)
			break;
		if (!(xEventGroupGetBits(activity) & running)) {
			if (codec_open)
				esp_codec_dev_close(mic);
			codec_open = false;
			xEventGroupClearBits(activity, started);
			xEventGroupSetBits(activity, paused);
			xEventGroupWaitBits(activity, running | terminate, pdFALSE, pdFALSE, portMAX_DELAY);
			if (xEventGroupGetBits(activity) & terminate)
				break;
			xEventGroupClearBits(activity, paused);
			esp_codec_dev_sample_info_t format{};
			format.sample_rate = meter::sample_rate;
			format.channel = 1;
			format.bits_per_sample = 16;
			codec_open = esp_codec_dev_open(mic, &format) == ESP_CODEC_DEV_OK;
			if (!codec_open || esp_codec_dev_set_in_gain(mic, 24.0f) != ESP_CODEC_DEV_OK) {
				xEventGroupClearBits(activity, running);
				xEventGroupSetBits(activity, failed);
				vTaskDelay(pdMS_TO_TICKS(250));
				continue;
			}
			analyzer = {};
			was_spectrum_enabled = false;
			portENTER_CRITICAL(&mutex);
			frame = {};
			pending_rms = pending_bass_rms = pending_drum_level = meter::signal_floor_db;
			last_read = last_spectrum = 0;
			frequency_frame = {};
			portEXIT_CRITICAL(&mutex);
		}
		xEventGroupClearBits(activity, paused);
		xEventGroupSetBits(activity, started);
		const int result = esp_codec_dev_read(mic, samples, sizeof samples);
		const auto next = result == ESP_CODEC_DEV_OK ? analyzer.process(samples, 220) : meter::Frame{};
		portENTER_CRITICAL(&mutex);
		const float pending_peak = frame.peak;
		const float pending_bass_peak = frame.bass_peak;
		const float pending_drum_peak = frame.drum_peak;
		const bool pending_clip = frame.clipped;
		frame = next;
		pending_rms = std::max(pending_rms, next.rms);
		pending_bass_rms = std::max(pending_bass_rms, next.bass_rms);
		pending_drum_level = std::max(pending_drum_level, next.drum_level);
		frame.peak = std::max(frame.peak, pending_peak);
		frame.bass_peak = std::max(frame.bass_peak, pending_bass_peak);
		frame.drum_peak = std::max(frame.drum_peak, pending_drum_peak);
		frame.clipped |= pending_clip;
		last_read = esp_timer_get_time();
		portEXIT_CRITICAL(&mutex);
		const bool active = spectrum_enabled.load(std::memory_order_relaxed);
		if (active && !was_spectrum_enabled) {
			frequency_analyzer->reset();
			spectrum_announced = false;
		}
		was_spectrum_enabled = active;
		if (active && result == ESP_CODEC_DEV_OK) {
			const auto start = esp_timer_get_time();
			if (frequency_analyzer->push(samples, 220)) {
				const auto completed = esp_timer_get_time();
				portENTER_CRITICAL(&mutex);
				frequency_frame = frequency_analyzer->latest();
				last_spectrum = completed;
				portEXIT_CRITICAL(&mutex);
				if (!spectrum_announced) {
					ESP_LOGI("spectrum", "2048-point FFT ready: 16 bands, 32-8000 Hz, compute=%lld us", static_cast<long long>(completed - start));
					spectrum_announced = true;
				}
			}
		}
		if (result == ESP_CODEC_DEV_OK && !announced) {
			ESP_LOGI("audio", "Microphone capture ready: 22050 Hz, mono, 220 samples/frame");
			announced = true;
		}
		if (result != ESP_CODEC_DEV_OK) {
			ESP_LOGW("audio", "Microphone read failed: %d", result);
			vTaskDelay(pdMS_TO_TICKS(250));
		}
	}
	if (codec_open)
		esp_codec_dev_close(mic);
	xEventGroupSetBits(activity, finished);
	vTaskSuspend(nullptr);
}
} // namespace

bool start()
{
	if (capture_task)
		return true;
	frequency_analyzer.reset(new (std::nothrow) spectrum::Analyzer);
	if (!frequency_analyzer)
		return false;
	if (!mic)
		mic = bsp_audio_codec_microphone_init();
	if (!mic) {
		frequency_analyzer.reset();
		return false;
	}
	esp_codec_dev_sample_info_t format{};
	format.sample_rate = meter::sample_rate;
	format.channel = 1;
	format.bits_per_sample = 16;
	if (esp_codec_dev_open(mic, &format) != ESP_CODEC_DEV_OK
		|| esp_codec_dev_set_in_gain(mic, 24.0f) != ESP_CODEC_DEV_OK) {
		esp_codec_dev_close(mic);
		frequency_analyzer.reset();
		return false;
	}
	activity = xEventGroupCreate();
	if (!activity) {
		esp_codec_dev_close(mic);
		frequency_analyzer.reset();
		return false;
	}
	xEventGroupSetBits(activity, running);
	if (xTaskCreate(capture, "mic", 6144, nullptr, 5, &capture_task) != pdPASS) {
		esp_codec_dev_close(mic);
		frequency_analyzer.reset();
		vEventGroupDelete(activity);
		activity = nullptr;
		return false;
	}
	return true;
}

void stop()
{
	if (activity) {
		xEventGroupSetBits(activity, terminate);
		xEventGroupWaitBits(activity, finished, pdFALSE, pdTRUE, portMAX_DELAY);
		while (eTaskGetState(capture_task) != eSuspended)
			vTaskDelay(1);
		vTaskDelete(capture_task);
		capture_task = nullptr;
		vEventGroupDelete(activity);
		activity = nullptr;
	}
	frequency_analyzer.reset();
	spectrum_enabled.store(false, std::memory_order_relaxed);
	portENTER_CRITICAL(&mutex);
	frame = {};
	frequency_frame = {};
	pending_rms = pending_bass_rms = pending_drum_level = meter::signal_floor_db;
	last_read = last_spectrum = 0;
	portEXIT_CRITICAL(&mutex);
}

void set_active(bool active)
{
	if (!activity)
		return;
	if (active) {
		xEventGroupClearBits(activity, failed);
		xEventGroupSetBits(activity, running);
		xEventGroupWaitBits(activity, started | failed, pdFALSE, pdFALSE, portMAX_DELAY);
	} else {
		xEventGroupClearBits(activity, running);
		xEventGroupWaitBits(activity, paused, pdFALSE, pdTRUE, portMAX_DELAY);
	}
}

meter::Frame latest()
{
	portENTER_CRITICAL(&mutex);
	auto result = frame;
	result.rms = std::max(result.rms, pending_rms);
	result.bass_rms = std::max(result.bass_rms, pending_bass_rms);
	result.drum_level = std::max(result.drum_level, pending_drum_level);
	pending_rms = meter::signal_floor_db;
	pending_bass_rms = meter::signal_floor_db;
	pending_drum_level = meter::signal_floor_db;
	const auto age = esp_timer_get_time() - last_read;
	frame.peak = meter::signal_floor_db;
	frame.bass_peak = meter::signal_floor_db;
	frame.drum_peak = meter::signal_floor_db;
	frame.clipped = false;
	portEXIT_CRITICAL(&mutex);
	if (age > 500000)
		return {};
	return result;
}
void set_spectrum_enabled(bool enabled)
{
	portENTER_CRITICAL(&mutex);
	frequency_frame = {};
	last_spectrum = 0;
	portEXIT_CRITICAL(&mutex);
	spectrum_enabled.store(enabled, std::memory_order_relaxed);
}

spectrum::Frame latest_spectrum()
{
	portENTER_CRITICAL(&mutex);
	auto result = frequency_frame;
	const auto age = esp_timer_get_time() - last_spectrum;
	portEXIT_CRITICAL(&mutex);
	if (age > 500000)
		return {};
	return result;
}
} // namespace audio
