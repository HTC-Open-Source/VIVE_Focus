/*
 * Maxim Integrated MAX31760 Precision Fan-Speed Controller driver
 * Copyright (C) 2017 HTC Corporation.
 */

#include <linux/module.h>
#include <linux/init.h>
#include <linux/delay.h>
#include <linux/i2c.h>
#include <linux/interrupt.h>
#include <linux/slab.h>
#include <linux/gpio.h>
#include <linux/debugfs.h>
#include <linux/seq_file.h>
#include <linux/regulator/consumer.h>
#include <linux/string.h>
#include <linux/of_gpio.h>

#define I2C_WRITE_RETRY_TIMES       2
#define FAN_I2C_WRITE_BLOCK_SIZE    80

#define CR1_REGISTER   0x00    /* Control Register 1 */
#define CR2_REGISTER   0x01    /* Control Register 2 */
#define 	DFC_BIT   0x01     /* Direct Fan Control */
#define 	STBY_BIT   0x80     /* Standby Mode Enable */
#define CR3_REGISTER   0x02    /* Control Register 3 */
#define FFDC_REGISTER   0x03    /* Fan Fault Duty Cycle */
#define AMR_REGISTER   0x04    /* Alert Mask Register */
#define RHSH_REGISTER   0x06    /* Remote High Set-point MSB */
#define RHSL_REGISTER   0x07    /* Remote High Set-point LSB */
#define LOTSH_REGISTER   0x08    /* Local Overtemperature Set-point MSB */
#define LOTSL_REGISTER   0x09    /* Local Overtemperature Set-point LSB */
#define ROTSH_REGISTER   0x0a    /* Remote Overtemperature Set-point MSB */
#define ROTSL_REGISTER   0x0b    /* Remote Overtemperature Set-point LSB */
#define LHSH_REGISTER   0x0c    /* Local High Set-point MSB */
#define LHSL_REGISTER   0x0d    /* Local High Set-point LSB */
#define TCTH_REGISTER   0x0E    /* TACH Count Threshold Register, MSB */
#define TCTL_REGISTER   0x0F    /* TACH Count Threshold Register, LSB */
#define LUT_REGISTER   0x20    /* 48-Byte Lookup Table (LUT) */
#define PWMR_REGISTER   0x50    /* Direct Duty-Cycle Control Register */
#define PWMV_REGISTER   0x51    /* Current PWM Duty-Cycle Register */
#define TC1H_REGISTER   0x52    /* TACH1 Count Register, MSB */
#define TC1L_REGISTER   0x53    /* TACH1 Count Register, LSB */
#define RTH_REGISTER   0x56    /* Remote Temperature Reading Register, MSB */
#define RTL_REGISTER   0x57    /* Remote Temperature Reading Register, LSB */
#define LTH_REGISTER   0x58    /* Local Temperature Reading Register, MSB */
#define LTL_REGISTER   0x59    /* Local Temperature Reading Register, LSB */
#define STATUS_REGISTER	0x5A   /* Status Register */
#define EEX_REGISTER   0x5b /* Load EEPROM to RAM; Write RAM to EEPROM */
#define CLR_FAIL       0x80    /* Clear Fan Fail Status Bits, CR3_REGISTER (bit 7) */

#define RR_SLOW_MED_DELAY_BASE      24
#define RR_MED_FAST_DELAY_BASE      10
#define RR_FAST_DELAY_BASE          1
#define RR_DELAY_EXTEND             10
#define FF_SET_DELAY                (HZ * (RR_SLOW_MED_DELAY_BASE + RR_DELAY_EXTEND))
#define LUT_TOTAL                   7
#define LUT_MAX                     (LUT_TOTAL - 1)
#define LUT_MIN                     0

/* PWM values of Look-up Table */
/* Temperatures range from <=16, +2C for every increment for 48 entries.
          16  18  20  22  24  26  28  30  32  34  36  38  40  42  44  46
          48  50  52  54  56  58  60  62  64  66  68  70  72  74  76  78
          80  82  84  86  88  90  92  94  96  98 100 102 104 106 108 110+ */

/* PWM duty cycle = (0xREG VALUE)*0.39% */
/* ex. 40 %: 0x66 = 102, 102*0.39 = 40%  */

static uint8_t pwm_lut[48] = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x19, 0x1E, 0x22, 0x2D, 0x36, 0x41, 0x54, 0x66,
			      0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66,
			      0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66};

static int delta_rpm_min[LUT_TOTAL] = {5379, 6418, 7415, 8366, 9254, 10039, 10652};
static uint8_t delta_pwm_map[LUT_TOTAL] = {0x66, 0x7F, 0x99, 0xB2, 0xCC, 0xE5, 0xFF};

static uint8_t pwm_set_now = 0x00;
static void set_ff_detection_work(struct work_struct *work);
static DECLARE_DELAYED_WORK(work, set_ff_detection_work);

struct max31760_i2c_platform_data {
    int pwr_ena;
    struct regulator *vdd_3v3;
};

struct max31760_chip {
	struct max31760_i2c_platform_data *pdata;
	struct i2c_client	*client;
};

static struct max31760_i2c_platform_data *private_max31760_pdata = NULL;
static struct i2c_client *private_max31760_client = NULL;

static int i2c_write_block(struct i2c_client *client, uint8_t addr,
		uint8_t *data, int length)
{
	int retry;
	uint8_t buf[FAN_I2C_WRITE_BLOCK_SIZE];
	int i;

	struct i2c_msg msg[] = {
		{
			.addr = client->addr,
			.flags = 0,
			.len = length + 1,
			.buf = buf,
		}
	};

	if (length + 1 > FAN_I2C_WRITE_BLOCK_SIZE) {
		dev_err(&client->dev, "[FAN] i2c_write_block length too long\n");
		return -E2BIG;
	}

	buf[0] = addr;
	for (i = 0; i < length; i++)
		buf[i+1] = data[i];

	for (retry = 0; retry < I2C_WRITE_RETRY_TIMES; retry++) {
		if (i2c_transfer(client->adapter, msg, 1) == 1)
			break;
	}
	if (retry >= I2C_WRITE_RETRY_TIMES) {
		dev_err(&client->dev, "[FAN] i2c_write_block retry over %d times\n",
				I2C_WRITE_RETRY_TIMES);
		return -EIO;
	}

	return 0;
}


static int I2C_RxData_2(char *rxData, int length)
{
	uint8_t loop_i;

	struct i2c_msg msgs[] = {
		{
			.addr = private_max31760_client->addr,
			.flags = 0,
			.len = 1,
			.buf = rxData,
		},
		{
			.addr = private_max31760_client->addr,
			.flags = I2C_M_RD,
			.len = length,
			.buf = rxData,
		},
	};

	for (loop_i = 0; loop_i < I2C_WRITE_RETRY_TIMES; loop_i++) {
		if (i2c_transfer(private_max31760_client->adapter, msgs, 2) > 0)
			break;
		//msleep(10);
	}

	if (loop_i >= I2C_WRITE_RETRY_TIMES) {
		printk(KERN_ERR "[FAN] %s retry over %d times\n",
				__func__, I2C_WRITE_RETRY_TIMES);
		return -EIO;
	}

	return 0;
}

static int i2c_read_block(struct i2c_client *client,
		uint8_t cmd, uint8_t *pdata, int length)
{
	char buffer[3] = {0};
	int ret = 0, i;

	if (pdata == NULL)
		return -EFAULT;

	if (length > 2) {
		pr_err("[FAN]%s: length %d> 2: \n", __func__, length);
		return ret;
	}
	buffer[0] = cmd;
	ret = I2C_RxData_2(buffer, length);
	if (ret < 0) {
		pr_err("[FAN]%s: I2C_RxData fail \n", __func__);
		return ret;
	}

	for (i = 0; i < length; i++) {
		*(pdata+i) = buffer[i];
	}
	return ret;
}

static int max31760_registers_update(struct i2c_client *client)
{
	int ret = 0;
	uint8_t data = 0x00;

	data = 0x1B; // 1. PWM Frequency = 25k Hz for 4-wire fan  2. Set Temperature index source to MTI
	ret |= i2c_write_block(client, CR1_REGISTER, &data, 1);

	data = 0x41; // 1. FF/FS output functions as interrupt  2. Direct control mode selected
	ret |= i2c_write_block(client, CR2_REGISTER, &data, 1);

	data = 0x11; // 1. RAMP rate change to Slow-Medium  2. Disable TACH2E since only one FAN
	ret |= i2c_write_block(client, CR3_REGISTER, &data, 1);

	data = 0x66;	// FFDC to PWM 40%
	ret |= i2c_write_block(client, FFDC_REGISTER, &data, 1);

	data = 0x66;	// Direct Duty-Cycle Control Register to PWM 40%
	ret |= i2c_write_block(client, PWMR_REGISTER, &data, 1);

	data = 0x0B;	// Set TACH count Threshold to 1000 RPM
	ret |= i2c_write_block(client, TCTH_REGISTER, &data, 1);
	data = 0xB8;
	ret |= i2c_write_block(client, TCTL_REGISTER, &data, 1);

	/* Set Temperature related index. */
	data = 0x55;
	ret |= i2c_write_block(client, ROTSH_REGISTER, &data, 1);
	data = 0x00;
	ret |= i2c_write_block(client, ROTSL_REGISTER, &data, 1);
	data = 0x55;
	ret |= i2c_write_block(client, LOTSH_REGISTER, &data, 1);
	data = 0x00;
	ret |= i2c_write_block(client, LOTSL_REGISTER, &data, 1);

	data = 0xC2;	// Does not cause FF/FS assert of TACH2
	ret |= i2c_write_block(client, AMR_REGISTER, &data, 1);

	return ret;

}

static int max31760_parse_dt(struct device *dev, struct max31760_i2c_platform_data *pdata)
{
	struct property *prop;
	struct device_node *dt = dev->of_node;
	int err;

	prop = of_find_property(dt, "max31760,pwr_ena", NULL);
	if (prop) {
		pdata->pwr_ena = of_get_named_gpio(dt, "max31760,pwr_ena", 0);
		err = gpio_request(pdata->pwr_ena, "pwr_ena");
		if (pdata->pwr_ena){
			err = gpio_direction_output(pdata->pwr_ena, 1);
			if (err) {
				dev_err(dev, "Failed to set fan gpio%d output 1, err = %d\n", pdata->pwr_ena, err);
				return err;
			}
		}
		else{
			dev_err(dev, "Failed to resquest fan gpio, err = %d\n", err);
			return err;
		}
	}

	pdata->vdd_3v3 = devm_regulator_get(dev, "vdd_3v3");
	if (pdata->vdd_3v3) {
		err = regulator_enable(pdata->vdd_3v3);
		if (err) {
			dev_err(dev, "Failed to enable vdd_3v3-supply: %d", err);
			return err;
		}
	}
	private_max31760_pdata = pdata;
	return 0;
}

static int max31760_write_lut(struct i2c_client *client)
{
	int i;
	int err;

	for(i = 0; i < 48; i++){
		err = i2c_write_block(client, (LUT_REGISTER+i), &pwm_lut[i], 1);
		if(err<0)
			return err;
	}

	return 0;
}

static int read_pwm(void)
{
	struct i2c_client *client = private_max31760_client;
	int ret;
	uint8_t pwm_data = 0;

	if(!client) {
		printk("[FAN] %s cannot identify max31760\n", __func__);
		return -1;
	}
	ret = i2c_read_block(client, PWMV_REGISTER, &pwm_data, 1);

	return pwm_data;
}

static long read_rpm(void)
{
	struct i2c_client *client = private_max31760_client;
	uint8_t msb, lsb;
	u16 word;
	long rpm;
	int ret;

	//TACH is measured only when PWM is on, thus ONLY when fan speed is 0, use the value from read_pwm instead
	if (read_pwm() == 0) {
		rpm = 0;
	}
	else {
		if(!client) {
			printk("[FAN] %s cannot identify max31760\n", __func__);
			return -1;
		}
		ret = i2c_read_block(client, TC1H_REGISTER, &msb, 1);
		ret = i2c_read_block(client, TC1L_REGISTER, &lsb, 1);
		if (ret) {
			return ret;
		}
		word = ((msb << 8) & 0xff00) | (lsb & 0xff);
		rpm = 60L * 100000L / (long)word / 2L;
	}
	//printk("[FAN] RPM now: %ld\n", rpm);
	return rpm;
}

static int read_sr(void)
{
	uint8_t sr;
	int ret;
	struct i2c_client *client = private_max31760_client;

	if(!client) {
		printk("[FAN] %s cannot identify max31760\n", __func__);
		return -1;
	}

	ret = i2c_read_block(client, STATUS_REGISTER, &sr, 1);
	if (ret) {
		return ret;
	}

	return (int)sr;
}

static int clear_error_bit(void)
{
	uint8_t sr, data;
	int ret = 0;
	struct i2c_client *client = private_max31760_client;

	if(!client) {
		printk("[FAN] %s cannot identify max31760\n", __func__);
		return -1;
	}

	//Read fan status and print
	sr = read_sr();
	printk("[FAN] SR = 0x%02X\n", sr);

	//Clear bit TACH1A (STATUS_REGISTER bit 0) if it was set before by writing 1 to CR3_REGISTER bit 7
	if (sr & 0x01) {
		//TACH1A is 1
		//printk("[FAN] Clear bit\n");
		ret = i2c_read_block(client, CR3_REGISTER, &data, 1);
		if (ret)
			return ret;
		data |= CLR_FAIL;
		ret |= i2c_write_block(client, CR3_REGISTER, &data, 1); //write back CR3 with CLR_FAIL bit
		if (ret)
			return ret;
	}
	return 0;
}

static void set_ff_detection_work(struct work_struct *dummy)
{
	int ret = 0, i;
	uint8_t data, ffdc_data;
	uint8_t pwm_table_base = 0, pwm_table_next = 0;
	int rpm_table_base = 0, rpm_table_next = 0, rpm_table_avg, tach_data;
	struct i2c_client *client = private_max31760_client;
	u16 word;

	//Set TACH_Count_Threshold
	//If PWM value is lower than 102 (40%), TACH threshold/FFDC are set to 5379/102 (40%)
	if (pwm_set_now < delta_pwm_map[LUT_MIN]) {
		tach_data = delta_rpm_min[LUT_MIN];
		ffdc_data = delta_pwm_map[LUT_MIN];
	}
	//If PWM value is higher or equal to 255 (100%), TACH threshold/FFDC are set to 10652/255 (100%)
	else if (pwm_set_now >= delta_pwm_map[LUT_MAX]) {
		tach_data = delta_rpm_min[LUT_MAX];
		ffdc_data = delta_pwm_map[LUT_MAX];
	}
	else {
		for(i = 0; i < LUT_TOTAL; i++) {
			if ((pwm_set_now >= delta_pwm_map[i]) && (pwm_set_now < delta_pwm_map[i+1])) {
				rpm_table_base = delta_rpm_min[i];
				rpm_table_next = delta_rpm_min[i+1];
				pwm_table_base = delta_pwm_map[i];
				pwm_table_next = delta_pwm_map[i+1];
				break;
			}
		}
		rpm_table_avg = rpm_table_next - rpm_table_base;
		tach_data = rpm_table_avg * (pwm_set_now - pwm_table_base) / (pwm_table_next - pwm_table_base);
		tach_data += rpm_table_base;
		ffdc_data = pwm_set_now + (pwm_set_now * 5 / 100);
	}

	//Set TACH count Threshold
	//printk("[FAN] TACH Count Threshold = %d\n", tach_data);
	word = 60L * 100000L / (long)tach_data / 2L;
	data = (word & 0xFF00) >> 8; //msb
	ret |= i2c_write_block(client, TCTH_REGISTER, &data, 1);
	data = (word & 0x00FF); //lsb
	ret |= i2c_write_block(client, TCTL_REGISTER, &data, 1);
	if (ret) {
		printk("[FAN] Error! Write TACH count threshold failure!\n");
	}

	//Set FFDC
	//printk("[FAN] FFDC = %d\n", ffdc_data);
	ret |= i2c_write_block(client, FFDC_REGISTER, &ffdc_data, 1);
	if (ret) {
		printk("[FAN] Error! Write FFDC failure!\n");
	}
}

static int pre_ff_task(void)
{
	uint8_t data;
	int ret;
	struct i2c_client *client = private_max31760_client;

	printk("[FAN] Current values: PWM = %d, RPM = %ld\n", read_pwm(), read_rpm());

	//Set FFDC and TCTH to default before start monitoring fan RPM
	data = 0x66;	// FFDC to PWM 40%
	ret = i2c_write_block(client, FFDC_REGISTER, &data, 1);
	data = 0x0B;	// Set TACH count Threshold to 1000 RPM
	ret |= i2c_write_block(client, TCTH_REGISTER, &data, 1);
	data = 0xB8;
	ret |= i2c_write_block(client, TCTL_REGISTER, &data, 1);

	//Clear STATUS REGISTER TACH1A
	clear_error_bit();

	return ret;
}

static ssize_t get_control_mode(struct device *dev, struct device_attribute *attr, char *buf)
{
	struct i2c_client *client = private_max31760_client;
	int ret;
	uint8_t current_data = 0;
	uint8_t data = 0;

	if(!client)
		return 0;
	ret = i2c_read_block(client, CR2_REGISTER, &current_data, 1);
	data  = current_data%2; //DFC: Bit 0

	if (data>0)
		return scnprintf(buf, PAGE_SIZE, "Direct Fan control\n");
	else
		return scnprintf(buf, PAGE_SIZE, "Auto Fan control\n");
}

static ssize_t set_control_mode(struct device *dev,
		struct device_attribute *attr, const char *buf, size_t count)
{
	struct i2c_client *client = private_max31760_client;
	int ret;
	unsigned long ul_data = 0;
	uint8_t current_data = 0;
	uint8_t data = 0;

	ret = kstrtoul(buf, 16, &ul_data);
	if (ret) {
		return ret;
	}

	ret = i2c_read_block(client, CR2_REGISTER, &current_data, 1);

	if (ul_data>0){
		data = current_data | DFC_BIT;
		ret = i2c_write_block(client, CR2_REGISTER, &data, 1);
		if (ret) {
			return ret;
		}
	}

	else {
		data = current_data & ~DFC_BIT;
		ret = i2c_write_block(client, CR2_REGISTER, &data, 1);
		if (ret) {
			return ret;
		}
	}

	return count;
}

static ssize_t get_pwm_control(struct device *dev, struct device_attribute *attr, char *buf)
{
	return scnprintf(buf, PAGE_SIZE, "%d \n", read_pwm());
}

static ssize_t set_pwm_control(struct device *dev,
		struct device_attribute *attr, const char *buf, size_t count)
{
	struct i2c_client *client = private_max31760_client;
	int ret;
	unsigned long ul_data = 0;
	uint8_t data;

	ret = kstrtoul(buf, 16, &ul_data);
	if (ret) {
		return ret;
	}

	if (ul_data > 0xff) {
		printk("[FAN] Error! PWM value %ld is out of range!\n", ul_data);
		return -1;
	}

	data = ul_data;
	pwm_set_now = data;
	ret = pre_ff_task();
	if (ret) {
		return ret;
	}
	printk("[FAN] Set new PWM = %d\n", data);
	ret = i2c_write_block(client, PWMR_REGISTER, &data, 1);
	if (ret) {
		return ret;
	}

	//Cancel delayed_work when new work is coming
	if (delayed_work_pending(&work)) {
		//printk("[FAN] New PWM is set, cancel previous delayed work\n");
		cancel_delayed_work(&work);
	}
	schedule_delayed_work(&work, FF_SET_DELAY);

	return count;
}

static ssize_t get_fan_rpm(struct device *dev, struct device_attribute *attr, char *buf)
{
	long rpm;
	rpm = read_rpm();
	return scnprintf(buf, PAGE_SIZE, "%ld\n", rpm);
}

static ssize_t get_internal_temp(struct device *dev, struct device_attribute *attr, char *buf)
{
	struct i2c_client *client = private_max31760_client;
	int ret;
	uint8_t msb, lsb;
	u16 word,val;

	if(!client)
		return 0;
	ret = i2c_read_block(client, LTH_REGISTER, &msb, 1);
	ret = i2c_read_block(client, LTL_REGISTER, &lsb, 1);

	word = ((msb << 8) & 0xff00) | (lsb & 0xff);
	val = (word & ~0x0f) * 1000 / 256;

	return scnprintf(buf, PAGE_SIZE, "%d\n", val);
}

static ssize_t get_remote_temp(struct device *dev, struct device_attribute *attr, char *buf)
{
	struct i2c_client *client = private_max31760_client;
	int ret;
	uint8_t msb, lsb;
	u16 word,val;

	if(!client)
		return 0;
	ret = i2c_read_block(client, RTH_REGISTER, &msb, 1);
	ret = i2c_read_block(client, RTL_REGISTER, &lsb, 1);

	word = ((msb << 8) & 0xff00) | (lsb & 0xff);
	val = (word & ~0x0f) * 1000 / 256;

	return scnprintf(buf, PAGE_SIZE, "%d\n", val);
}

#ifdef CONFIG_HTC_POWER_DEBUG
void htc_fan_stats(void)
{
	struct i2c_client *client = private_max31760_client;
	int ret;
	uint8_t msb, lsb;
	u16 word;
	long rpm = -1;
	u16 internal_temp = -1;
	u16 external_temp = -1;

	if(!client) {
		printk("[K] can't identify max31760\n");
		return;
	}

	// RPM
	ret = i2c_read_block(client, TC1H_REGISTER, &msb, 1);
	ret |= i2c_read_block(client, TC1L_REGISTER, &lsb, 1);
	if(!ret) {
		word = ((msb << 8) & 0xff00) | (lsb & 0xff);
		rpm = 60L * 100000L / (long)word / 2L;
	}
	// Internal Temperature
	ret = i2c_read_block(client, LTH_REGISTER, &msb, 1);
	ret |= i2c_read_block(client, LTL_REGISTER, &lsb, 1);
	if(!ret) {
		word = ((msb << 8) & 0xff00) | (lsb & 0xff);
		internal_temp = (word & ~0x0f) * 1000 / 256;
	}
	// External Temperature
	ret = i2c_read_block(client, RTH_REGISTER, &msb, 1);
	ret |= i2c_read_block(client, RTL_REGISTER, &lsb, 1);
	if(!ret) {
		word = ((msb << 8) & 0xff00) | (lsb & 0xff);
		external_temp = (word & ~0x0f) * 1000 / 256;
	}

	printk("[K] fan: (RPM, %ld),(Int_temp,%d),(Ext_temp,%d)\n",
		   rpm, internal_temp, external_temp);
}
#endif

static struct class *htc_fan_class;
static struct device_attribute htc_fan_attributes[] = {
	__ATTR(control_mode, 0644, get_control_mode, set_control_mode),
	__ATTR(pwm_control, 0644, get_pwm_control, set_pwm_control),
	__ATTR(fan_rpm, 0440, get_fan_rpm, NULL),
	__ATTR(internal_temp, 0440, get_internal_temp, NULL),
	__ATTR(remote_temp, 0440, get_remote_temp, NULL),
};

static int max31760_set_attr_files(struct device *dev)
{
	int ret = 0;
	int i;

	htc_fan_class = class_create(THIS_MODULE, "htc_fan");
	if (IS_ERR(htc_fan_class)) {
		ret = PTR_ERR(htc_fan_class);
		pr_err("%s: could not allocate htc_fan_class, ret = %d\n", __func__, ret);
	}

	dev = device_create(htc_fan_class, NULL, 0, "%s", "max31760");
	if (IS_ERR(dev)) {
		ret = PTR_ERR(dev);
		pr_err("%s: could not allocate htc_fan_dev, ret = %d\n", __func__, ret);
	}

	for (i = 0; i < ARRAY_SIZE(htc_fan_attributes); i++) {
		ret = device_create_file(dev, htc_fan_attributes + i);
		if (ret) {
			pr_err("%s: could not allocate htc_fan_attributes, i=%d, ret=%d\n", __func__, i, ret);
		}
	}

	return ret;
}

static int max31760_probe(struct i2c_client *client, const struct i2c_device_id *id)
{
	struct device *dev = &client->dev;
	struct max31760_i2c_platform_data *pdata;
	int ret =0;
	uint8_t data = 0x00;

	printk("[FAN][PROBE] FAN driver probe +++\n");

	pdata = kzalloc(sizeof(*pdata), GFP_KERNEL);
	if (!pdata) {
		ret = -ENOMEM;
		goto err_exit;
	}

	printk("[FAN][PROBE] max31760_parse_dt\n");
	ret = max31760_parse_dt(&client->dev, pdata);
	if (ret) {
		dev_err(dev, "[FAN][PROBE] failed of max31760_parse_dt: %d\n", ret);
		return ret;
	}

	printk("[FAN][PROBE] max31760_registers_update\n");
	ret = max31760_registers_update(client);
	if (ret) {
		dev_err(dev, "[FAN][PROBE] failed of max31760_registers_update: %d\n", ret);
		return ret;
	}

	printk("[FAN][PROBE] max31760_write_lut\n");
	ret = max31760_write_lut(client);
	if (ret) {
		dev_err(dev, "[FAN][PROBE] failed of max31760_write_lut: %d\n", ret);
		return ret;
	}

	data = 0x1F;    // Write blocks to EEPROM
	ret = i2c_write_block(client, EEX_REGISTER, &data, 1);
	if (ret) {
		dev_err(dev, "[FAN][PROBE] failed to write EEPROM: %d\n", ret);
		return ret;
	}

	private_max31760_client = client;

	printk("[FAN][PROBE] max31760_set_attr_files\n");
	ret = max31760_set_attr_files(dev);
	if (ret) {
		dev_err(dev, "[FAN][PROBE] failed of max31760_set_attr_files: %d\n", ret);
		return ret;
	}

	return ret;

	err_exit:
		return ret;
}

/* Toggle the fan GPIOs and regulators to match enable state. */
static int max31760_update_fan_states(struct device *dev, bool enable)
 {
	struct max31760_i2c_platform_data *pdata = private_max31760_pdata;
	int err = 0;

	if (pdata->pwr_ena){
		gpio_request(pdata->pwr_ena, "pwr_ena");
		gpio_direction_output(pdata->pwr_ena, enable);
	}

	if (pdata->vdd_3v3) {
		if (enable)
			err = regulator_enable(pdata->vdd_3v3);
		else
			err = regulator_disable(pdata->vdd_3v3);
	}

	if (err) {
		printk(KERN_ERR "[HTC FAN] max31760_update_fan_states failed, err = %d\n", err);
		return err;
	}

	return 0;

}

static int __maybe_unused max31760_suspend(struct device *dev)
 {
	struct i2c_client *client = private_max31760_client;
	int err;
	uint8_t current_data = 0;
	uint8_t data = 0;

	err = i2c_read_block(client, CR2_REGISTER, &current_data, 1);
	if (err)
		return err;

	data = current_data | STBY_BIT;
	err = i2c_write_block(client, CR2_REGISTER, &data, 1);
	if (err)
		return err;

	return max31760_update_fan_states(dev, 0);
 }

static int __maybe_unused max31760_resume(struct device *dev)
 {
	struct i2c_client *client = private_max31760_client;
	int err;
	uint8_t current_data = 0;
	uint8_t data = 0;

	err = max31760_update_fan_states(dev, 1);
	err = i2c_read_block(client, CR2_REGISTER, &current_data, 1);
	if (err)
		return err;

	data = current_data &~ STBY_BIT;
	err = i2c_write_block(client, CR2_REGISTER, &data, 1);
	if (err) {
		printk(KERN_ERR "[HTC FAN] max31760_resume failed, err = %d\n", err);
	}

	data = 0x66; //PWM 40%
	err = i2c_write_block(client, PWMR_REGISTER, &data, 1);
	if (err) {
		printk(KERN_ERR "[HTC FAN] Set PWM failed, err = %d\n", err);
	}

	return err;
 }

static SIMPLE_DEV_PM_OPS(max31760_dev_pm_ops, max31760_suspend,
			 max31760_resume);

static const struct i2c_device_id max31760_id[] = {
	{ "max31760", 0 },
	{ }
};
MODULE_DEVICE_TABLE(i2c, max31760_id);

static const struct of_device_id max31760_mttable[] = {
	{ .compatible = "max31760"},
	{ },
};

static struct i2c_driver max31760_driver = {
	.driver = {
		.owner = THIS_MODULE,
		.name	= "max31760",
		.pm	= &max31760_dev_pm_ops,
		.of_match_table = max31760_mttable,
	},
	.probe		= max31760_probe,
	//.remove		= max31760_remove,
	.id_table	= max31760_id,
};

module_i2c_driver(max31760_driver);

MODULE_DESCRIPTION("Maxim Integration MAX31760");
MODULE_AUTHOR("York_Wang@htc.com");
