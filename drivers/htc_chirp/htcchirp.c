/*
 * Chrip driver
 * Copyright (C) 2018 HTC Corporation.
 */

#include <linux/device.h>
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/regmap.h>
#include <linux/power_supply.h>
#include <linux/of.h>
#include <linux/of_irq.h>
#include <linux/delay.h>
#include <linux/gpio.h>
#include <linux/of_gpio.h>
#include <linux/regulator/consumer.h>
#include <linux/regulator/driver.h>
#include <linux/regulator/machine.h>
#include <linux/htc_flags.h>

struct htcchirp {
	struct device		*dev;
	int chirp_reset;
	int chirp_boot0;
	struct regulator	*chirp_l10;
	struct regulator	*chirp_l15;
} *chip;

static int htcchirp_parse_dt(struct htcchirp *chip)
{
	struct device_node *dt = chip->dev->of_node;
	int err;

	if (!of_find_property(dt, "chirp_reset", NULL)){
		printk("Failed to find prop: chirp_reset\n");
		return -1;
	}

	chip->chirp_reset = of_get_named_gpio(dt, "chirp_reset", 0);
	err = gpio_request(chip->chirp_reset, "chirp_reset");
	if (err){
		printk("Failed to request MCU_RST_N(%d), err = %d\n", chip->chirp_reset, err);
		return err;
	}

	err = gpio_direction_output(chip->chirp_reset, 1);
	if (err){
		gpio_free(chip->chirp_reset);
		printk("Failed to set MCU_RST_N(%d) output 1, err = %d\n", chip->chirp_reset, err);
		return err;
	}

	if (!of_find_property(dt, "chirp_boot0", NULL)){
		printk("Failed to find prop: chirp_boot0\n");
		return -1;
	}

	chip->chirp_boot0 = of_get_named_gpio(dt, "chirp_boot0", 0);
	err = gpio_request(chip->chirp_boot0, "chirp_boot0");
	if (err){
		printk("Failed to request MCU_BOOT_SEL(%d), err = %d\n", chip->chirp_boot0, err);
		return err;
	}

	err = gpio_direction_output(chip->chirp_boot0, 0);
	if (err){
		gpio_free(chip->chirp_boot0);
		printk("Failed to set MCU_BOOT_SEL(%d) output 0, err = %d\n", chip->chirp_boot0, err);
		return err;
	}

	chip->chirp_l10 = devm_regulator_get(chip->dev, "chirp_ldo10");
	if (IS_ERR(chip->chirp_l10)){
		printk("Failed to request ldo10(%d)\n", IS_ERR(chip->chirp_l10));
		chip->chirp_l10 = NULL;
	}

	chip->chirp_l15 = devm_regulator_get(chip->dev, "chirp_ldo15");
	if (IS_ERR(chip->chirp_l15)){
		printk("Failed to request ldo15(%d)\n", IS_ERR(chip->chirp_l15));
		chip->chirp_l15 = NULL;
	}

	return 0;
}

static int htcchirp_probe(struct platform_device *pdev)
{
	int rc = 0;
	printk("htcchirp_probe +++\n");

	if(!strncmp(htc_get_bootmode(), "offmode_charging", 16))
	{
		printk("htcchirp: offmode charging mode, do not enable chirp.");
		return rc;
	}

	chip = devm_kzalloc(&pdev->dev, sizeof(*chip), GFP_KERNEL);
	if (!chip)
		return -ENOMEM;

	chip->dev = &pdev->dev;

	rc = htcchirp_parse_dt(chip);
	if (rc < 0){
		printk("Couldn't parse device tree rc=%d\n", rc);
		return rc;
	}

	/* set driver data before resources request it */
	platform_set_drvdata(pdev, chip);

	/* default enable ldo10 & ldo15 for chirp use */
	if (chip->chirp_l10){
		rc = regulator_enable(chip->chirp_l10);
		if (rc < 0){
			printk("fail to enable ldo10, rc=%d\n", rc);
			return rc;
		}
	}

	/* delay 10ms */
	mdelay(10);

	if (chip->chirp_l15){
		rc = regulator_enable(chip->chirp_l15);
		if (rc < 0){
			printk("fail to enable ldo15, rc=%d\n", rc);
			return rc;
		}
	}

	/* gpio85(reset) low*/
	gpio_request(chip->chirp_reset, "chirp_reset");
	gpio_direction_output(chip->chirp_reset, 0);

	/* delay 1ms */
	mdelay(1);

	/* gpio85(reset) high*/
	gpio_request(chip->chirp_reset, "chirp_reset");
	gpio_direction_output(chip->chirp_reset, 1);


	return rc;
}

static int htcchirp_suspend(struct device *dev)
{
	printk("htcchirp_suspend +++\n");
	return 0;
}

static int htcchirp_resume(struct device *dev)
{
 	printk("htcchirp_resume ---\n");
	return 0;
}

static int htcchirp_remove(struct platform_device *pdev)
{
	platform_set_drvdata(pdev, NULL);
	return 0;
}

static SIMPLE_DEV_PM_OPS(htcchirp_pm_ops, htcchirp_suspend,
			 htcchirp_resume);

static const struct of_device_id match_table[] = {
	{ .compatible = "htc,chirp", },
	{ },
};

static struct platform_driver htcchirp_driver = {
	.driver		= {
		.name		= "htc,chirp-driver",
		.owner		= THIS_MODULE,
		.of_match_table	= match_table,
		.pm		= &htcchirp_pm_ops,
	},
	.probe		= htcchirp_probe,
	.remove		= htcchirp_remove,
};
module_platform_driver(htcchirp_driver);

/* below implement get/set gpio by device node in /sys/module/htcchirp/parameters */
int htc_chirp_reset = 1;
int htc_chirp_boot0 = 0;

static int set_htc_chirp_reset(const char *val, const struct kernel_param *kp)
{
	int rv;
	printk("set_htc_chirp_reset %d, htc_chirp_reset:%d\n", *val, htc_chirp_reset);

	if(*val == '1'){
		gpio_request(chip->chirp_reset, "chirp_reset");
		gpio_direction_output(chip->chirp_reset, 1);
	}
	else{
		gpio_request(chip->chirp_reset, "chirp_reset");
		gpio_direction_output(chip->chirp_reset, 0);
	}
	rv = param_set_bool(val, kp);
	if (rv)
		return rv;
	return 0;
}

static int set_htc_chirp_boot0(const char *val, const struct kernel_param *kp)
{
	int rv;
	printk("set_htc_chirp_boot0 %d, htc_chirp_boot0:%d\n", *val, htc_chirp_boot0);

	if(*val == '1'){
		gpio_request(chip->chirp_boot0, "chirp_boot0");
		gpio_direction_output(chip->chirp_boot0, 1);
	}
	else{
		gpio_request(chip->chirp_boot0, "chirp_boot0");
		gpio_direction_output(chip->chirp_boot0, 0);
	}
	rv = param_set_bool(val, kp);
	if (rv)
		return rv;
	return 0;
}

int ldo10_enable = 0;
int ldo15_enable = 0;
static int set_ldo10_power_enable(const char *val, const struct kernel_param *kp)
{
	int rv;
	int l10_en = regulator_is_enabled(chip->chirp_l10);

	printk("enable/disable ldo10 for chirp use: %s\n", val);

	if (*val == '1') {
		if (chip->chirp_l10 && !l10_en){
			rv = regulator_enable(chip->chirp_l10);
			if (rv < 0){
				printk("fail to enable ldo10, rv=%d\n", rv);
			}
		}
	} else {
		if (chip->chirp_l10 && l10_en){
			rv = regulator_disable(chip->chirp_l10);
			if (rv < 0){
				printk("fail to disable ldo10, rv=%d\n", rv);
			}
		}
	}

	return 0;
}

static int set_ldo15_power_enable(const char *val, const struct kernel_param *kp)
{
	int rv;
	int l15_en = regulator_is_enabled(chip->chirp_l15);
	printk("enable/disable ldo15 for chirp use: %s\n", val);

	if (*val == '1') {
		if (chip->chirp_l15 && !l15_en) {
			rv = regulator_enable(chip->chirp_l15);
			if (rv < 0){
				printk("fail to enable ldo15, rv=%d\n", rv);
			}
		}
	} else {
		if (chip->chirp_l15 && l15_en) {
			rv = regulator_disable(chip->chirp_l15);
			if (rv < 0){
				printk("fail to disable ldo15, rv=%d\n", rv);
			}
		}
	}

	return 0;
}

static int get_ldo10_power_stat(char *buffer, const struct kernel_param *kp)
{
	int l10_is_enable = 0;
	int length = 0;

	l10_is_enable = regulator_is_enabled(chip->chirp_l10);

	length += snprintf(buffer + length, PAGE_SIZE - length,
				"ldo10_en: %d", l10_is_enable);

	length += snprintf(buffer + length, PAGE_SIZE - length, "\n");

	return length;
}

static int get_ldo15_power_stat(char *buffer, const struct kernel_param *kp)
{
	int l15_is_enable = 0;
	int length = 0;

	l15_is_enable = regulator_is_enabled(chip->chirp_l15);

	length += snprintf(buffer + length, PAGE_SIZE - length,
			"ldo15_en: %d", l15_is_enable);

	length += snprintf(buffer + length, PAGE_SIZE - length, "\n");

	return length;
}


static struct kernel_param_ops htc_chirp_reset_param_ops = {
	.set = set_htc_chirp_reset,
	.get = param_get_bool,
};

static struct kernel_param_ops htc_chirp_boot0_param_ops = {
	.set = set_htc_chirp_boot0,
	.get = param_get_bool,
};

static struct kernel_param_ops ldo10_enable_param_ops = {
	.set = set_ldo10_power_enable,
	.get = get_ldo10_power_stat,
};

static struct kernel_param_ops ldo15_enable_param_ops = {
	.set = set_ldo15_power_enable,
	.get = get_ldo15_power_stat,
};


module_param_cb(htc_chirp_reset, &htc_chirp_reset_param_ops, &htc_chirp_reset, 0644);
module_param_cb(htc_chirp_boot0, &htc_chirp_boot0_param_ops, &htc_chirp_boot0, 0644);
MODULE_PARM_DESC(htc_chirp_reset, "chirp reset pin control");
MODULE_PARM_DESC(htc_chirp_boot0, "chiip boot0 pin control");
module_param_cb(ldo10_enable, &ldo10_enable_param_ops, &ldo10_enable, 0644);
module_param_cb(ldo15_enable, &ldo15_enable_param_ops, &ldo15_enable, 0644);
MODULE_PARM_DESC(ldo10_enable, "for chirp's related regulators enable, ldo10");
MODULE_PARM_DESC(ldo15_enable, "for chirp's related regulators enable, ldo15");

int fw_update_status = 0;

static struct kernel_param_ops fw_update_status_param_ops = {
	.set = param_set_int,
	.get = param_get_int,
};

module_param_cb(fw_update_status, &fw_update_status_param_ops, &fw_update_status, 0644);
MODULE_PARM_DESC(fw_update_status, "fw_update_status parameter control");

int fw_update_timeout = 60; //By VRM Simon request set 60 sec as default value. TBD: study how to modify it
static struct kernel_param_ops fw_update_timeout_param_ops = {
	.set = param_set_int,
	.get = param_get_int,
};

module_param_cb(fw_update_timeout, &fw_update_timeout_param_ops, &fw_update_timeout, 0644);
MODULE_PARM_DESC(fw_update_timeout, "fw_update_timeout parameter control");

int fw_update_progress = 0;
static struct kernel_param_ops fw_update_progress_param_ops = {
	.set = param_set_int,
	.get = param_get_int,
};

module_param_cb(fw_update_progress, &fw_update_progress_param_ops, &fw_update_progress, 0644);
MODULE_PARM_DESC(fw_update_progress, "fw_update_progress parameter control");

MODULE_DESCRIPTION("HTC Chirp Driver");
MODULE_LICENSE("GPL v2");
MODULE_AUTHOR("liwe_pan@htc.com");
