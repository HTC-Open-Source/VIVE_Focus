/* Copyright (c) 2002,2008-2011,2013-2014,2016 The Linux Foundation.
 * All rights reserved.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 and
 * only version 2 as published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 */
#ifndef __KGSL_LOG_H
#define __KGSL_LOG_H

#define KGSL_LOG_INFO(dev, lvl, fmt, args...) \
	do { \
		if ((lvl) >= 6)  \
			dev_info(dev, "|%s| " fmt, \
					__func__, ##args);\
	} while (0)

#define KGSL_LOG_WARN(dev, lvl, fmt, args...) \
	do { \
		if ((lvl) >= 4)  \
			dev_warn(dev, "|%s| " fmt, \
					__func__, ##args);\
	} while (0)

#define KGSL_LOG_ERR(dev, lvl, fmt, args...) \
	do { \
		if ((lvl) >= 3)  \
			dev_err(dev, "|%s| " fmt, \
					__func__, ##args);\
	} while (0)

#define KGSL_LOG_CRIT(dev, lvl, fmt, args...) \
	do { \
		if ((lvl) >= 2) \
			dev_crit(dev, "|%s| " fmt, \
					__func__, ##args);\
	} while (0)

#define KGSL_LOG_FATAL(dev, lvl, fmt, args...) \
	do { \
		dev_crit(dev, "|%s| " fmt, __func__, ##args);\
		BUG(); \
	} while (0)

#define KGSL_LOG_DUMP(_dev, fmt, args...)	dev_err(_dev->dev, fmt, ##args)

#define KGSL_DEV_ERR_ONCE(_dev, fmt, args...) \
({ \
	static bool kgsl_dev_err_once; \
							\
	if (!kgsl_dev_err_once) { \
		kgsl_dev_err_once = true; \
		dev_crit(_dev->dev, "|%s| " fmt, __func__, ##args); \
	} \
})

#define KGSL_LOG_CRIT_RATELIMITED(dev, lvl, fmt, args...) \
	do { \
		if ((lvl) >= 2) \
			dev_crit_ratelimited(dev, "|%s| " fmt, \
					__func__, ##args);\
	} while (0)

#define KGSL_DRV_INFO(_dev, fmt, args...) \
KGSL_LOG_INFO(_dev->dev, _dev->drv_log, fmt, ##args)
#define KGSL_DRV_WARN(_dev, fmt, args...) \
KGSL_LOG_WARN(_dev->dev, _dev->drv_log, fmt, ##args)
#define KGSL_DRV_ERR(_dev, fmt, args...)  \
KGSL_LOG_ERR(_dev->dev, _dev->drv_log, fmt, ##args)
#define KGSL_DRV_CRIT(_dev, fmt, args...) \
KGSL_LOG_CRIT(_dev->dev, _dev->drv_log, fmt, ##args)
#define KGSL_DRV_CRIT_RATELIMIT(_dev, fmt, args...) \
KGSL_LOG_CRIT_RATELIMITED(_dev->dev, _dev->drv_log, fmt, ##args)
#define KGSL_DRV_FATAL(_dev, fmt, args...) \
KGSL_LOG_FATAL((_dev)->dev, (_dev)->drv_log, fmt, ##args)

#define KGSL_MEM_INFO(_dev, fmt, args...) \
KGSL_LOG_INFO(_dev->dev, _dev->mem_log, fmt, ##args)
#define KGSL_MEM_WARN(_dev, fmt, args...) \
KGSL_LOG_WARN(_dev->dev, _dev->mem_log, fmt, ##args)
#define KGSL_MEM_ERR(_dev, fmt, args...)  \
KGSL_LOG_ERR(_dev->dev, _dev->mem_log, fmt, ##args)
#define KGSL_MEM_CRIT(_dev, fmt, args...) \
KGSL_LOG_CRIT(_dev->dev, _dev->mem_log, fmt, ##args)

#define KGSL_PWR_INFO(_dev, fmt, args...) \
KGSL_LOG_INFO(_dev->dev, _dev->pwr_log, fmt, ##args)
#define KGSL_PWR_WARN(_dev, fmt, args...) \
KGSL_LOG_WARN(_dev->dev, _dev->pwr_log, fmt, ##args)
#define KGSL_PWR_ERR(_dev, fmt, args...) \
KGSL_LOG_ERR(_dev->dev, _dev->pwr_log, fmt, ##args)
#define KGSL_PWR_CRIT(_dev, fmt, args...) \
KGSL_LOG_CRIT(_dev->dev, _dev->pwr_log, fmt, ##args)

/* Core error messages - these are for core KGSL functions that have
   no device associated with them (such as memory) */

#define KGSL_CORE_ERR(fmt, args...) \
pr_err("kgsl: %s: " fmt, __func__, ##args)

#include <linux/kmod.h>
#include <linux/time.h>
extern unsigned int get_tamper_sf(void); //to check if s-on

#define StorePidVmMaps(pid) \
	do { \
        static char *envp[] = {"HOME=/", "PATH=/system/bin", NULL}; \
        char *argv[4]; \
        char cPid[6]; \
        char cCmdPath[] = "/system/bin/sh"; \
        char cmd[] = "/maps > /data/htclog/"; \
        char finalCmd[64] = "/system/bin/cat /proc/"; \
        char cFileName[64]= "vm_maps_pid_"; \
        char time_str[25]; \
        struct tm time_info; \
        struct timeval rtc_now; \
        do_gettimeofday(&rtc_now); \
        time_to_tm(rtc_now.tv_sec, 0, &time_info); \
        snprintf(time_str, sizeof(time_str), \
            "_%04ld%02d%02d_%02d%02d%02d.txt", \
            time_info.tm_year+1900, \
            time_info.tm_mon+1, \
            time_info.tm_mday, \
            time_info.tm_hour, \
            time_info.tm_min, \
            time_info.tm_sec); \
        sprintf(cPid, "%d", pid); \
        strncat(cFileName, cPid, sizeof(cPid)); \
        strncat(cFileName, time_str, sizeof(time_str)); \
        strncat(finalCmd, cPid, sizeof(cPid)); \
        strncat(finalCmd, cmd, sizeof(cmd)); \
        strncat(finalCmd, cFileName, sizeof(cFileName)); \
        pr_err("kgsl: finalCmd=%s\n", finalCmd); \
        argv[0] = cCmdPath; \
        argv[1] = "-c"; \
        argv[2] = finalCmd; \
        argv[3] = NULL; \
        pr_info("kgsl: StorePidVmMaps=%d\n", \
            call_usermodehelper(cCmdPath, argv, envp, UMH_WAIT_EXEC)); \
    } while (0)

#define StorePidKgslVmMaps(pid) \
        do { \
            static char *envp[] = {"HOME=/", "PATH=/system/bin", NULL}; \
            char *argv[4]; \
            char cPid[6]; \
            char cCmdPath[] = "/system/bin/sh"; \
            char cmd[] = "/mem > /data/htclog/"; \
            char finalCmd[64] = "/system/bin/cat /d/kgsl/proc/"; \
            char cFileName[64]= "kgsl_mem_pid_"; \
            char time_str[25]; \
            struct tm time_info; \
            struct timeval rtc_now; \
            do_gettimeofday(&rtc_now); \
            time_to_tm(rtc_now.tv_sec, 0, &time_info); \
            snprintf(time_str, sizeof(time_str), \
                "_%04ld%02d%02d_%02d%02d%02d.txt", \
                time_info.tm_year+1900, \
                time_info.tm_mon+1, \
                time_info.tm_mday, \
                time_info.tm_hour, \
                time_info.tm_min, \
                time_info.tm_sec); \
            sprintf(cPid, "%d", pid); \
            strncat(cFileName, cPid, sizeof(cPid)); \
            strncat(cFileName, time_str, sizeof(time_str)); \
            strncat(finalCmd, cPid, sizeof(cPid)); \
            strncat(finalCmd, cmd, sizeof(cmd)); \
            strncat(finalCmd, cFileName, sizeof(cFileName)); \
            pr_err("kgsl: finalCmd=%s\n", finalCmd); \
            argv[0] = cCmdPath; \
            argv[1] = "-c"; \
            argv[2] = finalCmd; \
            argv[3] = NULL; \
            pr_info("kgsl: StorePidVmMaps=%d\n", \
                call_usermodehelper(cCmdPath, argv, envp, UMH_WAIT_EXEC)); \
        } while (0)

#define KGSL_LOG_FATAL_BUGON(pid) \
({ \
    static int logCount = 0; \
    if (get_tamper_sf() == 0 && logCount < 10) { \
            pr_err("kgsl: %s:%d\n", __func__, __LINE__); \
            StorePidVmMaps(pid); \
            StorePidKgslVmMaps(pid); \
            logCount++; \
    } \
})

#endif /* __KGSL_LOG_H */
