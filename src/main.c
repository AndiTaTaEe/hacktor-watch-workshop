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
#include "imu.h"
#include "power.h"
#include "watchface.h"
#include "haptic.h"

int main(void)
{
	printk("\nHacktor Watch, step %d. Owner: %s\n", CONFIG_HACKTOR_STEP, CONFIG_HACKTOR_OWNER);

	/* The display comes first: it switches on the rail the other chips need. */
	if (display_init() < 0) {
		printk("No display. The shell still works: try 'device list'.\n");
		return 0;
	}

	/* The watch is usable without these, so a failure is only reported. */
	(void)battery_init();
	(void)imu_init();
	/* TODO 9.5: include "haptic.h" at the top of this file and call haptic_init() here. */
	clock_init();
	haptic_init();

	/* Still single-threaded here: LVGL can be used without locking. */
	watchface_create();
	display_start();

	/* TODO 9.6: play HAPTIC_CLICK here, so the watch says "I have booted". */
	haptic_play(HAPTIC_CLICK);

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

	shell_print(sh, "owner:   %s (step %d)", CONFIG_HACKTOR_OWNER, CONFIG_HACKTOR_STEP);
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
	if (voltage_ret == 0) {
		shell_print(sh, "voltage: %u.%03u V", voltage / 1000000, (voltage / 1000) % 1000);
	} else {
		shell_print(sh, "voltage: not available (%d)", voltage_ret);
	}

	return 0;
}
SHELL_CMD_REGISTER(app, NULL, "Show the state of the watch", cmd_app);

// shell comand to reset the step count in the IMU
static int cmd_reset_steps(const struct shell *sh, size_t argc, char **argv){
	ARG_UNUSED(argc);
	ARG_UNUSED(argv);
	if (imu_reset_steps() < 0) {
		shell_print(sh, "Failed to reset step count");
		return -1;
	}
	shell_print(sh, "Step count reset to 0");
	return 0;
}
SHELL_CMD_REGISTER(reset_steps, NULL, "Reset the step count in the IMU", cmd_reset_steps);

//Bonus. Tune the wrist detection: imu_set_wake_threshold() takes 1 (the slightest movement) to 63. Add a shell command for it, so that you can try values without reflashing.
static int cmd_set_wake_threshold(const struct shell *sh, size_t argc, char **argv){
	if (argc != 2) {
		shell_print(sh, "Usage: set_wake_threshold <value>");
		return -1;
	}
	const int threshold = atoi(argv[1]);
	if (threshold < 1 || threshold > 63) {
		shell_print(sh, "Threshold must be between 1 and 63");
		return -1;
	}
	if (imu_set_wake_threshold(threshold) < 0) {
		shell_print(sh, "Failed to set wake threshold");
		return -1;
	}
	shell_print(sh, "Wake threshold set to %d", threshold);
	return 0;
}
SHELL_CMD_REGISTER(set_wake_threshold, NULL, "Set the IMU wake threshold (1-63)", cmd_set_wake_threshold);