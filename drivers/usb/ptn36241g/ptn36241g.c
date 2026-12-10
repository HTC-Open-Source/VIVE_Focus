/*
 * Driver for the NXP,PTN36241G USB3.0 Redriver
 *
 * Copyright (C) 2017 HTC Corporation.
 *
 * This software is licensed under the terms of the GNU General Public
 * License version 2, as published by the Free Software Foundation, and
 * may be copied, distributed, and modified under those terms.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */

#include <linux/of.h>
#include <linux/gpio.h>
#include <linux/of_gpio.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/platform_device.h>
#include <linux/pinctrl/pinctrl.h>
#include <linux/power_supply.h>
#include <linux/workqueue.h>

#define fcC1_C2_SEL				1

/* must align with smblib's integer representation of cc orientation. */
enum cc_orientation {
	CC_ORIENTATION_NONE = 0,
	CC_ORIENTATION_CC1 = 1,
	CC_ORIENTATION_CC2 = 2,
};

struct ptn36241g {
	struct device		*dev;

	struct pinctrl		*nxp_pinctrl;
	struct pinctrl_state	*nxp_cc1_active_state;
	struct pinctrl_state	*nxp_cc1_sleep_state;
	struct pinctrl_state	*nxp_cc2_active_state;
	struct pinctrl_state	*nxp_cc2_sleep_state;

	struct work_struct	psy_changed_handler_work;

	struct power_supply	*usb_psy;
	struct notifier_block	psy_nb;

	bool ptn_active;
	int ldo_3v3_en;

	struct mutex		lock; /* lock for chip struct */
};

static const char * const get_orientation_string(enum cc_orientation cc)
{
	switch (cc) {
	case CC_ORIENTATION_NONE:
		return "none";
	case CC_ORIENTATION_CC1:
		return "cc1";
	case CC_ORIENTATION_CC2:
		return "cc2";
	default:
		return "invalid";
	}
}

void vConfigExtraGpio(struct ptn36241g *chip, struct device *parent)
{
	int ret;
	struct pinctrl *pinctrl;
	struct pinctrl_state *pinctrl_usbpd_cc_dir;
	struct pinctrl_state *pinctrl_power_disable;
	struct pinctrl_state *pinctrl_usbpd_usbc_resv1;
	struct pinctrl_state *pinctrl_usbpd_usbc_resv2;
	struct pinctrl_state *pinctrl_sleep_state;
	struct pinctrl_state *pinctrl_usbpd_usbc_ovp;

	pinctrl = devm_pinctrl_get(parent);
	if (IS_ERR(pinctrl)) {
		dev_err(chip->dev, "failed to get pinctrl\n");
		return;
	}

	pinctrl_usbpd_cc_dir = pinctrl_lookup_state(pinctrl, "usbpd_cc_dir");
	if (IS_ERR(pinctrl_usbpd_cc_dir)) {
		dev_err(chip->dev, "failed to get usbpd_cc_dir pinctrl, err=%ld\n", PTR_ERR(pinctrl_usbpd_cc_dir));
		return;
	}

	ret = pinctrl_select_state(pinctrl, pinctrl_usbpd_cc_dir);
	if (ret < 0) {
		dev_err(chip->dev, "failed to init usbpd_cc_dir pin state, err=%d\n", ret);
		return;
	}

	pinctrl_power_disable = pinctrl_lookup_state(pinctrl, "tps61099_sleep");
	if (IS_ERR(pinctrl_power_disable)) {
		ret = PTR_ERR(pinctrl_power_disable);
		pr_err("TPS61099 %s - Error: no tps61099_sleep pinctrl state: %d\n", __func__, ret);
		return;
	}

	ret = pinctrl_select_state(pinctrl, pinctrl_power_disable);
	if (ret < 0) {
		pr_err("TPS61099 %s - Error: external power is still enabled\n", __func__);
	}

	pinctrl_usbpd_usbc_resv1 = pinctrl_lookup_state(pinctrl, "usbpd_usbc_resv1");
	if (IS_ERR(pinctrl_usbpd_usbc_resv1)) {
		dev_err(chip->dev, "failed to get usbpd_usbc_resv1 pinctrl, err=%ld\n", PTR_ERR(pinctrl_usbpd_usbc_resv1));
		return;
	}

	ret = pinctrl_select_state(pinctrl, pinctrl_usbpd_usbc_resv1);
	if (ret < 0) {
		dev_err(chip->dev, "failed to init usbpd_usbc_resv1 pin state, err=%d\n", ret);
		return;
	}

	pinctrl_usbpd_usbc_resv2 = pinctrl_lookup_state(pinctrl, "usbpd_usbc_resv2");
	if (IS_ERR(pinctrl_usbpd_usbc_resv2)) {
		dev_err(chip->dev, "failed to get usbpd_usbc_resv2 pinctrl, err=%ld\n", PTR_ERR(pinctrl_usbpd_usbc_resv2));
		return;
	}

	ret = pinctrl_select_state(pinctrl, pinctrl_usbpd_usbc_resv2);
	if (ret < 0) {
		dev_err(chip->dev, "failed to init usbpd_usbc_resv2 pin state, err=%d\n", ret);
		return;
	}

	pinctrl_sleep_state = pinctrl_lookup_state(pinctrl, "pin_sleep");
	if (IS_ERR(pinctrl_sleep_state)) {
		dev_err(chip->dev,
			"%s - Error: no pin_sleep pinctrl state, ret=%ld. Possibly not XC board, skip XC-specificed GPIO settings\n",
			__func__, PTR_ERR(pinctrl_sleep_state));
		return;
	}

	ret = pinctrl_select_state(pinctrl, pinctrl_sleep_state);
	if (ret < 0) {
		dev_err(chip->dev,
			"%s - Error: pinctrl enable sleep state failed, ret=%d\n",
			__func__, ret);
		return;
	}

	pinctrl_usbpd_usbc_ovp = pinctrl_lookup_state(pinctrl, "usbpd_usbc_ovp");
	if (IS_ERR(pinctrl_usbpd_usbc_ovp)) {
		dev_err(chip->dev, "failed to get usbpd_usbc_ovp pinctrl, err=%ld\n", PTR_ERR(pinctrl_usbpd_usbc_ovp));
		return;
	}

	ret = pinctrl_select_state(pinctrl, pinctrl_usbpd_usbc_ovp);
	if (ret < 0) {
		dev_err(chip->dev, "failed to init usbpd_usbc_ovp pin state, err=%d\n", ret);
		return;
	}
}

void Init_LDO_3V3(struct ptn36241g *chip)
{
struct property *prop;
struct device_node *dt = chip->dev->of_node;
int rc = 3;

	chip->ldo_3v3_en = 0;
	prop = of_find_property(dt, "ptn36241g,LDO_3v3_en", NULL);
	if (prop) {
		chip->ldo_3v3_en = of_get_named_gpio(dt, "ptn36241g,LDO_3v3_en", 0);
		rc = gpio_request(chip->ldo_3v3_en, "ldo_3v3");
		if (rc < 0) {
			dev_info(chip->dev, "[USB] gpio_request failed ldo_3v3 gpio %d\n", rc);
		}
	}
    return;
}

void enable_vdd(struct ptn36241g *chip, bool enabled)
{
int rc = 3;

	rc = gpio_direction_output(chip->ldo_3v3_en, enabled);
	if (rc < 0) {
		dev_info(chip->dev, "[USB] gpio_direction_output ldo_3v3 failed %d\n", rc);
	}
	rc = gpio_get_value(chip->ldo_3v3_en);
}

static void psy_changed_handler(struct work_struct *work)
{
	struct ptn36241g *chip = container_of(work, struct ptn36241g,
					      psy_changed_handler_work);
	int ret;
	union power_supply_propval val;
	enum cc_orientation cc_orientation;
	bool ptn_enable = false;

	ret = power_supply_get_property(chip->usb_psy,
					POWER_SUPPLY_PROP_TYPEC_CC_ORIENTATION,
					&val);
	if (ret < 0) {
		dev_err(chip->dev,
			"%s - unable to get power_supply cc orientation, ret=%d\n",
			__func__,
			ret);
		return;
	}

	cc_orientation = val.intval;
	switch (cc_orientation) {
	case CC_ORIENTATION_NONE:
		ptn_enable = false;
		break;
	case CC_ORIENTATION_CC1:
	case CC_ORIENTATION_CC2:
		ptn_enable = true;
		break;
	default:
		dev_err(chip->dev,
			"%s - invalid cc_orientation: %d\n", __func__,
			cc_orientation);
		return;
	}

	mutex_lock(&chip->lock);

	if (ptn_enable == chip->ptn_active)
		goto done;
	else
		chip->ptn_active = ptn_enable;

	if (chip->ptn_active) {
		/* Power on redriver ic */
		enable_vdd(chip, true);

		switch (cc_orientation) {
		case CC_ORIENTATION_CC1:
			ret = pinctrl_select_state(chip->nxp_pinctrl,
						   chip->nxp_cc1_active_state);
			if (ret < 0)
				dev_err(chip->dev,
					"%s - failed to config cc1 active, ret=%d\n",
					__func__,
					ret);
			break;
		case CC_ORIENTATION_CC2:
			ret = pinctrl_select_state(chip->nxp_pinctrl,
						   chip->nxp_cc2_active_state);
			if (ret < 0)
				dev_err(chip->dev,
					"%s - failed to config cc2 active, ret=%d\n",
					__func__,
					ret);
			break;
		default:
			dev_err(chip->dev,
				"%s - invalid cc_orientation to set active state\n",
				__func__);
			ret = -EINVAL;
			break;
		}
	} else {
		ret = pinctrl_select_state(chip->nxp_pinctrl,
					   chip->nxp_cc1_sleep_state);
		if (ret < 0)
			dev_err(chip->dev,
				"%s - failed to config cc1 sleep, ret=%d\n",
				__func__, ret);
		ret = pinctrl_select_state(chip->nxp_pinctrl,
					   chip->nxp_cc2_sleep_state);
		if (ret < 0)
			dev_err(chip->dev,
				"%s - failed to config cc2 sleep, ret=%d\n",
				__func__, ret);

		/* Power off redriver ic */
		enable_vdd(chip, false);
	}

	if (ret < 0)
		goto done;

	dev_info(chip->dev, "%s - state := %s, orientation := %s\n",
		 __func__, chip->ptn_active ? "active" : "sleep",
		 get_orientation_string(cc_orientation));
done:
	mutex_unlock(&chip->lock);
}

static int psy_changed(struct notifier_block *nb, unsigned long evt, void *ptr)
{
	struct ptn36241g *chip;

	chip = container_of(nb, struct ptn36241g, psy_nb);

	if (ptr != chip->usb_psy || evt != PSY_EVENT_PROP_CHANGED)
		return 0;

	schedule_work(&chip->psy_changed_handler_work);

	return 0;
}

void set_redriver_status(void)
{
	return;
}

static int ptn36241g_probe(struct platform_device *pdev)
{
	int ret = 0;
	struct ptn36241g *chip;
	struct power_supply	*usb_psy;
	struct pinctrl *pinctrl;
	struct pinctrl_state *nxp_cc1_active_state;
	struct pinctrl_state *nxp_cc1_sleep_state;
	struct pinctrl_state *nxp_cc2_active_state;
	struct pinctrl_state *nxp_cc2_sleep_state;
	bool ptn_support = false;

	usb_psy = power_supply_get_by_name("usb");
	if (!usb_psy) {
		dev_err(&pdev->dev,
			"%s - cannot get usb power supply, deferring probe\n",
			__func__);
		return -EPROBE_DEFER;
	}

	pinctrl = devm_pinctrl_get(&pdev->dev);
	if (IS_ERR(pinctrl)) {
		ret = PTR_ERR(pinctrl);
		dev_err(&pdev->dev, "failed to get nxp pinctrl, ret=%d\n", ret);
//		return ret;
		ret = 0;
		goto init_chip;
	}
	else
		ptn_support = true;

#if fcC1_C2_SEL == 0
	nxp_cc1_active_state = pinctrl_lookup_state(pinctrl,
						    "nxp_cc1_active-HH");
#elif fcC1_C2_SEL == 1
    nxp_cc1_active_state = pinctrl_lookup_state(pinctrl, "nxp_cc1_active-HZ");
//    dev_info(&pdev->dev, "set nxp_cc1_active_state with HZ\n");
#endif
	if (IS_ERR(nxp_cc1_active_state)) {
		ret = PTR_ERR(nxp_cc1_active_state);
		dev_err(&pdev->dev,
			"failed to get nxp_cc1_active_state, ret=%d. Possibly not XD board, skip XD ptn36241g-specificed settings\n", ret);
//		return ret;
		ret = 0;
		goto init_chip;
	}
	else
		ptn_support = true;

	nxp_cc1_sleep_state = pinctrl_lookup_state(pinctrl,
						   "nxp_cc1_sleep-LL");
	if (IS_ERR(nxp_cc1_sleep_state)) {
		ret = PTR_ERR(nxp_cc1_sleep_state);
		dev_err(&pdev->dev,
			"failed to get nxp_cc1_sleep_state, ret=%d\n", ret);
		return ret;
	}

#if fcC1_C2_SEL == 0
	nxp_cc2_active_state = pinctrl_lookup_state(pinctrl,
						    "nxp_cc2_active-HH");
#elif fcC1_C2_SEL == 1
    nxp_cc2_active_state = pinctrl_lookup_state(pinctrl, "nxp_cc2_active-HZ");
//    dev_info(&pdev->dev, "set nxp_cc2_active_state with HZ\n");
#endif
	if (IS_ERR(nxp_cc2_active_state)) {
		ret = PTR_ERR(nxp_cc2_active_state);
		dev_err(&pdev->dev,
			"failed to get nxp_cc2_active_state, ret=%d\n", ret);
		return ret;
	}

	nxp_cc2_sleep_state = pinctrl_lookup_state(pinctrl,
						   "nxp_cc2_sleep-LL");
	if (IS_ERR(nxp_cc2_sleep_state)) {
		ret = PTR_ERR(nxp_cc2_sleep_state);
		dev_err(&pdev->dev,
			"failed to get nxp_cc2_sleep_state, ret=%d\n", ret);
		return ret;
	}

init_chip:
	chip = devm_kzalloc(&pdev->dev, sizeof(*chip), GFP_KERNEL);
	if (!chip)
		return -ENOMEM;

	chip->dev = &pdev->dev;

	vConfigExtraGpio(chip, &pdev->dev);

	/* Initial power off redriver ic */
    Init_LDO_3V3(chip);
	enable_vdd(chip, false);

	if (!ptn_support)
		goto done_probe;

	chip->nxp_pinctrl = pinctrl;
	chip->nxp_cc1_active_state = nxp_cc1_active_state;
	chip->nxp_cc1_sleep_state = nxp_cc1_sleep_state;
	chip->nxp_cc2_active_state = nxp_cc2_active_state;
	chip->nxp_cc2_sleep_state = nxp_cc2_sleep_state;
	chip->ptn_active = false;
	mutex_init(&chip->lock);

	INIT_WORK(&chip->psy_changed_handler_work, psy_changed_handler);

	chip->usb_psy = usb_psy;

	/* Initial configuration for cc1/cc2 pin state */
	ret = pinctrl_select_state(chip->nxp_pinctrl,
				   chip->nxp_cc1_sleep_state);
	if (ret < 0) {
		dev_err(chip->dev,
			"%s - failed to config cc1 sleep, ret=%d\n",
			__func__, ret);
		return ret;
	}
	ret = pinctrl_select_state(chip->nxp_pinctrl,
				   chip->nxp_cc2_sleep_state);
	if (ret < 0) {
		dev_err(chip->dev,
			"%s - failed to config cc2 sleep, ret=%d\n",
			__func__, ret);
		return ret;
	}

	/* Initial Redriver state */
	psy_changed(&chip->psy_nb, PSY_EVENT_PROP_CHANGED, chip->usb_psy);

	chip->psy_nb.notifier_call = psy_changed;
	ret = power_supply_reg_notifier(&chip->psy_nb);
	if (ret < 0) {
		dev_err(&pdev->dev,
			"%s - cannot register notifier, ret=%d\n",
			__func__, ret);
		return ret;
	}

done_probe:
	dev_info(&pdev->dev, "probing PTN36241G driver done\n");

	return ret;
}

static int ptn36241g_remove(struct platform_device *pdev)
{
	dev_info(&pdev->dev,
		 "%s - remove ptn36241g driver\n", __func__);
	return 0;
}

static void ptn36241g_shutdown(struct platform_device *pdev)
{
	dev_info(&pdev->dev,
		 "%s - shutdown ptn36241g\n", __func__);
}

static const struct of_device_id ptn36241g_match_table[] = {
	{.compatible = "nxp,ptn36241g"},
	{},
};

static struct platform_driver ptn36241g_driver = {
	.driver = {
		.name		= "nxp,ptn36241g",
		.owner		= THIS_MODULE,
		.of_match_table = ptn36241g_match_table,
	},
	.probe		= ptn36241g_probe,
	.remove		= ptn36241g_remove,
	.shutdown	= ptn36241g_shutdown,
};
module_platform_driver(ptn36241g_driver);

