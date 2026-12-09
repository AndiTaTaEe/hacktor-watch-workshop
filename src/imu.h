/*
 * IMU: LSM6DSL accelerometer. The chip computes two things by itself:
 * the step count and a "the wrist moved" wake-up interrupt.
 */

#ifndef HACKTOR_IMU_H_
#define HACKTOR_IMU_H_

#include <stdbool.h>
#include <stdint.h>

/* Find the chip and switch its features on. */
int imu_init(void);

/* Steps counted by the chip since imu_init() or the last imu_reset_steps(). */
int imu_read_steps(uint16_t *steps);
int imu_reset_steps(void);

/*
 * Call after the IMU interrupt line fired. Reads the wake-up source register
 * and returns true if this counts as a new wrist movement (not a repeat within
 * the cooldown time).
 */
bool imu_wake_event(void);

/* Change how hard the wrist has to move: 1 (very sensitive) .. 63. */
int imu_set_wake_threshold(uint8_t threshold);

#endif /* HACKTOR_IMU_H_ */
