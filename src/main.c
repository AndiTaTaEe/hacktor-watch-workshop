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

static void create_hello_screen(void)
{
	lv_obj_t *screen = lv_screen_active();

	/*
	 * TODO 2.3: greet yourself on the screen.
	 *
	 * Create a label on `screen` (lv_label_create), set its text to
	 * "Hello, <your name>!" (lv_label_set_text_fmt, CONFIG_HACKTOR_OWNER),
	 * make the text white (lv_obj_set_style_text_color) and put it in
	 * the middle (lv_obj_center).
	 */
	ARG_UNUSED(screen);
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
