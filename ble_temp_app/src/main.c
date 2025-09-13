#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/sensor.h>
#include <zephyr/bluetooth/bluetooth.h>
#include <zephyr/bluetooth/conn.h>
#include <zephyr/bluetooth/gatt.h>
#include <zephyr/sys/printk.h>
#include <string.h>

/* BLE connection (optional) */
static struct bt_conn *current_conn;

/* Temperature buffer (Flags + IEEE-11073 FLOAT) */
static uint8_t temp_measurement[5] = {0};

/* GATT Service Declaration */
BT_GATT_SERVICE_DEFINE(temp_svc,
    BT_GATT_PRIMARY_SERVICE(BT_UUID_DECLARE_16(0x1809)),  /* Health Thermometer service */
    BT_GATT_CHARACTERISTIC(BT_UUID_DECLARE_16(0x2A1C),
                BT_GATT_CHRC_READ | BT_GATT_CHRC_NOTIFY,
                BT_GATT_PERM_READ,
                NULL, NULL, temp_measurement),
    BT_GATT_CCC(NULL, BT_GATT_PERM_READ | BT_GATT_PERM_WRITE)
);

/* Advertising data */
static const struct bt_data ad[] = {
    BT_DATA_BYTES(BT_DATA_FLAGS, (BT_LE_AD_GENERAL | BT_LE_AD_NO_BREDR)),
    BT_DATA(BT_DATA_NAME_COMPLETE, "nRF52840_Temp", 13),
};

/* Convert Celsius float into IEEE-11073 FLOAT (used in Health Thermometer) */
static void float_to_ieee11073(float temperature, uint8_t *buf)
{
    int32_t mantissa;
    int8_t exponent = -2;  /* scale factor: 10^-2 (two decimal places) */

    mantissa = (int32_t)(temperature * 100);  // keep 2 decimals

    buf[0] = mantissa & 0xFF;
    buf[1] = (mantissa >> 8) & 0xFF;
    buf[2] = (mantissa >> 16) & 0xFF;
    buf[3] = (uint8_t)exponent;   // signed exponent
}

static void bt_ready(int err)
{
    if (err) {
        printk("Bluetooth init failed (err %d)\n", err);
        return;
    }

    printk("Bluetooth ready, advertising as nRF52840_Temp\n");

    /* Start advertising with name */
    err = bt_le_adv_start(BT_LE_ADV_CONN, ad, ARRAY_SIZE(ad), NULL, 0);
    if (err) {
        printk("Advertising failed to start (err %d)\n", err);
    }
}

void main(void)
{
    const struct device *temp_dev;
    struct sensor_value val;
    int err;

    printk("Starting BLE Temperature app\n");

    /* Enable Bluetooth */
    err = bt_enable(bt_ready);
    if (err) {
        printk("Bluetooth init failed (err %d)\n", err);
        return;
    }

    /* Get internal temperature sensor */
    temp_dev = DEVICE_DT_GET_ONE(nordic_nrf_temp);
    if (!device_is_ready(temp_dev)) {
        printk("Temperature sensor not found!\n");
        return;
    }

    while (1) {
    if (sensor_sample_fetch(temp_dev) == 0 &&
        sensor_channel_get(temp_dev, SENSOR_CHAN_DIE_TEMP, &val) == 0) {

        float temperature = (float)val.val1 + (val.val2 / 1000000.0f);

        /* Print properly without %f (Zephyr printk doesn’t support float) */
        int32_t temp_int = (int32_t)temperature;
        int32_t temp_frac = (int32_t)((temperature - temp_int) * 100); // 2 decimals

        printk("Temp: %d.%02d °C\n", temp_int, temp_frac);

        /* Fill buffer: Flags + IEEE-11073 FLOAT */
        temp_measurement[0] = 0x00; // Flags: Celsius
        float_to_ieee11073(temperature, &temp_measurement[1]);

        /* Notify phone */
        bt_gatt_notify(NULL, &temp_svc.attrs[1],
                       temp_measurement, sizeof(temp_measurement));
    }
    k_sleep(K_SECONDS(2));
}

}
