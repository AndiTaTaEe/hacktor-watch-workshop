/*
 * Hacktor Watch workshop firmware.
 *
 * main() brings the hardware up one module at a time and wires the modules
 * together.
 */

#include <stdlib.h>
#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/shell/shell.h>
#include <zephyr/sys/printk.h>

#include "battery.h"
#include "clock.h"
#include "display.h"
#include "haptic.h"
#include "imu.h"
#include "net.h"
#include "notify.h"
#include "power.h"
#include "watchface.h"
#include "haptic.h"

#define STATUS_PERIOD_S 10

static char status_topic[NET_TOPIC_MAX];
static char notify_topic[NET_TOPIC_MAX];

/* hacktor/time: "<unix_epoch_s> <utc_offset_min>", sent by the laptop every few seconds. */
static void on_time(const char *topic, const char *payload)
{
	ARG_UNUSED(topic);

	/*
	 * TODO 10.2: set the clock from the network.
	 *
	 * The payload is text: two numbers separated by a space, for example
	 * "1796817550 120" (seconds since 1970 in UTC, and the local offset
	 * from UTC in minutes). Parse them with strtoll() and strtol(), or
	 * with sscanf(), and pass them to clock_set().
	 */
	
	char *end_epoch = NULL;
	char *end_offset = NULL;
	const int64_t epoch = strtoll(payload, &end_epoch, 10);
	if (end_epoch == payload || *end_epoch != ' ') {
		return;
	}
	const long offset = strtol(end_epoch + 1, &end_offset, 10);
	if (end_offset == end_epoch + 1) {
		return;
	}
	clock_set(epoch, (int32_t)offset);
}

/* hacktor/notify/all and hacktor/notify/<id>: a line of text. */
static void on_notify(const char *topic, const char *payload)
{
	ARG_UNUSED(topic);

	/*
	 * TODO 10.3: a notification arrived.
	 *
	 * Show the text with notify_show(), vibrate with haptic_play(), and
	 * keep the display on while the popup is visible:
	 * power_stay_awake(NOTIFY_SHOW_MS + 1000).
	 */
	notify_show(payload);
	haptic_play(HAPTIC_CLICK);
	power_stay_awake(NOTIFY_SHOW_MS + 1000);
}

/* hacktor/status/<id>: "<step> <battery_pct> <steps>", so the laptop sees who is alive. */
static void status_work_fn(struct k_work *work)
{
	struct k_work_delayable *dwork = k_work_delayable_from_work(work);
	char payload[32];
	uint8_t percent = 0;
	uint16_t steps = 0;

	if (net_is_connected()) {
		(void)battery_read_percent(&percent);
		(void)imu_read_steps(&steps);
		snprintk(payload, sizeof(payload), "%d %u %u", CONFIG_HACKTOR_STEP, percent, steps);
		(void)net_publish_retained(status_topic, payload);
	}

	(void)k_work_reschedule(dwork, K_SECONDS(STATUS_PERIOD_S));
}
static K_WORK_DELAYABLE_DEFINE(status_work, status_work_fn);

static void network_setup(void)
{
	snprintk(status_topic, sizeof(status_topic), "hacktor/status/%s", net_watch_id());
	snprintk(notify_topic, sizeof(notify_topic), "hacktor/notify/%s", net_watch_id());

	/*
	 * TODO 10.4: tell the net module which messages you want.
	 *
	 * net_subscribe(topic, handler): on_time for "hacktor/time", and
	 * on_notify for both "hacktor/notify/all" and notify_topic (the
	 * topic of this watch alone).
	 */
	net_subscribe("hacktor/time", on_time);
	net_subscribe("hacktor/notify/all", on_notify);
	net_subscribe(notify_topic, on_notify);

	/* If the watch drops off the network, the broker publishes this for us. */
	(void)net_set_last_will(status_topic, "offline");

	if (net_start() == 0) {
		(void)k_work_schedule(&status_work, K_SECONDS(STATUS_PERIOD_S));
	}
}

int main(void)
{
	printk("\nHacktor Watch, step %d. Owner: %s, id: %s\n", CONFIG_HACKTOR_STEP,
	       CONFIG_HACKTOR_OWNER, net_watch_id());

	/* The display comes first: it switches on the rail the other chips need. */
	if (display_init() < 0) {
		printk("No display. The shell still works: try 'device list'.\n");
		return 0;
	}

	/* The watch is usable without these, so a failure is only reported. */
	(void)battery_init();
	(void)imu_init();
	(void)haptic_init();
	clock_init();
	haptic_init();

	/* Still single-threaded here: LVGL can be used without locking. */
	watchface_create();
	notify_init();
	display_start();

	/* TODO 10.5: call network_setup() here. */
	network_setup();

	/* A short click says "I have booted". */
	(void)haptic_play(HAPTIC_CLICK);

	/* The main thread becomes the power manager. This call never returns. */
	power_run();

	return 0;
}

/* ---------------------------------------------------------------- shell */

static int cmd_hello(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(argc);
	ARG_UNUSED(argv);

	shell_print(sh, "Hello from %s's watch!", CONFIG_HACKTOR_OWNER);
	return 0;
}
SHELL_CMD_REGISTER(hello, NULL, "Say hello", cmd_hello);

static int cmd_app(const struct shell *sh, size_t argc, char **argv)
{
	struct clock_time now;
	uint8_t percent = 0;
	const int battery_ret = battery_read_percent(&percent);
	uint32_t voltage = 0;
	const int voltage_ret = battery_read_voltage(&voltage);
	uint16_t steps = 0;
	const int steps_ret = imu_read_steps(&steps);

	ARG_UNUSED(argc);
	ARG_UNUSED(argv);

	shell_print(sh, "owner:   %s (id %s, step %d)", CONFIG_HACKTOR_OWNER, net_watch_id(),
		    CONFIG_HACKTOR_STEP);
	clock_get(&now);
	shell_print(sh, "clock:   %04d-%02d-%02d %02d:%02d:%02d (%s)", now.year, now.month,
		    now.day, now.hour, now.minute, now.second,
		    clock_is_synced() ? "from the network" : "from the build time");
	shell_print(sh, "display: %s", display_is_on() ? "on" : "off");
	if (battery_ret == 0) {
		shell_print(sh, "battery: %u%%%s", percent,
			    battery_is_charging() ? ", charging" : "");
	} else {
		shell_print(sh, "battery: not available (%d)", battery_ret);
	}
	if (steps_ret == 0) {
		shell_print(sh, "steps:   %u", steps);
	} else {
		shell_print(sh, "steps:   not available (%d)", steps_ret);
	}
	shell_print(sh, "mqtt:    %s", net_is_connected() ? "connected" : "not connected");

	return 0;
}
SHELL_CMD_REGISTER(app, NULL, "Show the state of the watch", cmd_app);

/* "notify Hello there" shows the popup without needing a broker. */
static int cmd_notify(const struct shell *sh, size_t argc, char **argv)
{
	char text[NOTIFY_TEXT_MAX + 1] = "";

	ARG_UNUSED(sh);

	for (size_t i = 1; i < argc; i++) {
		if (i > 1) {
			strncat(text, " ", sizeof(text) - strlen(text) - 1);
		}
		strncat(text, argv[i], sizeof(text) - strlen(text) - 1);
	}

	/* The shell runs on its own thread, so it has to take the LVGL lock. */
	lvgl_lock();
	on_notify(NULL, text);
	lvgl_unlock();

	return 0;
}
SHELL_CMD_ARG_REGISTER(notify, NULL, "Show a notification: notify <text>", cmd_notify, 2,
		       SHELL_OPT_ARG_CHECK_SKIP);
