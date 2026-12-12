/*
 * Notification popup: a text that covers the watch face for a few seconds.
 */

#ifndef HACKTOR_NOTIFY_H_
#define HACKTOR_NOTIFY_H_

#define NOTIFY_TEXT_MAX 64
#define NOTIFY_SHOW_MS  6000

/* Build the (hidden) popup. Needs LVGL: call after display_init(). */
void notify_init(void);

/*
 * Show text for NOTIFY_SHOW_MS, or until the screen is tapped. Characters
 * the fonts cannot draw are replaced by '?'. Runs on the UI thread, or under
 * lvgl_lock().
 */
void notify_show(const char *text);

#endif /* HACKTOR_NOTIFY_H_ */
