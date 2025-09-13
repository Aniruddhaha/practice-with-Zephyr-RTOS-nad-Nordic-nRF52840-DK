#include <zephyr.h>
#include <zephyr/sys/printk.h>

void main(void)
{
    while (1)
    {
        printk("Hello from main thread!\n");
        k_msleep(1000); // Wait 1 second
    }
}
