#include "runtime.hpp"
#include "bsp/esp-bsp.h"
#include "engine.hpp"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include <algorithm>
#include <atomic>
#include <cstring>

namespace fc_runtime
{
namespace
{
fc::Engine engine;
TaskHandle_t task, audio_task;
EventGroupHandle_t events;
SemaphoreHandle_t frame_mutex;
esp_codec_dev_handle_t speaker;
uint16_t *frame;
bool fresh = false;
std::atomic<uint8_t> pad{0};
std::atomic<int> volume{40};
std::atomic<bool> reset_pending{false}, audio_ok{true}, audio_running{false};
constexpr EventBits_t running = BIT0, idle = BIT1, terminate = BIT2, finished = BIT3;
constexpr EventBits_t audio_idle = BIT4, audio_finished = BIT5;

bool open_speaker()
{
	if (!speaker)
		speaker = bsp_audio_codec_speaker_init();
	if (!speaker)
		return false;
	esp_codec_dev_sample_info_t format{};
	format.sample_rate = fc::sample_rate;
	format.channel = 1;
	format.bits_per_sample = 16;
	if (esp_codec_dev_open(speaker, &format) != ESP_CODEC_DEV_OK)
		return false;
	if (esp_codec_dev_set_out_vol(speaker, volume.load()) != ESP_CODEC_DEV_OK) {
		esp_codec_dev_close(speaker);
		return false;
	}
	return true;
}

void play_audio(void *)
{
	bool announced = false;
	for (;;) {
		if (!audio_running.load()) {
			xEventGroupSetBits(events, audio_idle);
			if (xEventGroupGetBits(events) & terminate)
				break;
			ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
			continue;
		}
		xEventGroupClearBits(events, audio_idle);
		const auto samples = engine.samples();
		const auto result = esp_codec_dev_write(speaker, const_cast<int16_t *>(samples.data()),
												samples.size_bytes());
		if (result != ESP_CODEC_DEV_OK) {
			audio_ok.store(false);
			audio_running.store(false);
		} else if (!announced &&
				   std::any_of(samples.begin(), samples.end(), [](int16_t v) { return v != 0; })) {
			ESP_LOGI("fc", "Anemoia nonzero APU PCM reached speaker (%u samples)",
					 static_cast<unsigned>(samples.size()));
			announced = true;
		}
	}
	xEventGroupSetBits(events, audio_idle | audio_finished);
	vTaskSuspend(nullptr);
}

void stop_audio()
{
	audio_running.store(false);
	xTaskNotifyGive(audio_task);
	xEventGroupWaitBits(events, audio_idle, pdFALSE, pdTRUE, portMAX_DELAY);
}

void start_audio()
{
	xEventGroupClearBits(events, audio_idle);
	audio_running.store(true);
	xTaskNotifyGive(audio_task);
}

void emulate(void *)
{
	bool codec_open = false;
	int applied_volume = -1;
	int64_t next = 0;
	unsigned count = 0;
	int64_t report_time = 0, compute_time = 0;
	unsigned report_frames = 0;
	for (;;) {
		const auto state = xEventGroupGetBits(events);
		if (state & terminate)
			break;
		if (!(state & running)) {
			stop_audio();
			if (codec_open)
				esp_codec_dev_close(speaker);
			codec_open = false;
			xEventGroupSetBits(events, idle);
			xEventGroupWaitBits(events, running | terminate, pdFALSE, pdFALSE, portMAX_DELAY);
			if (xEventGroupGetBits(events) & terminate)
				break;
			xEventGroupClearBits(events, idle);
			codec_open = open_speaker();
			audio_ok.store(codec_open);
			if (codec_open)
				start_audio();
			applied_volume = volume.load();
			next = esp_timer_get_time();
			report_time = next;
			compute_time = 0;
			report_frames = 0;
			ESP_LOGI("fc", "Anemoia speaker %s: %d Hz, mono, volume %d",
					 codec_open ? "ready" : "unavailable", fc::sample_rate, applied_volume);
		}
		if (reset_pending.exchange(false)) {
			stop_audio();
			engine.reset();
			if (codec_open && audio_ok.load())
				start_audio();
		}
		// Keep CPU/APU timing independent of the 30 Hz display publication rate.
		const bool draw = (count++ & 1) == 0;
		auto keys = pad.load();
#ifdef AURORA_FC_SELF_TEST
		// Hardware-only diagnostic: press Start after the title has initialized.
		if (count >= 180 && count < 184)
			keys |= fc::start;
#endif
		const auto before = esp_timer_get_time();
		engine.frame(keys, draw);
		compute_time += esp_timer_get_time() - before;
		++report_frames;
		if (draw && xSemaphoreTake(frame_mutex, pdMS_TO_TICKS(2)) == pdTRUE) {
			engine.render(frame);
			fresh = true;
			xSemaphoreGive(frame_mutex);
		}
		if (codec_open) {
			const int target_volume = volume.load();
			if (target_volume != applied_volume) {
				audio_ok.store(esp_codec_dev_set_out_vol(speaker, target_volume) ==
							   ESP_CODEC_DEV_OK);
				applied_volume = target_volume;
			}
		}
		const auto now = esp_timer_get_time();
		if (now - report_time >= 5000000) {
			const char *core_name = "Anemoia", *sound = audio_ok.load() ? "OK" : "FAIL";
			ESP_LOGI("fc", "core=%s, frames=%u, fps=%.1f, compute=%lld us/frame, sound=%s",
					 core_name, report_frames,
					 double(report_frames) * 1000000 / (now - report_time),
					 static_cast<long long>(compute_time / report_frames), sound);
			report_time = now;
			report_frames = 0;
			compute_time = 0;
		}
		next += 1000000 / engine.refresh_rate();
		const auto remaining = next - esp_timer_get_time();
		if (remaining > 1000)
			vTaskDelay(pdMS_TO_TICKS(remaining / 1000));
		else {
			// Yield even on overload, without running a burst of late frames.
			vTaskDelay(1);
			if (remaining < -50000)
				next = esp_timer_get_time();
		}
	}
	stop_audio();
	if (codec_open)
		esp_codec_dev_close(speaker);
	xEventGroupSetBits(events, finished);
	vTaskSuspend(nullptr);
}
} // namespace

const char *load(size_t index)
{
	stop();
	const auto games = fc::cartridges();
	if (index >= games.size())
		return "Game not found";
	if (const auto *error = engine.open(games[index]))
		return error;
	frame = static_cast<uint16_t *>(heap_caps_calloc(fc::width * fc::height, sizeof(uint16_t),
													 MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
	events = xEventGroupCreate();
	frame_mutex = xSemaphoreCreateMutex();
	if (!frame || !events || !frame_mutex) {
		stop();
		return "Not enough memory";
	}
	fresh = false;
	pad.store(0);
	reset_pending.store(false);
	audio_running.store(false);
	if (xTaskCreatePinnedToCore(play_audio, "fc_audio", 4096, nullptr, 3, &audio_task, 0) !=
		pdPASS) {
		audio_task = nullptr;
		stop();
		return "Cannot start audio worker";
	}
	xEventGroupWaitBits(events, audio_idle, pdFALSE, pdTRUE, portMAX_DELAY);
	// Start paused so load can complete before the worker owns the engine.
	if (xTaskCreatePinnedToCore(emulate, "fc", 6144, nullptr, 4, &task, 1) != pdPASS) {
		task = nullptr;
		stop();
		return "Cannot start emulator";
	}
	xEventGroupWaitBits(events, idle, pdFALSE, pdTRUE, portMAX_DELAY);
	ESP_LOGI("fc", "Loaded embedded %s (%u bytes), Mapper 0", games[index].name,
			 static_cast<unsigned>(games[index].size));
	return nullptr;
}

void resume()
{
	if (events) {
		xEventGroupClearBits(events, idle);
		xEventGroupSetBits(events, running);
	}
}

void pause()
{
	pad.store(0);
	if (task) {
		xEventGroupClearBits(events, running);
		xEventGroupWaitBits(events, idle, pdFALSE, pdTRUE, portMAX_DELAY);
	}
}

void stop()
{
	if (task) {
		xEventGroupSetBits(events, terminate);
		xEventGroupWaitBits(events, finished, pdFALSE, pdTRUE, portMAX_DELAY);
		while (eTaskGetState(task) != eSuspended)
			vTaskDelay(1);
		vTaskDelete(task);
		task = nullptr;
	}
	if (audio_task) {
		audio_running.store(false);
		xEventGroupSetBits(events, terminate);
		xTaskNotifyGive(audio_task);
		xEventGroupWaitBits(events, audio_finished, pdFALSE, pdTRUE, portMAX_DELAY);
		while (eTaskGetState(audio_task) != eSuspended)
			vTaskDelay(1);
		vTaskDelete(audio_task);
		audio_task = nullptr;
	}
	engine.close();
	if (events)
		vEventGroupDelete(events);
	if (frame_mutex)
		vSemaphoreDelete(frame_mutex);
	events = nullptr;
	frame_mutex = nullptr;
	heap_caps_free(frame);
	frame = nullptr;
	fresh = false;
	pad.store(0);
}

void reset()
{
	reset_pending.store(true);
}
void set_pad(uint8_t value)
{
	pad.store(value);
}
void set_volume(int value)
{
	volume.store(std::clamp(value, 0, 80));
}
bool sound_ok()
{
	return audio_ok.load();
}

bool copy_frame(uint16_t *destination)
{
	if (!frame_mutex || xSemaphoreTake(frame_mutex, 0) != pdTRUE)
		return false;
	const bool updated = fresh;
	if (updated)
		std::memcpy(destination, frame, fc::width * fc::height * sizeof(uint16_t));
	fresh = false;
	xSemaphoreGive(frame_mutex);
	return updated;
}
} // namespace fc_runtime
