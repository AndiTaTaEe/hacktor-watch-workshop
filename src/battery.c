#include "battery.h"

#include <zephyr/device.h>
#include <zephyr/drivers/fuel_gauge.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/sys/printk.h>
#include <zephyr/sys/util.h>

static const struct device *const gauge = DEVICE_DT_GET(DT_NODELABEL(fuel_gauge));
static const struct gpio_dt_spec charger_status =
	GPIO_DT_SPEC_GET(DT_NODELABEL(charger_status), gpios);

static bool gauge_ready;
static bool charger_ready;

int battery_init(void)
{
	int ret;

	if (gpio_is_ready_dt(&charger_status) &&
	    gpio_pin_configure_dt(&charger_status, GPIO_INPUT) == 0) {
		charger_ready = true;
	} else {
		printk("battery: charger status pin is not available\n");
	}

	/* Deferred-init device, like the display: start its driver now. */
	ret = device_init(gauge);
	if (ret < 0 && ret != -EALREADY) {
		printk("battery: fuel gauge init failed: %d\n", ret);
		return ret;
	}
	if (!device_is_ready(gauge)) {
		printk("battery: fuel gauge is not ready\n");
		return -ENODEV;
	}

	gauge_ready = true;
	return 0;
}

int battery_read_percent(uint8_t *percent)
{
	union fuel_gauge_prop_val val;
	int ret;

	if (!gauge_ready) {
		return -ENODEV;
	}

	/*
	 * TODO 6.1: ask the fuel gauge how full the battery is.
	 *
	 * Zephyr has one API for all fuel gauge chips:
	 *     fuel_gauge_get_prop(gauge, property, &val)
	 * The property you want is FUEL_GAUGE_RELATIVE_STATE_OF_CHARGE; the
	 * answer arrives in val.relative_state_of_charge, in percent.
	 * Return the error if the call fails. Otherwise store the value in
	 * *percent (not above 100) and return 0.
	 */
	ret = fuel_gauge_get_prop(gauge, FUEL_GAUGE_RELATIVE_STATE_OF_CHARGE, &val);
	if (ret < 0) {
		return ret;
	}
	*percent = MIN(val.relative_state_of_charge, 100);
	return 0;
}

// Read the battery voltage as well (property FUEL_GAUGE_VOLTAGE, in microvolts) and print it in the app command.
int battery_read_voltage(uint32_t *voltage){
	union fuel_gauge_prop_val val;
	int ret;
	if (!gauge_ready){
		return -ENODEV;
	}
	ret = fuel_gauge_get_prop(gauge, FUEL_GAUGE_VOLTAGE, &val);
	if (ret < 0){
		return ret;
	}
	*voltage = val.voltage_uv;
	return 0;
}

bool battery_is_charging(void)
{
	/* The pin is declared active-low in the overlay, so 1 means "charging". */
	return charger_ready && gpio_pin_get_dt(&charger_status) > 0;
}
