#include "ui.hpp"
#include "safe_area.hpp"
#include "power.hpp"
#include "widgets.hpp"
#include <cstdio>
#include <optional>

namespace ui {
namespace {
constexpr unsigned mint = 0x57e5bb;
constexpr unsigned blue = 0x93aaff;

constexpr unsigned muted = 0xaabbd0;

class QuotaDial {
	Gauge gauge;
	Label period{"", lv_font_montserrat_18, 111};
	Label value{"--", lv_font_montserrat_40, 147};
	Label remaining{"", lv_font_montserrat_20, 205};
	Label reset{"", lv_font_montserrat_18, 311, muted};
	unsigned accent;
	const char *fallback;

public:
	QuotaDial(int x, unsigned rgb, const char *name)
		: gauge(x), accent(rgb), fallback(name)
	{
		period.align(LV_ALIGN_TOP_MID, x, 111);
		value.align(LV_ALIGN_TOP_MID, x, 147);
		remaining.align(LV_ALIGN_TOP_MID, x, 205);
		Label("RESET", lv_font_montserrat_14, 283, muted)
			.align(LV_ALIGN_TOP_MID, x, 283);
		reset.align(LV_ALIGN_TOP_MID, x, 311);
	}

	void show(const Window &w)
	{
		if (w.minutes == 10080)
			period.text("WEEKLY");
		else if (!w.minutes)
			period.text(fallback);
		else if (w.minutes % 60)
			period.format("%d MIN", w.minutes);
		else
			period.format("%d HOURS", w.minutes / 60);
		const auto rgb = w.pct >= 90 ? 0xff765eu : accent;
		period.color(rgb);
		if (w.pct < 0)
			value.text("--");
		else
			value.format("%d%%", w.pct);
		gauge.set(w.pct, rgb);
		reset.text(w.reset);
	}

	void tick(const Window &w, time_t now)
	{
		char text[24];
		w.countdown(text, now);
		remaining.color(accent).text(text);
	}
};

struct Dashboard {
	QuotaDial primary{-Gauge::offset(), mint, "PRIMARY"};
	QuotaDial secondary{Gauge::offset(), blue, "SECONDARY"};
	Label clock{"", lv_font_montserrat_40, 0};
	Label battery{"", lv_font_montserrat_20, 376};
	std::optional<power::Battery> last_battery;
	Label synced{"", lv_font_montserrat_16, 0, muted};
	Quota windows{};
	time_t last_minute = -1;
	lv_timer_t *timer;

	Dashboard()
	{
		synced.align(LV_ALIGN_BOTTOM_MID, 0, 0);
		timer = lv_timer_create([](lv_timer_t *t) {
			static_cast<Dashboard *>(lv_timer_get_user_data(t))->tick();
		}, 1000, this);
	}

	~Dashboard()
	{
		if (timer)
			lv_timer_delete(timer);
	}

	void tick()
	{
		refresh_battery();
		auto now = time(nullptr);
		if (now / 60 == last_minute)
			return;
		last_minute = now / 60;
		tm local{};
		localtime_r(&now, &local);
		char text[8];
		strftime(text, sizeof text, "%H:%M", &local);
		clock.text(text);
		primary.tick(windows[0], now);
		secondary.tick(windows[1], now);
	}

	void show(const Quota &quota)
	{
		windows = quota;
		primary.show(quota[0]);
		secondary.show(quota[1]);
		last_minute = -1;
		tick();
		const auto now = time(nullptr);
		tm local{};
		localtime_r(&now, &local);
		char text[8];
		strftime(text, sizeof text, "%H:%M", &local);
		synced.format("SYNC  %s", text);
	}

	void refresh_battery()
	{
		const auto state = power::battery();
		if (last_battery == state)
			return;
		last_battery = state;
		battery.color(state.charging ? mint : state.percent >= 0 && state.percent <= 15 ? 0xff765e : 0xe4ebfa);
		if (state.percent >= 0)
			battery.format("%s   %d%%", state.charging ? "CHARGING" : state.usb ? "USB" : "BAT", state.percent);
		else
			battery.text(state.usb ? "USB POWER" : "BAT  --");
	}
};

std::optional<Dashboard> dashboard;
lv_obj_t *quota_screen = nullptr;
lv_obj_t *quota_content = nullptr;
bool foreground = false;

void clear()
{
	dashboard.reset();
	lv_obj_clean(content());
	lv_obj_set_style_bg_color(content(), lv_color_black(), 0);
}
} // namespace

lv_obj_t *screen()
{
	if (!quota_screen) {
		quota_screen = lv_obj_create(nullptr);
		lv_obj_set_style_bg_color(quota_screen, lv_color_black(), 0);
		lv_obj_set_scrollable(quota_screen, false);
		quota_content = safe_area::create(quota_screen);
	}
	return quota_screen;
}

lv_obj_t *content()
{
	screen();
	return quota_content;
}

void activate(bool active)
{
	foreground = active;
	if (active)
		lv_screen_load(screen());
	if (dashboard) {
		if (active) {
			lv_timer_resume(dashboard->timer);
			dashboard->last_minute = -1;
		} else {
			lv_timer_pause(dashboard->timer);
		}
	}
}

void destroy()
{
	dashboard.reset();
	if (quota_screen)
		lv_obj_delete(quota_screen);
	quota_screen = quota_content = nullptr;
	foreground = false;
}

void update(const Quota &quota)
{
	DisplayLock lock;
	if (!dashboard) {
		clear();
		dashboard.emplace();
		if (!foreground)
			lv_timer_pause(dashboard->timer);
	}
	dashboard->show(quota);
}

void message(const char *title, const char *detail)
{
	DisplayLock lock;
	clear();
	Label(title, lv_font_montserrat_26, 135, mint);
	Label(detail, lv_font_montserrat_20, 205).center(400);
}

void wifi_setup(const char *ssid, const char *password)
{
	// Fixed SSID and hexadecimal password contain no Wi-Fi QR escape characters.
	char payload[96];
	int n = snprintf(payload, sizeof payload, "WIFI:T:WPA;S:%s;P:%s;;", ssid, password);
	DisplayLock lock;
	clear();
	Label(ssid, lv_font_montserrat_24, 33, 0x57e5bb);
	lv_obj_t *qr = lv_qrcode_create(content());
	// 45 bytes at ECC M fit version 4. Leave four white modules per side.
	lv_qrcode_set_size(qr, 198);
	lv_qrcode_set_quiet_zone(qr, false);
	lv_obj_set_style_outline_color(qr, lv_color_white(), 0);
	lv_obj_set_style_outline_width(qr, 24, 0);
	lv_obj_set_style_outline_pad(qr, 0, 0);
	lv_qrcode_set_dark_color(qr, lv_color_black());
	lv_qrcode_set_light_color(qr, lv_color_white());
	if (n > 0 && n < (int)sizeof payload && lv_qrcode_update(qr, payload, n) == LV_RESULT_OK) {
		lv_obj_align(qr, LV_ALIGN_TOP_MID, 0, 118);
		Label("Scan to join Wi-Fi", lv_font_montserrat_18, 64, 0xffffff);
	} else {
		lv_obj_delete(qr);
		Label("Join Wi-Fi manually", lv_font_montserrat_20, 200, 0xffffff);
	}
	Label(password, lv_font_montserrat_20, 355, 0xffffff);
	Label("http://192.168.4.1", lv_font_montserrat_18, 395, 0x93aaff);
}
} // namespace ui
