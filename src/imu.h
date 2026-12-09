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

#endif /* HACKTOR_IMU_H_ */
