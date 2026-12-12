/* Copyright Statement:
*
* This software/firmware and related documentation ("MediaTek Software") are
* protected under relevant copyright laws. The information contained herein
* is confidential and proprietary to MediaTek Inc. and/or its licensors.
* Without the prior written permission of MediaTek inc. and/or its licensors,
* any reproduction, modification, use or disclosure of MediaTek Software,
* and information contained herein, in whole or in part, shall be strictly prohibited.
*/
/* MediaTek Inc. (C) 2015. All rights reserved.
*
* BY OPENING THIS FILE, RECEIVER HEREBY UNEQUIVOCALLY ACKNOWLEDGES AND AGREES
* THAT THE SOFTWARE/FIRMWARE AND ITS DOCUMENTATIONS ("MEDIATEK SOFTWARE")
* RECEIVED FROM MEDIATEK AND/OR ITS REPRESENTATIVES ARE PROVIDED TO RECEIVER ON
* AN "AS-IS" BASIS ONLY. MEDIATEK EXPRESSLY DISCLAIMS ANY AND ALL WARRANTIES,
* EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE IMPLIED WARRANTIES OF
* MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE OR NONINFRINGEMENT.
* NEITHER DOES MEDIATEK PROVIDE ANY WARRANTY WHATSOEVER WITH RESPECT TO THE
* SOFTWARE OF ANY THIRD PARTY WHICH MAY BE USED BY, INCORPORATED IN, OR
* SUPPLIED WITH THE MEDIATEK SOFTWARE, AND RECEIVER AGREES TO LOOK ONLY TO SUCH
* THIRD PARTY FOR ANY WARRANTY CLAIM RELATING THERETO. RECEIVER EXPRESSLY ACKNOWLEDGES
* THAT IT IS RECEIVER'S SOLE RESPONSIBILITY TO OBTAIN FROM ANY THIRD PARTY ALL PROPER LICENSES
* CONTAINED IN MEDIATEK SOFTWARE. MEDIATEK SHALL ALSO NOT BE RESPONSIBLE FOR ANY MEDIATEK
* SOFTWARE RELEASES MADE TO RECEIVER'S SPECIFICATION OR TO CONFORM TO A PARTICULAR
* STANDARD OR OPEN FORUM. RECEIVER'S SOLE AND EXCLUSIVE REMEDY AND MEDIATEK'S ENTIRE AND
* CUMULATIVE LIABILITY WITH RESPECT TO THE MEDIATEK SOFTWARE RELEASED HEREUNDER WILL BE,
* AT MEDIATEK'S OPTION, TO REVISE OR REPLACE THE MEDIATEK SOFTWARE AT ISSUE,
* OR REFUND ANY SOFTWARE LICENSE FEES OR SERVICE CHARGE PAID BY RECEIVER TO
* MEDIATEK FOR SUCH MEDIATEK SOFTWARE AT ISSUE.
*/

#include <debug.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#include <platform.h>
#include <platform/mt_typedefs.h>

#include "lcm_define.h"
#include "lcm_drv.h"
#include "lcm_util.h"

#include <libfdt.h>
#include <lk_builtin_dtb.h>

int lcm_util_get_i2c_lcd_bias(int *id, int *addr)
{
	int offset;
	unsigned int *data = NULL;
	int len = 0;

	offset = fdt_node_offset_by_compatible(get_lk_overlayed_dtb(), -1, "mediatek,i2c_lcd_bias");
	if (offset < 0) {
		dprintf(0, "get fdt i2c_lcd_bias node fail\n");
		return -1;
	}
	data = (unsigned int*)fdt_getprop(get_lk_overlayed_dtb(), offset, "reg", &len);
	if (!data || !len) {
		dprintf(0, "get i2c_lcd_bias reg fail\n");
		return -1;
	}
	*addr = fdt32_to_cpu(*(unsigned int *)data);
	offset = fdt_parent_offset(get_lk_overlayed_dtb(), offset);
	data = (unsigned int*)fdt_getprop(get_lk_overlayed_dtb(), offset, "id", &len);
	if (!data || !len) {
		dprintf(0, "get i2c_lcd_bias id fail\n");
		return -1;
	}
	*id = fdt32_to_cpu(*(unsigned int *)data);
	return 0;
}

int lcm_util_get_pin(char *pin_name)
{
	int offset, idx, phandle;
	unsigned int *data = NULL;
	int len = 0;
	char pinctrl_name[128] = {'\0'};

	offset = fdt_node_offset_by_compatible(get_lk_overlayed_dtb(), -1, "mediatek,mtkfb");
	if (offset < 0) {
		dprintf(INFO, "get fdt mtkfb node fail\n");
		return -1;
	}
	idx = fdt_stringlist_search(get_lk_overlayed_dtb(), offset, "pinctrl-names", pin_name);
	if (idx < 0) {
		dprintf(INFO, "get idx fail. pinctrl_name:%s\n", pinctrl_name);
		return -1;
	}
	snprintf(pinctrl_name, (sizeof(pinctrl_name) - 1), "pinctrl-%d", idx);
	data = (unsigned int*)fdt_getprop(get_lk_overlayed_dtb(), offset, pinctrl_name, &len);
	if (!data || !len) {
		dprintf(INFO, "get lcm pinctrl fail. pinctrl_name:%s\n", pinctrl_name);
		return -1;
	}
	phandle = fdt32_to_cpu(*(unsigned int *)data);

	offset = fdt_node_offset_by_phandle(get_lk_overlayed_dtb(), phandle);
	if (offset < 0) {
		dprintf(INFO, "get lcm pinctrl fail. phandle:0x%x\n", phandle);
		return -1;
	}
	offset = fdt_subnode_offset(get_lk_overlayed_dtb(), offset, "pins_cmd_dat");
	if (offset < 0) {
		dprintf(INFO, "get pins_cmd_dat node fail\n");
		return -1;
	}
	data = (unsigned int*)fdt_getprop(get_lk_overlayed_dtb(), offset, "pinmux", &len);
	if (!data || !len) {
		dprintf(INFO, "get pinmux fail\n");
		return -1;
	}

	/* Pin define format: 0~7->pin status, 8~15->pin id */
	return fdt32_to_cpu(*(unsigned int *)data) >> 8;
}


