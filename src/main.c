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

#include "display.h"

#define DOT_SIZE 24

static lv_obj_t *dot;

/* LVGL calls this while a finger is on the screen, and when it leaves. */
static void touch_cb(lv_event_t *event)
{
	/*
	 * TODO 3.1: make the dot follow the finger.
	 *
	 * - lv_event_get_code(event) tells you what happened. On
	 *   LV_EVENT_RELEASED, hide the dot (lv_obj_add_flag with
	 *   LV_OBJ_FLAG_HIDDEN) and return.
	 * - Otherwise ask where the finger is:
	 *       lv_point_t point;
	 *       lv_indev_get_point(lv_indev_active(), &point);
	 *   move the dot so that its centre is there (lv_obj_set_pos) and show
	 *   it again (lv_obj_remove_flag).
	 */
	ARG_UNUSED(event);
}

static void create_hello_screen(void)
{
	lv_obj_t *screen = lv_screen_active();
	lv_obj_t *label = lv_label_create(screen);

	lv_label_set_text_fmt(label, "Hello,\n%s!", CONFIG_HACKTOR_OWNER);
	lv_obj_set_style_text_font(label, &lv_font_montserrat_20, 0);
	lv_obj_set_style_text_color(label, lv_color_white(), 0);
	lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_center(label);

	/* An orange dot, hidden until the screen is touched. */
	dot = lv_obj_create(screen);
	lv_obj_remove_style_all(dot);
	lv_obj_set_size(dot, DOT_SIZE, DOT_SIZE);
	lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_bg_color(dot, lv_palette_main(LV_PALETTE_ORANGE), 0);
	lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, 0);
	lv_obj_remove_flag(dot, LV_OBJ_FLAG_CLICKABLE);
	lv_obj_add_flag(dot, LV_OBJ_FLAG_HIDDEN);

	/*
	 * TODO 3.2: ask LVGL to call touch_cb when `screen` is touched:
	 * lv_obj_add_event_cb(), once for each of LV_EVENT_PRESSED,
	 * LV_EVENT_PRESSING and LV_EVENT_RELEASED.
	 */
}

int main(void)
{
	printk("\nHacktor Watch, step %d. Owner: %s\n", CONFIG_HACKTOR_STEP, CONFIG_HACKTOR_OWNER);

	/* The display comes first: it switches on the rail the other chips need. */
	if (display_init() < 0) {
		printk("No display. The shell still works: try 'device list'.\n");
		return 0;
	}

	/* Still single-threaded here: LVGL can be used without locking. */
	create_hello_screen();
	display_start();

	/* Show the first frame. main() ends here; the UI thread keeps running. */
	(void)display_wake();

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

	ARG_UNUSED(argc);
	ARG_UNUSED(argv);

	shell_print(sh, "owner:   %s (step %d)", CONFIG_HACKTOR_OWNER, CONFIG_HACKTOR_STEP);
	shell_print(sh, "display: %s", display_is_on() ? "on" : "off");

	return 0;
}
SHELL_CMD_REGISTER(app, NULL, "Show the state of the watch", cmd_app);
