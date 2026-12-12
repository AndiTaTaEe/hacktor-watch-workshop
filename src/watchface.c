#include "watchface.h"

#include <zephyr/kernel.h>
#include <zephyr/sys/util.h>

#include "display.h"

/* Colours are 0xRRGGBB. */
#define COLOR_FG     lv_color_white()
#define COLOR_HOUR   lv_color_hex(0x6A89A7)

/* The dial: distances from the screen centre and sizes, in pixels. */
#define TICK_RADIUS    115
#define TICK_MINOR     3 /* diameter of a minute dot */
#define TICK_MAJOR     9 /* diameter of an hour dot */
#define NUMERAL_RADIUS 92

/*
 * length * sin(angle), or length * cos(angle), rounded to whole pixels.
 * LVGL's integer trigonometry returns its results multiplied by 32768, so the
 * product is shifted back down by 15 bits. Adding half first makes it round.
 */
static int32_t scaled(int32_t length, int32_t trig)
{
	return (length * trig + LV_TRIGO_SIN_MAX / 2) >> LV_TRIGO_SHIFT;
}

/*
 * Put the centre of obj at `radius` pixels from the screen centre.
 * `angle` is in degrees, clockwise, 0 = 12 o'clock.
 */
static void place_polar(lv_obj_t *obj, int32_t radius, int32_t angle)
{
	/*
	 * TODO 4.1: from polar to screen coordinates.
	 *
	 * Seen from the centre of the screen, the point is
	 *     dx = radius * sin(angle)   pixels to the right, and
	 *     radius * cos(angle)        pixels up.
	 * On a screen x grows to the right, but y grows DOWNWARDS, so
	 *     dy = -radius * cos(angle).
	 *
	 * There is no floating point here: lv_trigo_sin(angle) and
	 * lv_trigo_cos(angle) take whole degrees and return integers, and
	 * scaled(radius, ...) above turns them into pixels.
	 *
	 * Then place the object relative to the centre of its parent:
	 *     lv_obj_align(obj, LV_ALIGN_CENTER, dx, dy);
	 */
	int32_t dx = scaled(radius, lv_trigo_sin(angle));
	int32_t dy = -scaled(radius, lv_trigo_cos(angle));
	lv_obj_align(obj, LV_ALIGN_CENTER, dx, dy);

	ARG_UNUSED(radius);
	ARG_UNUSED(angle);
}

static lv_obj_t *create_dot(lv_obj_t *parent, int32_t diameter, lv_color_t color)
{
	lv_obj_t *dot = lv_obj_create(parent);

	/* A plain object without the default theme, shaped into a filled circle. */
	lv_obj_remove_style_all(dot);
	lv_obj_set_size(dot, diameter, diameter);
	lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_bg_color(dot, color, 0);
	lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, 0);

	return dot;
}

static lv_obj_t *create_label(lv_obj_t *parent, const lv_font_t *font, lv_color_t color,
			      const char *text)
{
	lv_obj_t *label = lv_label_create(parent);

	lv_obj_set_style_text_font(label, font, 0);
	lv_obj_set_style_text_color(label, color, 0);
	lv_label_set_text(label, text);

	return label;
}

static void create_dial(lv_obj_t *screen)
{
	static const char *const numerals[4] = {"12", "3", "6", "9"};

	/*
	 * TODO 4.2: draw the 60 minute marks around the edge.
	 *
	 * In a loop over the minutes 0..59:
	 *   - create a dot with create_dot(screen, diameter, COLOR_FG): use
	 *     TICK_MAJOR for every fifth one and TICK_MINOR for the rest;
	 *   - put it on the circle: place_polar(dot, TICK_RADIUS, angle).
	 * One minute is 6 degrees.
	 */

	for (int i = 0; i < 60; i++) {
		int diameter = (i % 5 == 0) ? TICK_MAJOR : TICK_MINOR;
		lv_obj_t *dot = create_dot(screen, diameter, COLOR_FG);
		if (diameter == TICK_MAJOR) { /* red for major ticks */
			lv_obj_set_style_bg_color(dot, COLOR_HOUR, 0);
		}
		place_polar(dot, TICK_RADIUS, i*6);
	}

	/* 12, 3, 6 and 9, a quarter turn apart. */
	for (int i = 0; i < 4; i++) {
		place_polar(create_label(screen, &lv_font_montserrat_24, COLOR_FG, numerals[i]),
			    NUMERAL_RADIUS, i * 90);
	}
}

void watchface_update(void)
{
}

void watchface_create(void)
{
	lv_obj_t *screen = lv_screen_active();

	lv_obj_remove_flag(screen, LV_OBJ_FLAG_SCROLLABLE);

	create_dial(screen);
	watchface_update();
}
