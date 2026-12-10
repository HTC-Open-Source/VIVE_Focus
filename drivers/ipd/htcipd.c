/* Copyright (c) 2016-2017 The Linux Foundation. All rights reserved.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 and
 * only version 2 as published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */

#include <linux/device.h>
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/regmap.h>
#include <linux/power_supply.h>
#include <linux/interrupt.h>
#include <linux/of.h>
#include <linux/of_irq.h>
#include <linux/qpnp/qpnp-revid.h>
#include <linux/qpnp/qpnp-adc.h>
#include <linux/pmic-voter.h>
#include <linux/regulator/driver.h>
#include <linux/regulator/of_regulator.h>
#include <linux/regulator/machine.h>
#include <linux/input.h>

struct ipd_cali_data{
	unsigned int	ipd_lv0;
	unsigned int	ipd_lv1;
	unsigned int	ipd_lv2;
	unsigned int	ipd_lv3;
	unsigned int	ipd_lv4;
	unsigned int	ipd_lv5;
	unsigned int	ipd_lv6;
	unsigned int	ipd_lv7;
	unsigned int	ipd_lv8;
	unsigned int	ipd_lv9;
	unsigned int	ipd_lv10;
	unsigned int	ipd_lv11;
	bool	cali_data_valid;
};

struct htcipd {
	unsigned int		vadc_ipd_channel ;
	struct device		*dev;
	struct class		ipd_class;
	struct qpnp_vadc_chip	*vadc_ipd;
	struct regulator *ipd1v8;
	struct delayed_work ipd_work;
	struct workqueue_struct *workqueue;
	struct ipd_cali_data ipd_cali_data;
	//struct completion ipd_value_changed;
};

enum {
	IPD = 0,
	IPD_RAW=1,
	IPD_CALI=2,
	IPD_TRACKER=3,
	IPD_TIME=4,
};

static struct input_dev *ipd_input_dev;
static int ipd_period_ms = 1000;
static const int ipd_table[6] = {
        740, 713, 686,
        659, 632, 605
        };

static const int ipd_default_table[7] = {
        0, 300000, 600000, 900000,
        1200000, 1500000, 1800000
        };

static const int ipd_default_table_3_level[4] = {
        0, 600000, 1200000, 1800000
	};

static const int ipd_criteria_table[12][2] = {
	{0, 600000}, /*74mm*/
	{80000, 400000}, /*71.3mm*/
	{300000, 900000}, /*68.6mm*/
	{600000, 1300000}, /*65.9mm*/
	{800000, 1500000}, /*63.2mm*/
	{1200000, 1800000}, /*60.5mm*/
	{900000, 1600000}, /*63.2mm*/
	{700000, 1400000}, /*65.9mm*/
	{500000, 1000000}, /*68.6mm*/
	{100000, 700000}, /*71.3mm*/
	{0, 0}, /*74mm, not used*/
	{1200000, 1800000} /*60.5mm*/
	};



#if 0 //6 -level
static int ipd_cali_table[7]={0};
static int ipd_cali_table_reverse[7]={0};
static int htcipd_direction=0;
static int htcipd_reverse_offset=0;
static int htc_ipd_still=0;
#else
static int ipd_cali_table_3_level[4]={0};
#endif

#define CALIBRATION_DATA_PATH "/calibration_data"
#define IPD_CALI_DATA "ipd_cali_data"
#define IPD_CALI_DATA_SIZE 48
#define htcipd_tracker_size 10
#define htcipd_direction_forward 1
#define htcipd_direction_reversed 0
#define htcipd_move_threshold 7000
#define htc_ipd_level_1 1
#define htc_ipd_level_2 2
#define htc_ipd_level_3 3

int ipd_value_last = 0;
int ipd_distance_last = 0;
int htcipd_tracker[htcipd_tracker_size][3]={{0}};
int htcipd_tracker_index=0;
int htcipd_first_ipd_read=1;

#if 0
static int htcipd_check_direction(int ADC_RAW)
{
	htcipd_reverse_offset=0;
	htc_ipd_still=0;
	if((ADC_RAW-htcipd_tracker[(htcipd_tracker_index+9)%10][0])>htcipd_move_threshold)
	{
		htcipd_direction=htcipd_direction_forward; //L0->L5, ipd_cali_table[]
		//Check if need to offset
		if((ADC_RAW-htcipd_tracker[(htcipd_tracker_index+9)%10][0])<100000)
		{
			htcipd_reverse_offset=1;
		}
	}
	else if((htcipd_tracker[(htcipd_tracker_index+9)%10][0]-ADC_RAW)>htcipd_move_threshold)
	{
		htcipd_direction=htcipd_direction_reversed; //L5->L0, ipd_cali_table_reverse[]
		//Check if need to offset
		if((htcipd_tracker[(htcipd_tracker_index+9)%10][0]-ADC_RAW)<100000)
		{
			htcipd_reverse_offset=1;
		}
	}
	else
	{
		htc_ipd_still = 1; //Keep ipd distance as last one
		return htcipd_direction;
	}

	return htcipd_direction;
}
#endif

#if 0 // 6-level
static int htcipd_mapping(struct htcipd *chip, int ADC_RAW)
{
	int ipd_distance = ipd_table[2];
	int htcipd_direction=0;

	htcipd_direction = htcipd_check_direction(ADC_RAW);

	if(chip->ipd_cali_data.cali_data_valid){
		if(htcipd_direction==htcipd_direction_forward){
			if(htcipd_reverse_offset){
				if(htcipd_tracker[(htcipd_tracker_index+9)%10][1]==ipd_table[0]){
					ipd_distance = ipd_table[1];
				}
				if(htcipd_tracker[(htcipd_tracker_index+9)%10][1]==ipd_table[1]){
					ipd_distance = ipd_table[2];
				}
				if(htcipd_tracker[(htcipd_tracker_index+9)%10][1]==ipd_table[2]){
					ipd_distance = ipd_table[3];
				}
				if(htcipd_tracker[(htcipd_tracker_index+9)%10][1]==ipd_table[3]){
					ipd_distance = ipd_table[4];
				}
				if(htcipd_tracker[(htcipd_tracker_index+9)%10][1]==ipd_table[4]){
					ipd_distance = ipd_table[5];
				}
				if(htcipd_tracker[(htcipd_tracker_index+9)%10][1]==ipd_table[5]){
					ipd_distance = ipd_table[5];
				}
			}else{
		if ((ipd_cali_table[0]< ADC_RAW)&&(ADC_RAW<=ipd_cali_table[1])){
			ipd_distance = ipd_table[0];
		}
		if ((ipd_cali_table[1]< ADC_RAW)&&(ADC_RAW<=ipd_cali_table[2])){
			ipd_distance = ipd_table[1];
		}
		if ((ipd_cali_table[2]< ADC_RAW)&&(ADC_RAW<=ipd_cali_table[3])){
			ipd_distance = ipd_table[2];
		}
		if ((ipd_cali_table[3]< ADC_RAW)&&(ADC_RAW<=ipd_cali_table[4])){
			ipd_distance = ipd_table[3];
		}
		if ((ipd_cali_table[4]< ADC_RAW)&&(ADC_RAW<=ipd_cali_table[5])){
			ipd_distance = ipd_table[4];
		}
		if ((ipd_cali_table[5]< ADC_RAW)&&(ADC_RAW<=ipd_cali_table[6])){
			ipd_distance = ipd_table[5];
		}
			}
		}
		else if(htcipd_direction==htcipd_direction_reversed){
			if(htcipd_reverse_offset){
				if(htcipd_tracker[(htcipd_tracker_index+9)%10][1]==ipd_table[0]){
					ipd_distance = ipd_table[0];
				}
				if(htcipd_tracker[(htcipd_tracker_index+9)%10][1]==ipd_table[1]){
					ipd_distance = ipd_table[0];
				}
				if(htcipd_tracker[(htcipd_tracker_index+9)%10][1]==ipd_table[2]){
					ipd_distance = ipd_table[1];
				}
				if(htcipd_tracker[(htcipd_tracker_index+9)%10][1]==ipd_table[3]){
					ipd_distance = ipd_table[2];
				}
				if(htcipd_tracker[(htcipd_tracker_index+9)%10][1]==ipd_table[4]){
					ipd_distance = ipd_table[3];
				}
				if(htcipd_tracker[(htcipd_tracker_index+9)%10][1]==ipd_table[5]){
					ipd_distance = ipd_table[4];
				}
			}else{
				if ((ipd_cali_table_reverse[0]< ADC_RAW)&&(ADC_RAW<=ipd_cali_table_reverse[1])){
					ipd_distance = ipd_table[0];
				}
				if ((ipd_cali_table_reverse[1]< ADC_RAW)&&(ADC_RAW<=ipd_cali_table_reverse[2])){
					ipd_distance = ipd_table[1];
				}
				if ((ipd_cali_table_reverse[2]< ADC_RAW)&&(ADC_RAW<=ipd_cali_table_reverse[3])){
					ipd_distance = ipd_table[2];
				}
				if ((ipd_cali_table_reverse[3]< ADC_RAW)&&(ADC_RAW<=ipd_cali_table_reverse[4])){
					ipd_distance = ipd_table[3];
				}
				if ((ipd_cali_table_reverse[4]< ADC_RAW)&&(ADC_RAW<=ipd_cali_table_reverse[5])){
					ipd_distance = ipd_table[4];
				}
				if ((ipd_cali_table_reverse[5]< ADC_RAW)&&(ADC_RAW<=ipd_cali_table_reverse[6])){
					ipd_distance = ipd_table[5];
				}
			}
		}
		else if(htc_ipd_still == 1) //Keep same ipd distance
		{
			ipd_distance = htcipd_tracker[(htcipd_tracker_index+9)%10][1];
		}
	}else{
		if ((ipd_default_table[0]< ADC_RAW)&&(ADC_RAW<=ipd_default_table[1])){
			ipd_distance = ipd_table[0];
		}
		if ((ipd_default_table[1]< ADC_RAW)&&(ADC_RAW<=ipd_default_table[2])){
			ipd_distance = ipd_table[1];
		}
		if ((ipd_default_table[2]< ADC_RAW)&&(ADC_RAW<=ipd_default_table[3])){
			ipd_distance = ipd_table[2];
		}
		if ((ipd_default_table[3]< ADC_RAW)&&(ADC_RAW<=ipd_default_table[4])){
			ipd_distance = ipd_table[3];
		}
		if ((ipd_default_table[4]< ADC_RAW)&&(ADC_RAW<=ipd_default_table[5])){
			ipd_distance = ipd_table[4];
		}
		if ((ipd_default_table[5]< ADC_RAW)&&(ADC_RAW<=ipd_default_table[6])){
			ipd_distance = ipd_table[5];
		}
	}
	return ipd_distance;
}
#else // 3-level
static int htcipd_mapping(struct htcipd *chip, int ADC_RAW)
{
	int ipd_distance = ipd_table[3];

	if(chip->ipd_cali_data.cali_data_valid){
		if ((ipd_cali_table_3_level[0]< ADC_RAW)&&(ADC_RAW<=ipd_cali_table_3_level[1])){
			ipd_distance = ipd_table[0];
		}
		if ((ipd_cali_table_3_level[1]< ADC_RAW)&&(ADC_RAW<=ipd_cali_table_3_level[2])){
			ipd_distance = ipd_table[3];
		}
		if ((ipd_cali_table_3_level[2]< ADC_RAW)&&(ADC_RAW<=ipd_cali_table_3_level[3])){
			ipd_distance = ipd_table[5];
		}
	}else{
		if ((ipd_default_table_3_level[0]< ADC_RAW)&&(ADC_RAW<=ipd_default_table_3_level[1])){
			ipd_distance = ipd_table[0];
		}
		if ((ipd_default_table_3_level[1]< ADC_RAW)&&(ADC_RAW<=ipd_default_table_3_level[2])){
			ipd_distance = ipd_table[3];
		}
		if ((ipd_default_table_3_level[2]< ADC_RAW)&&(ADC_RAW<=ipd_default_table_3_level[3])){
			ipd_distance = ipd_table[5];
		}
	}
	return ipd_distance;
}
#endif

static ssize_t ipd_show(struct class *c, struct class_attribute *attr,
			char *buf)
{
	struct htcipd *chip = container_of(c, struct htcipd, ipd_class);

	struct qpnp_vadc_result results;
	int rc = 0;

	//wait_for_completion(&chip->ipd_value_changed);

	//pr_err("ipd_show called\n");

	if (chip->vadc_ipd_channel == VADC_REFRESH_MAX_NUM)
		return -EINVAL;

	if (!chip->vadc_ipd ||
	    (IS_ERR(chip->vadc_ipd) && PTR_ERR(chip->vadc_ipd) == -EPROBE_DEFER))
	           chip->vadc_ipd = qpnp_get_vadc(chip->dev, "ipd");

	if (IS_ERR(chip->vadc_ipd)) {
		rc = PTR_ERR(chip->vadc_ipd);
	           dev_err(chip->dev, "Failed to get vadc_ipd: %d\n", rc);
	 } else {
		rc = qpnp_vadc_read(chip->vadc_ipd, chip->vadc_ipd_channel,
				    &results);
                  if (rc)
		             dev_err(chip->dev, "Unable to read IPD: %d\n", rc);
                  else
			      return snprintf(buf, PAGE_SIZE, "%d\n", htcipd_mapping(chip, (int)results.physical));
       }
	   return rc;
}

static ssize_t ipd_raw_show(struct class *c, struct class_attribute *attr,
			char *buf)
{
	struct htcipd *chip = container_of(c, struct htcipd, ipd_class);

	struct qpnp_vadc_result results;
	int rc = 0;

	if (chip->vadc_ipd_channel == VADC_REFRESH_MAX_NUM)
		return -EINVAL;

	if (!chip->vadc_ipd ||
	    (IS_ERR(chip->vadc_ipd) && PTR_ERR(chip->vadc_ipd) == -EPROBE_DEFER))
	           chip->vadc_ipd = qpnp_get_vadc(chip->dev, "ipd");

	if (IS_ERR(chip->vadc_ipd)) {
		rc = PTR_ERR(chip->vadc_ipd);
	           dev_err(chip->dev, "Failed to get vadc_ipd: %d\n", rc);
	 } else {
		rc = qpnp_vadc_read(chip->vadc_ipd, chip->vadc_ipd_channel,
				    &results);
                  if (rc)
		             dev_err(chip->dev, "Unable to read IPD: %d\n", rc);
                  else
			      return snprintf(buf, PAGE_SIZE, "0x%x\n", (int)results.physical);
       }
	   return rc;
}

#if 0 // 6 -level
static ssize_t ipd_cali_show(struct class *c, struct class_attribute *attr,
			char *buf)
{
	struct htcipd *chip = container_of(c, struct htcipd, ipd_class);

	return snprintf(buf, PAGE_SIZE, "0x%x 0x%x 0x%x 0x%x 0x%x 0x%x\n0x%x 0x%x 0x%x 0x%x 0x%x 0x%x\n%d %d %d %d %d %d %d\n%d %d %d %d %d %d %d\n",
		chip->ipd_cali_data.ipd_lv0, chip->ipd_cali_data.ipd_lv1, chip->ipd_cali_data.ipd_lv2,
		chip->ipd_cali_data.ipd_lv3, chip->ipd_cali_data.ipd_lv4, chip->ipd_cali_data.ipd_lv5,
		chip->ipd_cali_data.ipd_lv6, chip->ipd_cali_data.ipd_lv7, chip->ipd_cali_data.ipd_lv8,
		chip->ipd_cali_data.ipd_lv9, chip->ipd_cali_data.ipd_lv10, chip->ipd_cali_data.ipd_lv11,
		(int)ipd_cali_table[0], (int)ipd_cali_table[1], (int)ipd_cali_table[2], (int)ipd_cali_table[3],
		(int)ipd_cali_table[4], (int)ipd_cali_table[5], (int)ipd_cali_table[6], (int)ipd_cali_table_reverse[0],
		(int)ipd_cali_table_reverse[1], (int)ipd_cali_table_reverse[2], (int)ipd_cali_table_reverse[3], (int)ipd_cali_table_reverse[4],
		(int)ipd_cali_table_reverse[5], (int)ipd_cali_table_reverse[6]);

}
#else
static ssize_t ipd_cali_show(struct class *c, struct class_attribute *attr,
			char *buf)
{
	struct htcipd *chip = container_of(c, struct htcipd, ipd_class);

	return snprintf(buf, PAGE_SIZE, "0x%x 0x%x 0x%x 0x%x 0x%x 0x%x\n0x%x 0x%x 0x%x 0x%x 0x%x 0x%x\n%d %d %d %d\n",
		chip->ipd_cali_data.ipd_lv0, chip->ipd_cali_data.ipd_lv1, chip->ipd_cali_data.ipd_lv2,
		chip->ipd_cali_data.ipd_lv3, chip->ipd_cali_data.ipd_lv4, chip->ipd_cali_data.ipd_lv5,
		chip->ipd_cali_data.ipd_lv6, chip->ipd_cali_data.ipd_lv7, chip->ipd_cali_data.ipd_lv8,
		chip->ipd_cali_data.ipd_lv9, chip->ipd_cali_data.ipd_lv10, chip->ipd_cali_data.ipd_lv11,
		(int)ipd_cali_table_3_level[0], (int)ipd_cali_table_3_level[1], (int)ipd_cali_table_3_level[2], (int)ipd_cali_table_3_level[3]);

}
#endif

static ssize_t ipd_tracker_show(struct class *c, struct class_attribute *attr,
			char *buf)
{
#if 0 //Debug
	pr_err("%s: index: 0%d, %d %d %d %d %d %d %d %d %d %d\n", __func__, htcipd_tracker_index-1, htcipd_tracker[(htcipd_tracker_index-1)%10],
		htcipd_tracker[(htcipd_tracker_index+8)%htcipd_tracker_size], htcipd_tracker[(htcipd_tracker_index+7)%htcipd_tracker_size],
		htcipd_tracker[(htcipd_tracker_index+6)%htcipd_tracker_size], htcipd_tracker[(htcipd_tracker_index+5)%htcipd_tracker_size],
		htcipd_tracker[(htcipd_tracker_index+4)%htcipd_tracker_size], htcipd_tracker[(htcipd_tracker_index+3)%htcipd_tracker_size],
		htcipd_tracker[(htcipd_tracker_index+2)%htcipd_tracker_size], htcipd_tracker[(htcipd_tracker_index+1)%htcipd_tracker_size],
		htcipd_tracker[(htcipd_tracker_index)%htcipd_tracker_size]);
#endif
#if 0
	return snprintf(buf, PAGE_SIZE, "%d %d %d %d %d %d %d %d %d %d\n", htcipd_tracker[(htcipd_tracker_index+9)%10][0],
		htcipd_tracker[(htcipd_tracker_index+8)%htcipd_tracker_size][0], htcipd_tracker[(htcipd_tracker_index+7)%htcipd_tracker_size][0],
		htcipd_tracker[(htcipd_tracker_index+6)%htcipd_tracker_size][0], htcipd_tracker[(htcipd_tracker_index+5)%htcipd_tracker_size][0],
		htcipd_tracker[(htcipd_tracker_index+4)%htcipd_tracker_size][0], htcipd_tracker[(htcipd_tracker_index+3)%htcipd_tracker_size][0],
		htcipd_tracker[(htcipd_tracker_index+2)%htcipd_tracker_size][0], htcipd_tracker[(htcipd_tracker_index+1)%htcipd_tracker_size][0],
		htcipd_tracker[(htcipd_tracker_index)%htcipd_tracker_size][0]
		);
#else
	return snprintf(buf, PAGE_SIZE, "[%d %d %d] [%d %d %d] [%d %d %d] [%d %d %d] [%d %d %d]\n[%d %d %d] [%d %d %d] [%d %d %d] [%d %d %d] [%d %d %d]\n", 
		htcipd_tracker[(htcipd_tracker_index+9)%htcipd_tracker_size][0],htcipd_tracker[(htcipd_tracker_index+9)%htcipd_tracker_size][1],htcipd_tracker[(htcipd_tracker_index+9)%htcipd_tracker_size][2],
		htcipd_tracker[(htcipd_tracker_index+8)%htcipd_tracker_size][0],htcipd_tracker[(htcipd_tracker_index+8)%htcipd_tracker_size][1],htcipd_tracker[(htcipd_tracker_index+8)%htcipd_tracker_size][2],
		htcipd_tracker[(htcipd_tracker_index+7)%htcipd_tracker_size][0],htcipd_tracker[(htcipd_tracker_index+7)%htcipd_tracker_size][1],htcipd_tracker[(htcipd_tracker_index+7)%htcipd_tracker_size][2],
		htcipd_tracker[(htcipd_tracker_index+6)%htcipd_tracker_size][0],htcipd_tracker[(htcipd_tracker_index+6)%htcipd_tracker_size][1],htcipd_tracker[(htcipd_tracker_index+6)%htcipd_tracker_size][2],
		htcipd_tracker[(htcipd_tracker_index+5)%htcipd_tracker_size][0],htcipd_tracker[(htcipd_tracker_index+5)%htcipd_tracker_size][1],htcipd_tracker[(htcipd_tracker_index+5)%htcipd_tracker_size][2],
		htcipd_tracker[(htcipd_tracker_index+4)%htcipd_tracker_size][0],htcipd_tracker[(htcipd_tracker_index+4)%htcipd_tracker_size][1],htcipd_tracker[(htcipd_tracker_index+4)%htcipd_tracker_size][2],
		htcipd_tracker[(htcipd_tracker_index+3)%htcipd_tracker_size][0],htcipd_tracker[(htcipd_tracker_index+3)%htcipd_tracker_size][1],htcipd_tracker[(htcipd_tracker_index+3)%htcipd_tracker_size][2],
		htcipd_tracker[(htcipd_tracker_index+2)%htcipd_tracker_size][0],htcipd_tracker[(htcipd_tracker_index+2)%htcipd_tracker_size][1],htcipd_tracker[(htcipd_tracker_index+2)%htcipd_tracker_size][2],
		htcipd_tracker[(htcipd_tracker_index+1)%htcipd_tracker_size][0],htcipd_tracker[(htcipd_tracker_index+1)%htcipd_tracker_size][1],htcipd_tracker[(htcipd_tracker_index+1)%htcipd_tracker_size][2],
		htcipd_tracker[(htcipd_tracker_index)%htcipd_tracker_size][0],htcipd_tracker[(htcipd_tracker_index)%htcipd_tracker_size][1],htcipd_tracker[(htcipd_tracker_index)%htcipd_tracker_size][2]
		);
#endif
}

static ssize_t ipd_time_show(struct class *c, struct class_attribute *attr,
			char *buf)
{
	pr_err("ipd_time_show called\n");
	return snprintf(buf, PAGE_SIZE, "%d\n", (int)ipd_period_ms);
}

static ssize_t ipd_time_store(struct class *c, struct class_attribute *attr,
		       const char *ubuf, size_t count)
{
	unsigned long val;
	pr_err("ipd_time_store called\n");
	if (kstrtoul(ubuf, 0, &val))
		return -EINVAL;
	pr_err("ipd_time_store : %d\n", (int)val);
	if (val < 300 || val > 1000) {
		pr_err("Out of Range : %d \n", (int)val);
		return -ERANGE;
	}else
		ipd_period_ms = val;

	return count;
}

#if 0 // 6-level
static bool htcipd_is_cali_data_valid(struct ipd_cali_data *cali_data)
{
	cali_data->cali_data_valid = false;

	if(((ipd_criteria_table[0][0]<=cali_data->ipd_lv0)&&(cali_data->ipd_lv0<=ipd_criteria_table[0][1]))&&
		((ipd_criteria_table[1][0]<=cali_data->ipd_lv1)&&(cali_data->ipd_lv1<=ipd_criteria_table[1][1]))&&
		((ipd_criteria_table[2][0]<=cali_data->ipd_lv2)&&(cali_data->ipd_lv2<=ipd_criteria_table[2][1]))&&
		((ipd_criteria_table[3][0]<=cali_data->ipd_lv3)&&(cali_data->ipd_lv3<=ipd_criteria_table[3][1]))&&
		((ipd_criteria_table[4][0]<=cali_data->ipd_lv4)&&(cali_data->ipd_lv4<=ipd_criteria_table[4][1]))&&
		((ipd_criteria_table[5][0]<=cali_data->ipd_lv5)&&(cali_data->ipd_lv5<=ipd_criteria_table[5][1]))){
			cali_data->cali_data_valid = true;
			ipd_cali_table[0]=ipd_default_table[0];
			ipd_cali_table[1]= (cali_data->ipd_lv0 + cali_data->ipd_lv1)/2;
			ipd_cali_table[2]= (cali_data->ipd_lv1 + cali_data->ipd_lv2)/2;
			ipd_cali_table[3]= (cali_data->ipd_lv2 + cali_data->ipd_lv3)/2;
			ipd_cali_table[4]= (cali_data->ipd_lv3 + cali_data->ipd_lv4)/2;
			ipd_cali_table[5]= (cali_data->ipd_lv4 + cali_data->ipd_lv5)/2;
			ipd_cali_table[6]= ipd_default_table[6];
			pr_info("%s:htcipd_is_cali_data_valid = 0x%d  \n", __func__, cali_data->cali_data_valid);

			if(((ipd_criteria_table[6][0]<=cali_data->ipd_lv6)&&(cali_data->ipd_lv6<=ipd_criteria_table[6][1]))&&
				((ipd_criteria_table[7][0]<=cali_data->ipd_lv7)&&(cali_data->ipd_lv7<=ipd_criteria_table[7][1]))&&
				((ipd_criteria_table[8][0]<=cali_data->ipd_lv8)&&(cali_data->ipd_lv8<=ipd_criteria_table[8][1]))&&
				((ipd_criteria_table[9][0]<=cali_data->ipd_lv9)&&(cali_data->ipd_lv9<=ipd_criteria_table[9][1]))&&
				((ipd_criteria_table[11][0]<=cali_data->ipd_lv11)&&(cali_data->ipd_lv11<=ipd_criteria_table[11][1]))){
					ipd_cali_table_reverse[0]=ipd_default_table[0];
					ipd_cali_table_reverse[1]= (cali_data->ipd_lv0 + cali_data->ipd_lv9)/2;
					ipd_cali_table_reverse[2]= (cali_data->ipd_lv9 + cali_data->ipd_lv8)/2;
					ipd_cali_table_reverse[3]= (cali_data->ipd_lv8 + cali_data->ipd_lv7)/2;
					ipd_cali_table_reverse[4]= (cali_data->ipd_lv7 + cali_data->ipd_lv6)/2;
					ipd_cali_table_reverse[5]= (cali_data->ipd_lv6 + cali_data->ipd_lv11)/2;
					ipd_cali_table_reverse[6]= ipd_default_table[6];
			}else{
				pr_info("%s:No htcipd_reversed_cali_data \n", __func__);
				ipd_cali_table_reverse[0]=ipd_default_table[0];
				ipd_cali_table_reverse[1]= (cali_data->ipd_lv0 + cali_data->ipd_lv1)/2;
				ipd_cali_table_reverse[2]= (cali_data->ipd_lv1 + cali_data->ipd_lv2)/2;
				ipd_cali_table_reverse[3]= (cali_data->ipd_lv2 + cali_data->ipd_lv3)/2;
				ipd_cali_table_reverse[4]= (cali_data->ipd_lv3 + cali_data->ipd_lv4)/2;
				ipd_cali_table_reverse[5]= (cali_data->ipd_lv4 + cali_data->ipd_lv5)/2;
				ipd_cali_table_reverse[6]= ipd_default_table[6];
			}
			return true;
	}else
		return false;
}
#else // 3-level
static bool htcipd_is_cali_data_valid(struct ipd_cali_data *cali_data)
{
	cali_data->cali_data_valid = false;

	if(((ipd_criteria_table[0][0]<=cali_data->ipd_lv0)&&(cali_data->ipd_lv0<=ipd_criteria_table[0][1]))&&
		((ipd_criteria_table[5][0]<=cali_data->ipd_lv5)&&(cali_data->ipd_lv5<=ipd_criteria_table[5][1]))){
			cali_data->cali_data_valid = true;
			ipd_cali_table_3_level[0]=ipd_default_table[0];
			ipd_cali_table_3_level[1]= (ipd_default_table[0]+((cali_data->ipd_lv0 + cali_data->ipd_lv5)/2))/2;
			ipd_cali_table_3_level[2]= (ipd_default_table[6]+((cali_data->ipd_lv0 + cali_data->ipd_lv5)/2))/2;
			ipd_cali_table_3_level[3]= ipd_default_table[6];
			pr_info("%s:htcipd_is_cali_data_valid = 0x%d  \n", __func__, cali_data->cali_data_valid);
			return true;
	}else
		return false;
}
#endif

static void htcipd_parse_calibration_data(struct ipd_cali_data *cali_data)
{
	struct device_node *ipd_cali_offset;
	char *ipd_cali_data = NULL;
	int ipd_cali_size = 0;
	cali_data->cali_data_valid = false;

	pr_info("%s: start\n", __func__);
	ipd_cali_offset = of_find_node_by_path(CALIBRATION_DATA_PATH);
	if (ipd_cali_offset) {
		ipd_cali_data = (char *) of_get_property(ipd_cali_offset,
				IPD_CALI_DATA, &ipd_cali_size);
		pr_info("%s: ipd_cali_size = %d\n", __func__, ipd_cali_size);

		if (ipd_cali_data && (ipd_cali_size >= IPD_CALI_DATA_SIZE)) {
			int i;
			unsigned int tmp[IPD_CALI_DATA_SIZE/4];
			for (i = 0; i < IPD_CALI_DATA_SIZE/4; i++) {
				tmp[i] = (ipd_cali_data[4*i]<<24) +
					(ipd_cali_data[4*i+1] << 16) +
					(ipd_cali_data[4*i+2] << 8) +
					(ipd_cali_data[4*i+3]);
				pr_info("%s: ipd_cali_data[%d] = 0x%x, %d\n", __func__, i, tmp[i], tmp[i]);
			}

			cali_data->ipd_lv0= tmp[0];
			cali_data->ipd_lv1= tmp[1];
			cali_data->ipd_lv2= tmp[2];
			cali_data->ipd_lv3= tmp[3];
			cali_data->ipd_lv4= tmp[4];
			cali_data->ipd_lv5= tmp[5];
			cali_data->ipd_lv6= tmp[6];
			cali_data->ipd_lv7= tmp[7];
			cali_data->ipd_lv8= tmp[8];
			cali_data->ipd_lv9= tmp[9];
			cali_data->ipd_lv10= tmp[10];
			cali_data->ipd_lv11= tmp[11];

			if(htcipd_is_cali_data_valid(cali_data)){
				pr_info("%s:cali_data_valid = 0x%d  \n", __func__, cali_data->cali_data_valid);
			}
			else
				pr_info("%s:cali_data_valid = 0x%d  \n", __func__, cali_data->cali_data_valid);
		} else
			pr_info("%s: ipd_cali data less\n", __func__);
	} else
		pr_info("%s: No ipd_cali data\n", __func__);
}

static int htcipd_parse_dt(struct htcipd *chip)
{
	struct device_node *node = chip->dev->of_node;
	int rc;
	//pr_err("htcipd_parse_dt +++\n");
	if (!node) {
		pr_err("device tree node missing\n");
		return -EINVAL;
	}

	rc = of_property_read_u32(node, "qcom,ipd-channel",
				  &chip->vadc_ipd_channel);
	if (rc < 0)
		chip->vadc_ipd_channel = VADC_REFRESH_MAX_NUM;

        chip->ipd1v8 = devm_regulator_get(chip->dev, "ipd1v8");
	if (IS_ERR(chip->ipd1v8)) {
		rc = PTR_ERR(chip->ipd1v8);
		pr_err("%s : Regulator get failed ipd18 rc=%d\n",
		       __func__, rc);
		chip->ipd1v8 = NULL;
		return rc;
	}

	htcipd_parse_calibration_data(&chip->ipd_cali_data);
	return 0;
}

static int htcipd_hw_init(struct htcipd *chip)
{
	int rc;
	//pr_err("%s:Enable LDO 18\n", __func__);
	rc = regulator_enable(chip->ipd1v8);
	if (rc) {
		pr_err("%s: Ldo 18 enable failed\n", __func__);
		return rc;
	}

	return 0;
}

static struct class_attribute ipd_attributes[] = {
	[IPD]			= __ATTR_RO(ipd),
	[IPD_RAW]			= __ATTR_RO(ipd_raw),
	[IPD_CALI]			= __ATTR_RO(ipd_cali),
	[IPD_TRACKER]			= __ATTR_RO(ipd_tracker),
	[IPD_TIME]			= __ATTR_RW(ipd_time),
	__ATTR_NULL,
};

#if 0 //6-level
static void htcipd_update_tracker(struct htcipd *chip, int ipd_value)
{
	int ipd_dist = ipd_table[2];
	int ipd_dir = 0;
	pr_err("%s: htcipd_tracker_index:%d, ipd_value: %d \n", __func__, htcipd_tracker_index, ipd_value);

	ipd_dir = htcipd_check_direction(ipd_value);
	ipd_dist = htcipd_mapping(chip, ipd_value);


	if(ipd_dist != ipd_distance_last){
		complete(&chip->ipd_value_changed);
		htcipd_first_ipd_read=0;
	}

	if(htcipd_tracker_index>=htcipd_tracker_size)
		htcipd_tracker_index=0;

	htcipd_tracker[htcipd_tracker_index][0]=ipd_value;
	htcipd_tracker[htcipd_tracker_index][1]=ipd_dist;
	htcipd_tracker[htcipd_tracker_index][2]=ipd_dir;
	#if 0 //Debug
	pr_err("%s: %d %d %d %d %d %d %d %d %d %d\n", __func__, htcipd_tracker[htcipd_tracker_index%10],
		htcipd_tracker[(htcipd_tracker_index+9)%htcipd_tracker_size], htcipd_tracker[(htcipd_tracker_index+8)%htcipd_tracker_size],
		htcipd_tracker[(htcipd_tracker_index+7)%htcipd_tracker_size], htcipd_tracker[(htcipd_tracker_index+6)%htcipd_tracker_size],
		htcipd_tracker[(htcipd_tracker_index+5)%htcipd_tracker_size], htcipd_tracker[(htcipd_tracker_index+4)%htcipd_tracker_size],
		htcipd_tracker[(htcipd_tracker_index+3)%htcipd_tracker_size], htcipd_tracker[(htcipd_tracker_index+2)%htcipd_tracker_size],
		htcipd_tracker[(htcipd_tracker_index+1)%htcipd_tracker_size]);
	#else
	pr_err("%s: [%d %d %d] [%d %d %d] [%d %d %d] [%d %d %d] [%d %d %d] [%d %d %d] [%d %d %d] [%d %d %d] [%d %d %d] [%d %d %d]\n", __func__,
		htcipd_tracker[htcipd_tracker_index%htcipd_tracker_size][0],htcipd_tracker[htcipd_tracker_index%htcipd_tracker_size][1],htcipd_tracker[htcipd_tracker_index%htcipd_tracker_size][2],
		htcipd_tracker[(htcipd_tracker_index+9)%htcipd_tracker_size][0],htcipd_tracker[(htcipd_tracker_index+9)%htcipd_tracker_size][1],htcipd_tracker[(htcipd_tracker_index+9)%htcipd_tracker_size][2],
		htcipd_tracker[(htcipd_tracker_index+8)%htcipd_tracker_size][0],htcipd_tracker[(htcipd_tracker_index+8)%htcipd_tracker_size][1],htcipd_tracker[(htcipd_tracker_index+8)%htcipd_tracker_size][2],
		htcipd_tracker[(htcipd_tracker_index+7)%htcipd_tracker_size][0],htcipd_tracker[(htcipd_tracker_index+7)%htcipd_tracker_size][1],htcipd_tracker[(htcipd_tracker_index+7)%htcipd_tracker_size][2],
		htcipd_tracker[(htcipd_tracker_index+6)%htcipd_tracker_size][0],htcipd_tracker[(htcipd_tracker_index+6)%htcipd_tracker_size][1],htcipd_tracker[(htcipd_tracker_index+6)%htcipd_tracker_size][2],
		htcipd_tracker[(htcipd_tracker_index+5)%htcipd_tracker_size][0],htcipd_tracker[(htcipd_tracker_index+5)%htcipd_tracker_size][1],htcipd_tracker[(htcipd_tracker_index+5)%htcipd_tracker_size][2],
		htcipd_tracker[(htcipd_tracker_index+4)%htcipd_tracker_size][0],htcipd_tracker[(htcipd_tracker_index+4)%htcipd_tracker_size][1],htcipd_tracker[(htcipd_tracker_index+4)%htcipd_tracker_size][2],
		htcipd_tracker[(htcipd_tracker_index+3)%htcipd_tracker_size][0],htcipd_tracker[(htcipd_tracker_index+3)%htcipd_tracker_size][1],htcipd_tracker[(htcipd_tracker_index+3)%htcipd_tracker_size][2],
		htcipd_tracker[(htcipd_tracker_index+2)%htcipd_tracker_size][0],htcipd_tracker[(htcipd_tracker_index+2)%htcipd_tracker_size][1],htcipd_tracker[(htcipd_tracker_index+2)%htcipd_tracker_size][2],
		htcipd_tracker[(htcipd_tracker_index+1)%htcipd_tracker_size][0],htcipd_tracker[(htcipd_tracker_index+1)%htcipd_tracker_size][1],htcipd_tracker[(htcipd_tracker_index+1)%htcipd_tracker_size][2]);
	#endif
	htcipd_tracker_index++;
	ipd_distance_last = ipd_dist;

}
#else // 3-level
static void htcipd_update_tracker(struct htcipd *chip, int ipd_value)
{
	int ipd_dist = ipd_table[2];
	int ipd_dir = 0;
	pr_err("%s: htcipd_tracker_index:%d, ipd_value: %d \n", __func__, htcipd_tracker_index, ipd_value);

	ipd_dist = htcipd_mapping(chip, ipd_value);


	if(ipd_dist != ipd_distance_last){
		//complete(&chip->ipd_value_changed);
		htcipd_first_ipd_read=0;
	}

	if(htcipd_tracker_index>=htcipd_tracker_size)
		htcipd_tracker_index=0;

	htcipd_tracker[htcipd_tracker_index][0]=ipd_value;
	htcipd_tracker[htcipd_tracker_index][1]=ipd_dist;
	htcipd_tracker[htcipd_tracker_index][2]=ipd_dir;
	pr_err("%s: [%d %d %d] [%d %d %d] [%d %d %d] [%d %d %d] [%d %d %d] [%d %d %d] [%d %d %d] [%d %d %d] [%d %d %d] [%d %d %d]\n", __func__,
		htcipd_tracker[htcipd_tracker_index%htcipd_tracker_size][0],htcipd_tracker[htcipd_tracker_index%htcipd_tracker_size][1],htcipd_tracker[htcipd_tracker_index%htcipd_tracker_size][2],
		htcipd_tracker[(htcipd_tracker_index+9)%htcipd_tracker_size][0],htcipd_tracker[(htcipd_tracker_index+9)%htcipd_tracker_size][1],htcipd_tracker[(htcipd_tracker_index+9)%htcipd_tracker_size][2],
		htcipd_tracker[(htcipd_tracker_index+8)%htcipd_tracker_size][0],htcipd_tracker[(htcipd_tracker_index+8)%htcipd_tracker_size][1],htcipd_tracker[(htcipd_tracker_index+8)%htcipd_tracker_size][2],
		htcipd_tracker[(htcipd_tracker_index+7)%htcipd_tracker_size][0],htcipd_tracker[(htcipd_tracker_index+7)%htcipd_tracker_size][1],htcipd_tracker[(htcipd_tracker_index+7)%htcipd_tracker_size][2],
		htcipd_tracker[(htcipd_tracker_index+6)%htcipd_tracker_size][0],htcipd_tracker[(htcipd_tracker_index+6)%htcipd_tracker_size][1],htcipd_tracker[(htcipd_tracker_index+6)%htcipd_tracker_size][2],
		htcipd_tracker[(htcipd_tracker_index+5)%htcipd_tracker_size][0],htcipd_tracker[(htcipd_tracker_index+5)%htcipd_tracker_size][1],htcipd_tracker[(htcipd_tracker_index+5)%htcipd_tracker_size][2],
		htcipd_tracker[(htcipd_tracker_index+4)%htcipd_tracker_size][0],htcipd_tracker[(htcipd_tracker_index+4)%htcipd_tracker_size][1],htcipd_tracker[(htcipd_tracker_index+4)%htcipd_tracker_size][2],
		htcipd_tracker[(htcipd_tracker_index+3)%htcipd_tracker_size][0],htcipd_tracker[(htcipd_tracker_index+3)%htcipd_tracker_size][1],htcipd_tracker[(htcipd_tracker_index+3)%htcipd_tracker_size][2],
		htcipd_tracker[(htcipd_tracker_index+2)%htcipd_tracker_size][0],htcipd_tracker[(htcipd_tracker_index+2)%htcipd_tracker_size][1],htcipd_tracker[(htcipd_tracker_index+2)%htcipd_tracker_size][2],
		htcipd_tracker[(htcipd_tracker_index+1)%htcipd_tracker_size][0],htcipd_tracker[(htcipd_tracker_index+1)%htcipd_tracker_size][1],htcipd_tracker[(htcipd_tracker_index+1)%htcipd_tracker_size][2]);

	htcipd_tracker_index++;
	ipd_distance_last = ipd_dist;

}
#endif

static void ipd_work_func(struct work_struct *work)
{
	struct htcipd *chip = container_of(work, struct htcipd,
					    ipd_work.work);

	int rc = 0;
	int ipd_value = 0;
	struct qpnp_vadc_result results;

	if (!chip->vadc_ipd ||
	    (IS_ERR(chip->vadc_ipd) && PTR_ERR(chip->vadc_ipd) == -EPROBE_DEFER))
	           chip->vadc_ipd = qpnp_get_vadc(chip->dev, "ipd");

	if (IS_ERR(chip->vadc_ipd)) {
	           rc = PTR_ERR(chip->vadc_ipd);
	           dev_err(chip->dev, "Failed to get vadc_ipd: %d\n", rc);
	} else {
		rc = qpnp_vadc_read(chip->vadc_ipd, chip->vadc_ipd_channel,
				    &results);
	if (rc)
		dev_err(chip->dev, "Unable to read IPD: %d\n", rc);
	else
		ipd_value = (int)results.physical;
       	}
	htcipd_update_tracker(chip, ipd_value);
	pr_err(" ipd_work_func : ipd_value_now = %d, ipd_value_last = %d\n", ipd_value, ipd_value_last);
	ipd_value_last = ipd_value;
       //pr_err(" ipd_work_func : ipd_value_now = %d, ipd_value_last = %d\n", ipd_value, ipd_value_last);
	input_event(ipd_input_dev, EV_ABS, ABS_DISTANCE, ipd_value);
	input_sync(ipd_input_dev);

	queue_delayed_work(chip->workqueue, &chip->ipd_work, msecs_to_jiffies(ipd_period_ms));

}

static int htcipd_probe(struct platform_device *pdev)
{
	struct htcipd *chip;
	int rc = 0;
          //pr_err("htcipd_probe +++\n");
	chip = devm_kzalloc(&pdev->dev, sizeof(*chip), GFP_KERNEL);
	if (!chip)
		return -ENOMEM;

	chip->dev = &pdev->dev;

	rc = htcipd_parse_dt(chip);
	if (rc < 0) {
		pr_err("Couldn't parse device tree rc=%d\n", rc);
		return rc;
	}

	/* set driver data before resources request it */
	platform_set_drvdata(pdev, chip);

	rc = htcipd_hw_init(chip);
	if (rc < 0) {
		pr_err("Couldn't initialize hardware rc=%d\n", rc);
	}

	chip->ipd_class.name = "htc_ipd",
	chip->ipd_class.owner = THIS_MODULE,
	chip->ipd_class.class_attrs = ipd_attributes;

	rc = class_register(&chip->ipd_class);
	if (rc < 0) {
		pr_err("couldn't register ipd sysfs class rc = %d\n", rc);
		//goto unreg_notifier;
	}

	//for input events
	ipd_input_dev = input_allocate_device();
	if (!ipd_input_dev) {
		printk (KERN_INFO "ipd - can not allocate memory for input-device \n");
		rc = -ENOMEM;
		return rc;
	}
	ipd_input_dev->evbit[0] = BIT_MASK(EV_ABS);
	ipd_input_dev->name = "ipd";
	input_set_abs_params(ipd_input_dev, ABS_DISTANCE, 60, 74, 1, 0);

	rc = input_register_device(ipd_input_dev);

	if (rc) {
		printk (KERN_INFO "ipd - failed to register input device \n");
		//goto exit_free_dev;
	}
	//Set default value
	if(htcipd_first_ipd_read){
		htcipd_tracker[htcipd_tracker_index][0]=ipd_default_table[6];
		htcipd_tracker[htcipd_tracker_index][1]=htc_ipd_level_3;
		htcipd_tracker[htcipd_tracker_index][2]=0;
		htcipd_first_ipd_read=0;
		htcipd_tracker_index++;
	}

	//init_completion(&chip->ipd_value_changed);

	INIT_DELAYED_WORK(&chip->ipd_work, ipd_work_func);

	chip->workqueue = create_singlethread_workqueue("ipd_work");
	if (chip->workqueue == NULL) {
		pr_err("%s: failed to create work queue\n", __func__);
		return -ENOMEM;
	}
	queue_delayed_work(chip->workqueue, &chip->ipd_work, msecs_to_jiffies(ipd_period_ms));

	return rc;

#if 0
cleanup:
	platform_set_drvdata(pdev, NULL);
	return rc;
#endif
}

static int htcipd_suspend(struct device *dev)
{
	struct htcipd *chip = dev_get_drvdata(dev);
	int rc;

	//pr_err("htcipd_suspend +++\n");

	rc = regulator_disable(chip->ipd1v8);
	if (rc) {
		pr_err("%s: Ldo 18 disable failed\n", __func__);
		return rc ;
	}
	cancel_delayed_work_sync(&chip->ipd_work);

	return 0;
}

static int htcipd_resume(struct device *dev)
{
	struct htcipd *chip = dev_get_drvdata(dev);
	int rc;

 	//pr_err("htcipd_resume ---\n");
	rc = regulator_enable(chip->ipd1v8);
	if (rc) {
		pr_err("%s: Ldo 18 enable failed\n", __func__);
		return rc;
	}
	queue_delayed_work(chip->workqueue, &chip->ipd_work, msecs_to_jiffies(ipd_period_ms));
	return 0;
}

static int htcipd_remove(struct platform_device *pdev)
{
	struct htcipd *chip = platform_get_drvdata(pdev);

	class_unregister(&chip->ipd_class);
	platform_set_drvdata(pdev, NULL);
	return 0;
}

static SIMPLE_DEV_PM_OPS(htcipd_pm_ops, htcipd_suspend,
			 htcipd_resume);

static const struct of_device_id match_table[] = {
	{ .compatible = "htc,ipd", },
	{ },
};

static struct platform_driver htcipd_driver = {
	.driver		= {
		.name		= "htc,ipd-driver",
		.owner		= THIS_MODULE,
		.of_match_table	= match_table,
		.pm		= &htcipd_pm_ops,
	},
	.probe		= htcipd_probe,
	.remove		= htcipd_remove,
};
module_platform_driver(htcipd_driver);

MODULE_DESCRIPTION("HTC IPD Driver");
MODULE_LICENSE("GPL v2");
MODULE_AUTHOR("tony.ys_tsai@htc.com");
