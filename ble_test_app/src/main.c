#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/sensor.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/uart.h>
#include <zephyr/bluetooth/bluetooth.h>
#include <zephyr/bluetooth/conn.h>
#include <zephyr/bluetooth/gatt.h>
#include <zephyr/sys/printk.h>
#include <string.h>
#include <math.h>

/* ================== TEMPERATURE SERVICE ================== */
static uint8_t temp_measurement[5] = {0};

BT_GATT_SERVICE_DEFINE(temp_svc,
    BT_GATT_PRIMARY_SERVICE(BT_UUID_DECLARE_16(0x1809)),
    BT_GATT_CHARACTERISTIC(BT_UUID_DECLARE_16(0x2A1C),
                BT_GATT_CHRC_READ | BT_GATT_CHRC_NOTIFY,
                BT_GATT_PERM_READ,
                NULL, NULL, temp_measurement),
    BT_GATT_CCC(NULL, BT_GATT_PERM_READ | BT_GATT_PERM_WRITE)
);

/* Convert Celsius float into IEEE-11073 FLOAT */
static void float_to_ieee11073(float temperature, uint8_t *buf)
{
    int32_t mantissa;
    int8_t exponent = -2;  // scale factor: 10^-2
    mantissa = (int32_t)(temperature * 100);
    buf[0] = mantissa & 0xFF;
    buf[1] = (mantissa >> 8) & 0xFF;
    buf[2] = (mantissa >> 16) & 0xFF;
    buf[3] = (uint8_t)exponent;
}

/* ================== BATTERY SERVICE ================== */
static uint8_t battery_level = 75; // simulated battery %

BT_GATT_SERVICE_DEFINE(battery_svc,
    BT_GATT_PRIMARY_SERVICE(BT_UUID_DECLARE_16(0x180F)),
    BT_GATT_CHARACTERISTIC(BT_UUID_DECLARE_16(0x2A19),
                BT_GATT_CHRC_READ | BT_GATT_CHRC_NOTIFY,
                BT_GATT_PERM_READ,
                NULL, NULL, &battery_level),
    BT_GATT_CCC(NULL, BT_GATT_PERM_READ | BT_GATT_PERM_WRITE)
);

/* ================== LED CONTROL SERVICE ================== */
#define LED0_NODE DT_ALIAS(led0)
static const struct gpio_dt_spec led = GPIO_DT_SPEC_GET(LED0_NODE, gpios);
static uint8_t led_state = 0;

static ssize_t write_led(struct bt_conn *conn,
                         const struct bt_gatt_attr *attr,
                         const void *buf, uint16_t len,
                         uint16_t offset, uint8_t flags)
{
    if (len == 1) {
        // Toggle LED on any write from phone
        led_state = !led_state;
        gpio_pin_set_dt(&led, led_state);
        printk("LED toggled, state: %d\n", led_state);
    }
    return len;
}

BT_GATT_SERVICE_DEFINE(led_svc,
    BT_GATT_PRIMARY_SERVICE(BT_UUID_DECLARE_16(0x180A)),
    BT_GATT_CHARACTERISTIC(BT_UUID_DECLARE_16(0x2A56),
                BT_GATT_CHRC_WRITE | BT_GATT_CHRC_READ,
                BT_GATT_PERM_WRITE | BT_GATT_PERM_READ,
                NULL, write_led, &led_state)
);

/* ================== BUTTON SERVICE ================== */
#define BUTTON0_NODE DT_ALIAS(sw0)
static const struct gpio_dt_spec button = GPIO_DT_SPEC_GET(BUTTON0_NODE, gpios);
static struct gpio_callback button_cb;
static uint8_t button_state = 0;

BT_GATT_SERVICE_DEFINE(button_svc,
    BT_GATT_PRIMARY_SERVICE(BT_UUID_DECLARE_16(0x1815)),
    BT_GATT_CHARACTERISTIC(BT_UUID_DECLARE_16(0x2A56),
                BT_GATT_CHRC_READ | BT_GATT_CHRC_NOTIFY,
                BT_GATT_PERM_READ,
                NULL, NULL, &button_state),
    BT_GATT_CCC(NULL, BT_GATT_PERM_READ | BT_GATT_PERM_WRITE)
);

static void button_pressed(const struct device *dev,
                           struct gpio_callback *cb,
                           uint32_t pins)
{
    button_state = !button_state;
    printk("Button pressed, state: %d\n", button_state);
    bt_gatt_notify(NULL, &button_svc.attrs[1], &button_state, sizeof(button_state));
}

/* ================== BLUETOOTH ================== */
static const struct bt_data ad[] = {
    BT_DATA_BYTES(BT_DATA_FLAGS, (BT_LE_AD_GENERAL | BT_LE_AD_NO_BREDR)),
    BT_DATA(BT_DATA_NAME_COMPLETE, "nRF52840_MultiSensor", 20),
};

static void bt_ready(int err)
{
    if (err) {
        printk("Bluetooth init failed (err %d)\n", err);
        return;
    }
    printk("Bluetooth ready, advertising as nRF52840_MultiSensor\n");
    err = bt_le_adv_start(BT_LE_ADV_CONN, ad, ARRAY_SIZE(ad), NULL, 0);
    if (err) {
        printk("Advertising failed to start (err %d)\n", err);
    }
}

/* ================== MAIN ================== */
void main(void)
{
    const struct device *temp_dev;
    const struct device *uart_dev = DEVICE_DT_GET(DT_CHOSEN(zephyr_console));
    struct sensor_value val;
    int err;

    printk("Starting BLE Multi-Sensor app\n");

    /* Enable Bluetooth */
    err = bt_enable(bt_ready);
    if (err) {
        printk("Bluetooth init failed (err %d)\n", err);
        return;
    }

    /* Init LED */
    if (!device_is_ready(led.port)) {
        printk("LED device not found\n");
        return;
    }
    gpio_pin_configure_dt(&led, GPIO_OUTPUT_INACTIVE);

    /* Init Button */
    if (!device_is_ready(button.port)) {
        printk("Button device not found\n");
        return;
    }
    gpio_pin_configure_dt(&button, GPIO_INPUT);
    gpio_pin_interrupt_configure_dt(&button, GPIO_INT_EDGE_TO_ACTIVE);
    gpio_init_callback(&button_cb, button_pressed, BIT(button.pin));
    gpio_add_callback(button.port, &button_cb);

    /* Init Temperature */
    temp_dev = DEVICE_DT_GET_ONE(nordic_nrf_temp);
    if (!device_is_ready(temp_dev)) {
        printk("Temperature sensor not found!\n");
        return;
    }

    while (1) {
        int32_t temp_int = 0, temp_frac = 0;

        /* Update temperature */
        if (sensor_sample_fetch(temp_dev) == 0 &&
            sensor_channel_get(temp_dev, SENSOR_CHAN_DIE_TEMP, &val) == 0) {

            float temperature = (float)val.val1 + (val.val2 / 1000000.0f);
            temp_int = (int32_t)temperature;
            temp_frac = (int32_t)((temperature - temp_int) * 100);

            printk("Temp: %d.%02d °C\n", temp_int, temp_frac);

            temp_measurement[0] = 0x00;
            float_to_ieee11073(temperature, &temp_measurement[1]);
            bt_gatt_notify(NULL, &temp_svc.attrs[1],
                           temp_measurement, sizeof(temp_measurement));
        }

        /* Update battery (simulated) */
        if (battery_level > 10) battery_level--;
        else battery_level = 100;
        bt_gatt_notify(NULL, &battery_svc.attrs[1],
                       &battery_level, sizeof(battery_level));

        /* ================== Serial terminal commands ================== */
        if (uart_dev && device_is_ready(uart_dev)) {
            uint8_t c;
            while (uart_poll_in(uart_dev, &c) == 0) {
                switch (c) {
                    case 't':
                        led_state = !led_state;
                        gpio_pin_set_dt(&led, led_state);
                        printk("LED toggled, state: %d\n", led_state);
                        break;
                    case 'b':
                        printk("Battery: %d%%\n", battery_level);
                        break;
                    case 'p':
                        printk("Temp: %d.%02d °C\n", temp_int, temp_frac);
                        break;
                }
            }
        }

        k_sleep(K_SECONDS(2));
    }
}
