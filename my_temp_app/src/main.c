#include <zephyr/kernel.h>
#include <zephyr/drivers/sensor.h>
#include <zephyr/sys/printk.h>

void main(void)
{
    const struct device *temp_dev;
    struct sensor_value temp_val;

    printk("nRF52840 internal temperature example\n");

    /* Get the internal temperature sensor */
    temp_dev = DEVICE_DT_GET_ANY(nordic_nrf_temp);
    if (!device_is_ready(temp_dev)) {
        printk("Temperature sensor not ready!\n");
        return;
    }

    while (1) {
        sensor_sample_fetch(temp_dev);
        sensor_channel_get(temp_dev, SENSOR_CHAN_DIE_TEMP, &temp_val);

        printk("Chip Temperature: %d.%06d °C\n",
               temp_val.val1, temp_val.val2);

        k_sleep(K_SECONDS(1));
    }
}
