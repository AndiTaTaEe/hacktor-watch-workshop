#include "power.h"

#include <zephyr/input/input.h>
#include <zephyr/kernel.h>
#include <zephyr/spinlock.h>
#include <zephyr/sys/atomic.h>
#include <zephyr/sys/util.h>

#include "display.h"
#include "imu.h"
#include "watchface.h"

#define DISPLAY_TIMEOUT_MS 10000

/*
 * Input events arrive on Zephyr's input thread, the power loop runs on the
 * main thread. They meet here: the callback sets a flag and gives the
 * semaphore, the loop sleeps on the semaphore and then looks at the flags.
 */
static K_SEM_DEFINE(wake_sem, 0, 1);
static atomic_t wake_pending;     /* button, touch or power_wake() */
static atomic_t imu_irq_pending;  /* the IMU interrupt line fired */

static struct k_spinlock deadline_lock;
static int64_t awake_until_ms;

static void input_cb(struct input_event *evt, void *user_data)
{
	ARG_UNUSED(user_data);

	/* Only presses, not releases. */
	if (evt->type != INPUT_EV_KEY || evt->value == 0) {
		return;
	}

	/*
	 * TODO 8.1: decide whether this event should wake the display.
	 *
	 * evt->code says which "key" it was:
	 *   INPUT_KEY_0       the BOOT button
	 *   INPUT_BTN_TOUCH   a finger on the screen
	 *   INPUT_KEY_WAKEUP  the IMU interrupt lines (see app.overlay)
	 * For the first two, set the flag wake_pending: atomic_set(&flag, 1).
	 * For the IMU, set imu_irq_pending instead. For any other code, return.
	 * Then wake the power loop: k_sem_give(&wake_sem).
	 */
	if (evt->code == INPUT_KEY_0 || evt->code == INPUT_BTN_TOUCH) {
		atomic_set(&wake_pending, 1);
	}
	else if (evt->code == INPUT_KEY_WAKEUP) {
		atomic_set(&imu_irq_pending, 1);
	}
	else {
		return;
	}
	k_sem_give(&wake_sem);
}
INPUT_CALLBACK_DEFINE(NULL, input_cb, NULL);

static void stay_awake_for(uint32_t ms)
{
	k_spinlock_key_t key = k_spin_lock(&deadline_lock);

	awake_until_ms = MAX(awake_until_ms, k_uptime_get() + ms);
	k_spin_unlock(&deadline_lock, key);
}

static int64_t awake_ms_left(void)
{
	k_spinlock_key_t key = k_spin_lock(&deadline_lock);
	const int64_t left = awake_until_ms - k_uptime_get();

	k_spin_unlock(&deadline_lock, key);
	return left;
}

void power_wake(void)
{
	atomic_set(&wake_pending, 1);
	k_sem_give(&wake_sem);
}

void power_stay_awake(uint32_t ms)
{
	stay_awake_for(ms);
	power_wake();
}

/* Collect what happened since the last look. True if the display should be on. */
static bool wake_requested(void)
{
	bool wake = atomic_clear(&wake_pending) != 0;

	/* imu_wake_event() talks I2C, so it runs here and not in the callback. */
	if (atomic_clear(&imu_irq_pending) != 0 && imu_wake_event()) {
		wake = true;
	}

	return wake;
}

void power_run(void)
{
	power_wake();

	while (1) {
		if (!display_is_on()) {
			/* Dark: nothing to do until something gives the semaphore. */
			(void)k_sem_take(&wake_sem, K_FOREVER);
			if (!wake_requested()) {
				continue;
			}

			/* Bring the face up to date before it becomes visible. */
			lvgl_lock();
			watchface_update();
			lvgl_unlock();

			if (display_wake() < 0) {
				k_msleep(100);
				continue;
			}
			stay_awake_for(DISPLAY_TIMEOUT_MS);
			continue;
		}

		const int64_t left_ms = awake_ms_left();

		/*
		 * TODO 8.2: the display is on, and left_ms says for how long.
		 *
		 * - If left_ms is zero or less, time is up: display_sleep().
		 * - Otherwise wait on the semaphore for at most that long:
		 *       k_sem_take(&wake_sem, K_MSEC(left_ms))
		 *   It returns 0 if something gave the semaphore, and an error
		 *   if the time ran out. If it returned 0 and wake_requested()
		 *   is true, restart the timeout: stay_awake_for(DISPLAY_TIMEOUT_MS).
		 *
		 * Until you write this, the display simply stays on.
		 */
		if (left_ms <= 0) {
			display_sleep();
		} else if (k_sem_take(&wake_sem, K_MSEC(left_ms)) == 0 && wake_requested()) {
			stay_awake_for(DISPLAY_TIMEOUT_MS);
		}
	}
}
