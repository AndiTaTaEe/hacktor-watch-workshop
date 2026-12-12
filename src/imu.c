#include "imu.h"

#include <zephyr/drivers/i2c.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/byteorder.h>
#include <zephyr/sys/printk.h>
#include <zephyr/sys/util.h>

/*
 * Register addresses and bits, from the LSM6DSL datasheet (section 9).
 * https://www.st.com/resource/en/datasheet/lsm6dsl.pdf
 */
#define REG_WHO_AM_I       0x0F
#define REG_CTRL1_XL       0x10
#define REG_CTRL3_C        0x12
#define REG_CTRL10_C       0x19
#define REG_STEP_COUNTER_L 0x4B /* followed by STEP_COUNTER_H at 0x4C */

#define WHO_AM_I_LSM6DSL  0x6A
#define CTRL1_XL_104HZ_2G 0x40   /* accelerometer on: 104 Hz, +-2 g */
#define CTRL3_C_BDU       BIT(6) /* do not update a value while it is being read */
#define CTRL3_C_IF_INC    BIT(2) /* auto-increment the address on multi-byte reads */
#define CTRL10_C_PEDO_EN  BIT(4)
#define CTRL10_C_FUNC_EN  BIT(2)
#define CTRL10_C_PEDO_RST BIT(1)

/* Bus and address come from the "imu" node in app.overlay. */
static const struct i2c_dt_spec imu = I2C_DT_SPEC_GET(DT_NODELABEL(imu));

static bool ready;

int imu_reset_steps(void)
{
	int ret;

	if (!ready) {
		return -ENODEV;
	}

	/* Pulse the reset bit, then go back to normal counting. */
	ret = i2c_reg_write_byte_dt(&imu, REG_CTRL10_C,
				    CTRL10_C_FUNC_EN | CTRL10_C_PEDO_EN | CTRL10_C_PEDO_RST);
	if (ret < 0) {
		return ret;
	}

	return i2c_reg_write_byte_dt(&imu, REG_CTRL10_C, CTRL10_C_FUNC_EN | CTRL10_C_PEDO_EN);
}

int imu_init(void)
{
	/* Each line: write `value` to register `reg`. */
	static const struct {
		uint8_t reg;
		uint8_t value;
	} setup[] = {
		{REG_CTRL3_C, CTRL3_C_BDU | CTRL3_C_IF_INC}, {REG_CTRL1_XL, CTRL1_XL_104HZ_2G}, {REG_CTRL10_C, CTRL10_C_FUNC_EN | CTRL10_C_PEDO_EN}
		/*
		 * TODO 7.2: two more register writes switch the step counter on.
		 *   - CTRL1_XL: start the accelerometer (CTRL1_XL_104HZ_2G)
		 *   - CTRL10_C: enable the embedded functions and the pedometer
		 *     (CTRL10_C_FUNC_EN | CTRL10_C_PEDO_EN)
		 * Add them here, in the same form as the line above.
		 */
	};
	uint8_t id = 0;
	int ret;

	if (!i2c_is_ready_dt(&imu)) {
		printk("imu: I2C bus is not ready\n");
		return -ENODEV;
	}

	/*
	 * TODO 7.1: check that the chip is there and is the one we expect.
	 *
	 * Read the identity register REG_WHO_AM_I into `id`:
	 *     ret = i2c_reg_read_byte_dt(&imu, REG_WHO_AM_I, &id);
	 * If the read fails, print a message and return ret. If the value is
	 * not WHO_AM_I_LSM6DSL, print it and return -ENODEV.
	 */
	ret = i2c_reg_read_byte_dt(&imu, REG_WHO_AM_I, &id);
	if (ret < 0) {
		printk("imu: read WHO_AM_I failed: %d\n", ret);
		return ret;
	}
	if (id != WHO_AM_I_LSM6DSL) {
		printk("imu: unexpected WHO_AM_I 0x%02x\n", id);
		return -ENODEV;
	}

	for (size_t i = 0; i < ARRAY_SIZE(setup); i++) {
		ret = i2c_reg_write_byte_dt(&imu, setup[i].reg, setup[i].value);
		if (ret < 0) {
			printk("imu: write to 0x%02x failed: %d\n", setup[i].reg, ret);
			return ret;
		}
	}

	ready = true;
	(void)imu_reset_steps();

	printk("imu: LSM6DSL ready (WHO_AM_I 0x%02x)\n", id);
	return 0;
}

int imu_read_steps(uint16_t *steps)
{
	uint8_t raw[2];
	int ret;

	if (!ready) {
		return -ENODEV;
	}

	/*
	 * TODO 7.3: read the step count.
	 *
	 * It is a 16-bit number in two registers, low byte first, starting
	 * at REG_STEP_COUNTER_L. Read both in one go:
	 *     ret = i2c_burst_read_dt(&imu, REG_STEP_COUNTER_L, raw, sizeof(raw));
	 * Return ret if it is negative. Otherwise combine the two bytes with
	 * sys_get_le16(raw), store the result in *steps and return 0.
	 */
	ret = i2c_burst_read_dt(&imu, REG_STEP_COUNTER_L, raw, sizeof(raw));
	if (ret < 0) {
		return ret;
	}

	ARG_UNUSED(raw);
	ARG_UNUSED(ret);
	*steps = sys_get_le16(raw);
	return 0;
}
