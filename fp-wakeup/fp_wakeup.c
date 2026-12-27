// SPDX-License-Identifier: GPL-2.0-only
/*
 * Fingerprint-sensor-as-wakeup-key driver for Xiaomi Redmi Note 8 Pro (begonia).
 *
 * Biometric matching on MT6785 (Goodix GF5216/5658 or FPC1511) requires the
 * proprietary TEE TA, which is not available on mainline Linux. However, the
 * rear capacitive sensor's interrupt line (GPIO 4, rising edge) fires cleanly
 * when touched, allowing it to act as a hardware KEY_WAKEUP button without
 * touching the SPI bus or needing a kernel reflash.
 *
 * Downstream DT references (begonia-mt6785.dtsi):
 *   irq-gpio   = <&pio 4 0>;  (IRQ_TYPE_EDGE_RISING)
 *   reset-gpio = <&pio 3 0>;
 */

#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/input.h>
#include <linux/interrupt.h>
#include <linux/gpio/consumer.h>
#include <linux/gpio/driver.h>
#include <linux/gpio/machine.h>
#include <linux/of.h>
#include <linux/jiffies.h>
#include <linux/slab.h>
#include <linux/delay.h>

static unsigned int irq_pin = 4;
module_param(irq_pin, uint, 0444);
MODULE_PARM_DESC(irq_pin, "MT6785 pinctrl GPIO number for fingerprint IRQ (default: 4)");

static unsigned int reset_pin = 3;
module_param(reset_pin, uint, 0444);
MODULE_PARM_DESC(reset_pin, "MT6785 pinctrl GPIO number for fingerprint reset (default: 3)");

static bool pulse_reset;
module_param(pulse_reset, bool, 0444);
MODULE_PARM_DESC(pulse_reset, "Pulse reset GPIO during probe (default: false)");

static unsigned int debounce_ms = 250;
module_param(debounce_ms, uint, 0644);
MODULE_PARM_DESC(debounce_ms, "Debounce window in ms (default: 250)");

static unsigned int key_code = KEY_WAKEUP;
module_param(key_code, uint, 0644);
MODULE_PARM_DESC(key_code, "Linux input key code to emit on touch (default: KEY_WAKEUP)");

struct fp_wakeup_data {
	struct gpio_device *gdev;
	struct gpio_desc *irq_desc;
	struct gpio_desc *rst_desc;
	struct input_dev *input;
	int irq;
	unsigned long last_jiffies;
};

static struct fp_wakeup_data *g_fp;

static irqreturn_t fp_wakeup_irq_thread(int irq, void *dev_id)
{
	struct fp_wakeup_data *fp = dev_id;
	unsigned long now = jiffies;

	if (time_before(now, fp->last_jiffies + msecs_to_jiffies(debounce_ms)))
		return IRQ_HANDLED;

	fp->last_jiffies = now;

	input_report_key(fp->input, key_code, 1);
	input_sync(fp->input);
	input_report_key(fp->input, key_code, 0);
	input_sync(fp->input);

	pr_debug("fp_wakeup: emitted key %u on GPIO %u\n", key_code, irq_pin);
	return IRQ_HANDLED;
}

static int __init fp_wakeup_init(void)
{
	struct device_node *pio_np;
	struct gpio_chip *gc;
	struct fp_wakeup_data *fp;
	int ret;

	fp = kzalloc(sizeof(*fp), GFP_KERNEL);
	if (!fp)
		return -ENOMEM;

	pio_np = of_find_compatible_node(NULL, NULL, "mediatek,mt6785-pinctrl");
	if (!pio_np) {
		pr_err("fp_wakeup: mediatek,mt6785-pinctrl node not found\n");
		ret = -ENODEV;
		goto err_free;
	}

	fp->gdev = gpio_device_find_by_fwnode(of_fwnode_handle(pio_np));
	of_node_put(pio_np);
	if (!fp->gdev) {
		pr_err("fp_wakeup: pinctrl gpio_device not found\n");
		ret = -ENODEV;
		goto err_free;
	}

	gc = gpio_device_get_chip(fp->gdev);
	if (!gc) {
		pr_err("fp_wakeup: gpio_chip unavailable\n");
		ret = -ENODEV;
		goto err_put_gdev;
	}

	if (pulse_reset) {
		fp->rst_desc = gpiochip_request_own_desc(gc, reset_pin,
							 "fp_wakeup_rst",
							 GPIO_ACTIVE_HIGH,
							 GPIOD_OUT_LOW);
		if (IS_ERR(fp->rst_desc)) {
			pr_warn("fp_wakeup: cannot claim reset GPIO %u (%ld), skipping pulse\n",
				reset_pin, PTR_ERR(fp->rst_desc));
			fp->rst_desc = NULL;
		} else {
			msleep(10);
			gpiod_set_value_cansleep(fp->rst_desc, 1);
			msleep(20);
		}
	}

	fp->irq_desc = gpiochip_request_own_desc(gc, irq_pin, "fp_wakeup_irq",
						 GPIO_ACTIVE_HIGH, GPIOD_IN);
	if (IS_ERR(fp->irq_desc)) {
		ret = PTR_ERR(fp->irq_desc);
		pr_err("fp_wakeup: failed to request IRQ GPIO %u: %d\n",
		       irq_pin, ret);
		goto err_free_rst;
	}

	fp->irq = gpiod_to_irq(fp->irq_desc);
	if (fp->irq < 0) {
		ret = fp->irq;
		pr_err("fp_wakeup: gpiod_to_irq(%u) failed: %d\n",
		       irq_pin, ret);
		goto err_free_irq_desc;
	}

	fp->input = input_allocate_device();
	if (!fp->input) {
		ret = -ENOMEM;
		goto err_free_irq_desc;
	}

	fp->input->name = "begonia-fp-wakeup";
	fp->input->phys = "begonia-fp/input0";
	fp->input->id.bustype = BUS_HOST;
	input_set_capability(fp->input, EV_KEY, key_code);

	ret = input_register_device(fp->input);
	if (ret) {
		pr_err("fp_wakeup: input_register_device failed: %d\n", ret);
		input_free_device(fp->input);
		goto err_free_irq_desc;
	}

	ret = request_threaded_irq(fp->irq, NULL, fp_wakeup_irq_thread,
				   IRQF_TRIGGER_RISING | IRQF_ONESHOT,
				   "begonia-fp-wakeup", fp);
	if (ret) {
		pr_err("fp_wakeup: request_threaded_irq(%d) failed: %d\n",
		       fp->irq, ret);
		input_unregister_device(fp->input);
		goto err_free_irq_desc;
	}

	device_init_wakeup(&fp->input->dev, true);
	enable_irq_wake(fp->irq);

	g_fp = fp;
	pr_info("fp_wakeup: ready on GPIO %u (IRQ %d) -> key %u\n",
		irq_pin, fp->irq, key_code);
	return 0;

err_free_irq_desc:
	gpiochip_free_own_desc(fp->irq_desc);
err_free_rst:
	if (fp->rst_desc)
		gpiochip_free_own_desc(fp->rst_desc);
err_put_gdev:
	gpio_device_put(fp->gdev);
err_free:
	kfree(fp);
	return ret;
}

static void __exit fp_wakeup_exit(void)
{
	struct fp_wakeup_data *fp = g_fp;

	if (!fp)
		return;

	disable_irq_wake(fp->irq);
	free_irq(fp->irq, fp);
	input_unregister_device(fp->input);
	gpiochip_free_own_desc(fp->irq_desc);
	if (fp->rst_desc)
		gpiochip_free_own_desc(fp->rst_desc);
	gpio_device_put(fp->gdev);
	g_fp = NULL;
	kfree(fp);
	pr_info("fp_wakeup: unloaded\n");
}

module_init(fp_wakeup_init);
module_exit(fp_wakeup_exit);

MODULE_AUTHOR("PedrinSEP / Antigravity");
MODULE_DESCRIPTION("Fingerprint touch-to-wakeup driver for Xiaomi Redmi Note 8 Pro (begonia)");
MODULE_LICENSE("GPL");
