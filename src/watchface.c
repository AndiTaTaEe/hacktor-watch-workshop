#include "watchface.h"

#include <zephyr/kernel.h>
#include <zephyr/sys/util.h>
#include <zephyr/sys/printk.h>

#include "battery.h"
#include "clock.h"
#include "display.h"
#include "imu.h"
#include "net.h"
#include "haptic.h"

/* Colours are 0xRRGGBB. */
#define COLOR_FG     lv_color_white()
#define COLOR_INFO   lv_color_hex(0xC0C0C0) /* date, battery, steps */
#define COLOR_MARK   lv_color_hex(0xFF0000) /* hour and minute markers */
#define COLOR_SECOND lv_color_hex(0xC80000) /* second hand, its marker, the hub */
#define COLOR_CHARGE lv_color_hex(0x008CFF) /* battery level */
#define COLOR_DIM    lv_color_hex(0x404040) /* Wi-Fi icon while offline */
#define COLOR_HOUR   lv_color_hex(0x6A89A7) /* hour markers, 3, 6, 9, 12 */

/* The dial: distances from the screen centre and sizes, in pixels. */
#define TICK_RADIUS    115
#define TICK_MINOR     3 /* diameter of a minute dot */
#define TICK_MAJOR     9 /* diameter of an hour dot */
#define NUMERAL_RADIUS 92

/* A marker is a little wider than the dot it sits on, so that it covers it. */
#define MARKER_GROW 2

/* The hands: width, length from the centre to the tip, length of the short end. */
#define HOUR_HAND_WIDTH    7
#define HOUR_HAND_LENGTH   60
#define HOUR_HAND_TAIL     4
#define MINUTE_HAND_WIDTH  3
#define MINUTE_HAND_LENGTH 95
#define MINUTE_HAND_TAIL   4
#define SECOND_HAND_WIDTH  2
#define SECOND_HAND_LENGTH 100
#define SECOND_HAND_TAIL   18
#define HUB_DIAMETER       13
#define HUB_RING_DIAMETER  5

/* A hand is a small picture with a few transparent pixels around the shape. */
#define HAND_MARGIN 2
#define HAND_IMAGE_W(width)        ((width) + 2 * HAND_MARGIN)
#define HAND_IMAGE_H(length, tail) ((length) + (tail) + 2 * HAND_MARGIN)
#define HAND_BYTES(width, length, tail) \
	(HAND_IMAGE_W(width) * HAND_IMAGE_H(length, tail) * 4)

#define HANDS_PERIOD_MS 33   /* redraw the hands about 30 times per second */
#define INFO_PERIOD_MS  1000 /* everything else changes slowly */

#define BATTERY_BODY_W          16
#define BATTERY_BODY_H          12
#define BATTERY_TIP_W           3
#define BATTERY_TIP_H           6
#define BATTERY_LOW_PERCENT     20
#define BATTERY_EVERY_N_SECONDS 10

static const char *const weekday_names[7] = {
	"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"
};
static const char *const month_names[12] = {
	"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"
};

static lv_obj_t *hour_hand;
static lv_obj_t *minute_hand;
static lv_obj_t *second_hand;
static lv_image_dsc_t hour_image;
static lv_image_dsc_t minute_image;
static lv_image_dsc_t second_image;
static uint8_t hour_pixels[HAND_BYTES(HOUR_HAND_WIDTH, HOUR_HAND_LENGTH, HOUR_HAND_TAIL)];
static uint8_t minute_pixels[HAND_BYTES(MINUTE_HAND_WIDTH, MINUTE_HAND_LENGTH, MINUTE_HAND_TAIL)];
static uint8_t second_pixels[HAND_BYTES(SECOND_HAND_WIDTH, SECOND_HAND_LENGTH, SECOND_HAND_TAIL)];

static lv_obj_t *hour_marker;
static lv_obj_t *minute_marker;
static lv_obj_t *second_marker;
static lv_obj_t *digital_label;
static int hour_marker_tick = -1;
static int minute_marker_tick = -1;
static int second_marker_tick = -1;

static lv_obj_t *date_label;
static int shown_day = -1;

static lv_obj_t *battery_fill;
static lv_obj_t *battery_bolt;
static lv_obj_t *battery_label;
static lv_obj_t *battery_icon;
static int shown_percent = -1;
static int shown_charging = -1;
static uint32_t info_ticks;
static lv_point_precise_t bolt_points[] = {{7, 1}, {10, 1}, {7, 6}, {10, 6}, {7, 11}};

static lv_obj_t *step_label;
static int shown_steps = -1;

extern const lv_image_dsc_t step_icon;

static lv_obj_t *net_label;
static int shown_online = -1;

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
	const int32_t dx = scaled(radius, lv_trigo_sin(angle));
	const int32_t dy = -scaled(radius, lv_trigo_cos(angle));

	lv_obj_align(obj, LV_ALIGN_CENTER, dx, dy);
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

/* An invisible box that lays its children out in a row. */
static lv_obj_t *create_row(lv_obj_t *parent, int32_t gap)
{
	lv_obj_t *row = lv_obj_create(parent);

	lv_obj_remove_style_all(row);
	lv_obj_set_size(row, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
	lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(row, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER,
			      LV_FLEX_ALIGN_CENTER);
	lv_obj_set_style_pad_column(row, gap, 0);

	return row;
}

static void create_dial(lv_obj_t *screen)
{
	static const char *const numerals[4] = {"12", "3", "6", "9"};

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

static void create_readouts(lv_obj_t *screen)
{
	lv_obj_t *row;
	lv_obj_t *icon;
	lv_obj_t *part;

	date_label = create_label(screen, &lv_font_montserrat_14, COLOR_INFO, "");
	lv_obj_align(date_label, LV_ALIGN_CENTER, 0, -46);

	/* Battery, right of the centre: an icon made of rectangles, then the level. */
	row = create_row(screen, 5);
	lv_obj_align(row, LV_ALIGN_CENTER, 50, 1);

	battery_icon = lv_obj_create(row);
	lv_obj_remove_style_all(battery_icon);
	lv_obj_set_size(battery_icon, BATTERY_BODY_W + BATTERY_TIP_W, BATTERY_BODY_H);

	part = lv_obj_create(battery_icon); /* the outline */
	lv_obj_remove_style_all(part);
	lv_obj_set_size(part, BATTERY_BODY_W, BATTERY_BODY_H);
	lv_obj_set_style_border_width(part, 1, 0);
	lv_obj_set_style_border_color(part, COLOR_INFO, 0);

	part = lv_obj_create(battery_icon); /* the terminal */
	lv_obj_remove_style_all(part);
	lv_obj_set_size(part, BATTERY_TIP_W, BATTERY_TIP_H);
	lv_obj_set_style_bg_color(part, COLOR_INFO, 0);
	lv_obj_set_style_bg_opa(part, LV_OPA_COVER, 0);
	lv_obj_align(part, LV_ALIGN_RIGHT_MID, 0, 0);

	battery_fill = lv_obj_create(battery_icon); /* the level, inside the outline */
	lv_obj_remove_style_all(battery_fill);
	lv_obj_set_pos(battery_fill, 2, 2);
	lv_obj_set_size(battery_fill, 0, BATTERY_BODY_H - 4);
	lv_obj_set_style_bg_opa(battery_fill, LV_OPA_COVER, 0);

	battery_bolt = lv_line_create(battery_icon); /* shown while charging */
	lv_line_set_points(battery_bolt, bolt_points, ARRAY_SIZE(bolt_points));
	lv_obj_set_style_line_width(battery_bolt, 2, 0);
	lv_obj_set_style_line_color(battery_bolt, COLOR_FG, 0);
	lv_obj_add_flag(battery_bolt, LV_OBJ_FLAG_HIDDEN);

	battery_label = create_label(row, &lv_font_montserrat_14, COLOR_INFO, "--%");

	/* Steps, below the centre: a shoe, then the count. */
	row = create_row(screen, 4);
	lv_obj_align(row, LV_ALIGN_CENTER, 0, 65);
	lv_image_set_src(lv_image_create(row), &step_icon);
	step_label = create_label(row, &lv_font_montserrat_14, COLOR_INFO, "--");

	/* Network state, left of the centre, mirroring the battery. */
	net_label = create_label(screen, &lv_font_montserrat_20, COLOR_DIM, LV_SYMBOL_WIFI);
	lv_obj_align(net_label, LV_ALIGN_CENTER, -50, 1);
}

/*
 * Paint the shape of a hand into a picture: an upright bar with round ends,
 * in one colour, on a transparent background. Each pixel is tested in 4 x 4
 * places; pixels that the shape covers only partly become partly transparent.
 * This smooths the edges. All measures here are in eighths of a pixel.
 */
static void paint_hand(uint8_t *pixels, int32_t w, int32_t h, int32_t width, lv_color_t color)
{
	const int32_t radius = width * 4;
	const int32_t centre_x = w * 4;
	const int32_t top = HAND_MARGIN * 8 + radius;         /* centre of the upper round end */
	const int32_t bottom = (h - HAND_MARGIN) * 8 - radius; /* centre of the lower round end */

	for (int32_t y = 0; y < h; y++) {
		for (int32_t x = 0; x < w; x++) {
			uint8_t *pixel = &pixels[(y * w + x) * 4];
			int32_t covered = 0;

			for (int32_t sub = 0; sub < 16; sub++) {
				const int32_t px = x * 8 + 1 + 2 * (sub % 4);
				const int32_t py = y * 8 + 1 + 2 * (sub / 4);
				const int32_t dx = px - centre_x;
				const int32_t dy = (py < top) ? py - top
						 : (py > bottom) ? py - bottom : 0;

				if (dx * dx + dy * dy <= radius * radius) {
					covered++;
				}
			}

			/* LVGL's ARGB8888 format: blue, green, red, alpha. */
			pixel[0] = color.blue;
			pixel[1] = color.green;
			pixel[2] = color.red;
			pixel[3] = (uint8_t)(covered * 255 / 16);
		}
	}
}

/*
 * A hand is a picture of an upright bar. LVGL turns the picture around a
 * pivot point, which we put on the centre of the screen.
 */
static lv_obj_t *create_hand(lv_obj_t *screen, lv_image_dsc_t *image, uint8_t *pixels,
			     int32_t width, int32_t length, int32_t tail, lv_color_t color)
{
	const int32_t w = HAND_IMAGE_W(width);
	const int32_t h = HAND_IMAGE_H(length, tail);
	const int32_t pivot_x = w / 2;
	const int32_t pivot_y = HAND_MARGIN + length;
	lv_obj_t *hand;

	paint_hand(pixels, w, h, width, color);

	image->header.magic = LV_IMAGE_HEADER_MAGIC;
	image->header.cf = LV_COLOR_FORMAT_ARGB8888;
	image->header.w = w;
	image->header.h = h;
	image->header.stride = w * 4;
	image->data = pixels;
	image->data_size = w * h * 4;

	hand = lv_image_create(screen);
	lv_image_set_src(hand, image);
	lv_image_set_pivot(hand, pivot_x, pivot_y);
	lv_obj_set_pos(hand, SCREEN_CENTER - pivot_x, SCREEN_CENTER - pivot_y);

	return hand;
}

static void create_hands(lv_obj_t *screen)
{
	lv_obj_t *ring;

	/* Objects created later are drawn on top of earlier ones. */
	minute_marker = create_dot(screen, TICK_MINOR, COLOR_MARK);
	hour_marker = create_dot(screen, TICK_MAJOR, COLOR_MARK);
	second_marker = create_dot(screen, TICK_MINOR, COLOR_SECOND);

	hour_hand = create_hand(screen, &hour_image, hour_pixels, HOUR_HAND_WIDTH,
				HOUR_HAND_LENGTH, HOUR_HAND_TAIL, COLOR_FG);
	minute_hand = create_hand(screen, &minute_image, minute_pixels, MINUTE_HAND_WIDTH,
				  MINUTE_HAND_LENGTH, MINUTE_HAND_TAIL, COLOR_FG);
	second_hand = create_hand(screen, &second_image, second_pixels, SECOND_HAND_WIDTH,
				  SECOND_HAND_LENGTH, SECOND_HAND_TAIL, COLOR_SECOND);

	/* The hub covers the spot where the hands meet: a red disc with a black ring. */
	lv_obj_center(create_dot(screen, HUB_DIAMETER, COLOR_SECOND));
	ring = create_dot(screen, HUB_RING_DIAMETER, COLOR_SECOND);
	lv_obj_set_style_border_width(ring, 1, 0);
	lv_obj_set_style_border_color(ring, lv_color_black(), 0);
	lv_obj_center(ring);
}

/*
 * Move a marker to tick number `tick` (0..59), unless it is already there.
 * A marker takes the size of the dot it lands on, plus a bit, to cover it.
 */
static void set_marker(lv_obj_t *marker, int *shown_tick, int tick)
{
	const int32_t diameter = ((tick % 5) == 0 ? TICK_MAJOR : TICK_MINOR) + MARKER_GROW;

	if (*shown_tick == tick) {
		return;
	}
	*shown_tick = tick;

	lv_obj_set_size(marker, diameter, diameter);
	place_polar(marker, TICK_RADIUS, tick * 6);
}

static const uint8_t hour_buzz[] = {
	HAPTIC_BUZZ, HAPTIC_PAUSE(200), HAPTIC_BUZZ, HAPTIC_PAUSE(200), HAPTIC_BUZZ,
};

static void update_hands(void)
{
	/* Milliseconds since midnight, 0..86399999. */
	const uint32_t ms = clock_ms_of_day();
	static uint32_t last_hour = UINT32_MAX;
	const uint32_t current_hour = ms / 3600000U;

	if (last_hour != UINT32_MAX && current_hour != last_hour) {
		/* The hour has changed: buzz three times. */
		int ret = haptic_play_sequence(hour_buzz, ARRAY_SIZE(hour_buzz));
		if (ret < 0) {
			printk("haptic_play_sequence() failed: %d\n", ret);
		}
	}
	last_hour = current_hour;

	/*
	 * Angles in tenths of a degree: a full turn is 3600. The second hand
	 * takes 60 s for it, the minute hand 1 h, the hour hand 12 h.
	 */
	const int32_t second_angle = ((ms % 60000U) /1000U) * 60U;
	const int32_t minute_angle = (ms % 3600000U) / 1000U;
	const int32_t hour_angle = (ms % 43200000U) / 12000U;

	static uint32_t last_minute = UINT32_MAX;
	const uint32_t total_minutes = ms / 60000U;

	if (total_minutes != last_minute) {
		last_minute = total_minutes;
		uint32_t hours = (total_minutes / 60U) % 24U;
		uint32_t minutes = total_minutes % 60U;

		lv_label_set_text_fmt(digital_label, "%02u:%02u", hours, minutes);
	}

	/* LVGL only redraws a hand if its angle really changed. */
	lv_image_set_rotation(hour_hand, hour_angle);
	lv_image_set_rotation(minute_hand, minute_angle);
	lv_image_set_rotation(second_hand, second_angle);

	/* The markers jump from dot to dot: one dot every 6 degrees. */
	set_marker(minute_marker, &minute_marker_tick, minute_angle / 60);
	set_marker(hour_marker, &hour_marker_tick, (hour_angle / 300) * 5);
	set_marker(second_marker, &second_marker_tick, second_angle / 60);
}

static void update_date(void)
{
	struct clock_time now;

	clock_get(&now);
	if (now.day == shown_day) {
		return;
	}
	shown_day = now.day;

	lv_label_set_text_fmt(date_label, "%s %02d %s", weekday_names[now.wday], now.day,
			      month_names[now.month - 1]);
}

static void update_battery(void)
{
	uint8_t percent;

	if (battery_read_percent(&percent) < 0) {
		shown_percent = -1;
		lv_label_set_text(battery_label, "--%");
		lv_obj_set_width(battery_fill, 0);
		return;
	}
	if (percent == shown_percent) {
		return;
	}
	shown_percent = percent;

	lv_label_set_text_fmt(battery_label, "%u%%", percent);
	lv_obj_set_width(battery_fill, (BATTERY_BODY_W - 4) * percent / 100);
	lv_obj_set_style_bg_color(battery_fill,
				  percent > BATTERY_LOW_PERCENT ? COLOR_CHARGE : COLOR_MARK, 0);
}

static void update_charging(void)
{
	const int charging = battery_is_charging() ? 1 : 0;

	if (charging == shown_charging) {
		return;
	}
	shown_charging = charging;

	if (charging) {
		lv_obj_remove_flag(battery_bolt, LV_OBJ_FLAG_HIDDEN);
	} else {
		lv_obj_add_flag(battery_bolt, LV_OBJ_FLAG_HIDDEN);
	}
}

static void update_steps(void)
{
	uint16_t steps;
	uint32_t distance_meters;
	if (imu_read_steps(&steps) < 0) {
		shown_steps = -1;
		lv_label_set_text(step_label, "--");
		return;
	}
	if (steps == shown_steps) {
		return;
	}
	shown_steps = steps;
	// convert steps to distance in meters, assuming an average step length of 0.7 meters
	distance_meters = (steps * 7U) / 10U;

	/* 1957 is shown as "1,957". */ 
	if (steps >= 1000) {
		lv_label_set_text_fmt(step_label, "%u,%03u (%u m)", steps / 1000, steps % 1000, distance_meters);
	} else {
		lv_label_set_text_fmt(step_label, "%u (%u m)", steps, distance_meters);
	}

	
	
}

static void update_net(void)
{
	const int online = net_is_connected() ? 1 : 0;

	if (online == shown_online) {
		return;
	}

	shown_online = online;
	lv_obj_set_style_text_color(net_label, online ? COLOR_INFO : COLOR_DIM, 0);
}

/* LVGL timers run on the UI thread, so they may call LVGL freely. */
static void hands_timer_cb(lv_timer_t *timer)
{
	ARG_UNUSED(timer);

	update_hands();
}

static void info_timer_cb(lv_timer_t *timer)
{
	ARG_UNUSED(timer);

	update_date();
	update_steps();
	update_charging();
	update_net();

	/* The battery level changes slowly: asking every 10 s is plenty. */
	if ((info_ticks++ % BATTERY_EVERY_N_SECONDS) == 0) {
		update_battery();
	}

	/* blink the battery icon when it's below 10% and not charging */
	if (shown_percent >=0 && shown_percent < 10 && !shown_charging) {
		if (info_ticks % 2) {
			lv_obj_add_flag(battery_icon, LV_OBJ_FLAG_HIDDEN);
		} else {
			lv_obj_remove_flag(battery_icon, LV_OBJ_FLAG_HIDDEN);
		}
	} else {
		lv_obj_remove_flag(battery_icon, LV_OBJ_FLAG_HIDDEN);
	}
	info_ticks++;
}

void watchface_update(void)
{
	update_hands();
	update_date();
	update_steps();
	update_charging();
	update_net();
	update_battery();
}

void watchface_create(void)
{
	lv_obj_t *screen = lv_screen_active();

	lv_obj_remove_flag(screen, LV_OBJ_FLAG_SCROLLABLE);

	create_dial(screen);
	create_readouts(screen);
	create_hands(screen);
	digital_label = create_label(screen, &lv_font_montserrat_16, COLOR_INFO, "00:00");
	lv_obj_align(digital_label, LV_ALIGN_CENTER, 0, 46);

	watchface_update();

	lv_timer_create(hands_timer_cb, HANDS_PERIOD_MS, NULL);
	lv_timer_create(info_timer_cb, INFO_PERIOD_MS, NULL);
}
