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

#include "ufs_aio_cfg.h" // Include ufs_aio_cfg.h for defining MTK_UFS_DRV_PRELOADER
#include "ufs_aio_types.h"
#include "ufs_aio.h"
#include "ufs_aio_hcd.h"
#include "ufs_aio_core.h"
#include "ufs_aio_utils.h"
#include "ufs_aio_error.h"

#if defined(MTK_UFS_DRV_DA) || defined(MTK_UFS_DRV_LK) || defined(MTK_UFS_DRV_CTP)
int ufs_aio_scsi_unmap(struct ufs_aio_scsi_cmd * cmd, u32 tag, u32 lun, u32 lba, u32 blk_cnt, unsigned long *buf, u32 buf_size)
{
	u32 exp_len;
	struct ufs_aio_unmap_param_list *p;

	memset(cmd->cmd_data, 0, MAX_CDB_SIZE);

	exp_len = sizeof(struct ufs_aio_unmap_param_list);

	p = (struct ufs_aio_unmap_param_list *)buf;

	if (buf_size < exp_len)
		return -1;

	p->unmap_data_length[0] = (exp_len - 2) >> 8;
	p->unmap_data_length[1] = (exp_len - 2) & 0xFF;
	p->unmap_block_descriptor_data_length[0] = (exp_len - 8) >> 8;
	p->unmap_block_descriptor_data_length[1] = (exp_len - 8) & 0xFF;
	p->unmap_block_descriptor.unmap_logical_block_address[0] = 0;   // lba is u32 only currently
	p->unmap_block_descriptor.unmap_logical_block_address[1] = 0;   // lba is u32 only currently
	p->unmap_block_descriptor.unmap_logical_block_address[2] = 0;   // lba is u32 only currently
	p->unmap_block_descriptor.unmap_logical_block_address[3] = 0;   // lba is u32 only currently
	p->unmap_block_descriptor.unmap_logical_block_address[4] = (lba >> 24) & 0xFF;
	p->unmap_block_descriptor.unmap_logical_block_address[5] = (lba >> 16) & 0xFF;
	p->unmap_block_descriptor.unmap_logical_block_address[6] = (lba >> 8) & 0xFF;
	p->unmap_block_descriptor.unmap_logical_block_address[7] = lba & 0xFF;
	p->unmap_block_descriptor.num_logical_blocks[0] = (blk_cnt >> 24) & 0xFF;
	p->unmap_block_descriptor.num_logical_blocks[1] = (blk_cnt >> 16) & 0xFF;
	p->unmap_block_descriptor.num_logical_blocks[2] = (blk_cnt >> 8) & 0xFF;
	p->unmap_block_descriptor.num_logical_blocks[3] = blk_cnt & 0xFF;

	cmd->lun = lun;
	cmd->tag = tag;
	cmd->dir = DMA_TO_DEVICE;
	cmd->exp_len = exp_len;  // UNMAP parameter list (header): 8 bytes + 1 UNMAP block descriptor: 16 bytes
	cmd->attr = ATTR_SIMPLE;
	cmd->cmd_len = 10;

	cmd->cmd_data[0] = UNMAP;               // opcode
	cmd->cmd_data[1] = 0;                   // reserved, anchor (0 for UFS)
	cmd->cmd_data[2] = 0;                   // reserved
	cmd->cmd_data[3] = 0;                   // reserved
	cmd->cmd_data[4] = 0;                   // reserved
	cmd->cmd_data[5] = 0;                   // reserved
	cmd->cmd_data[6] = 0x0;                 // reserved, group number (0 for UFS spec)
	cmd->cmd_data[7] = 0;                   // parameter list length (MSB)
	cmd->cmd_data[8] = exp_len;             // parameter list length (LSB)
	cmd->cmd_data[9] = 0x0;                 // control
	cmd->data_buf = buf;

	return 0;
}

#endif  // MTK_UFS_DRV_DA

void ufs_aio_scsi_cmd_read_capacity(struct ufs_aio_scsi_cmd * cmd, u32 tag, u32 lun, unsigned long * buf)
{
	memset(cmd->cmd_data, 0, MAX_CDB_SIZE);

	cmd->lun = lun;
	cmd->tag = tag;
	cmd->dir = DMA_FROM_DEVICE;
	cmd->exp_len = 8;   // size of Read Capacity Parameter Data
	cmd->attr = ATTR_SIMPLE;
	cmd->cmd_len = 10;

	cmd->cmd_data[0] = READ_CAPACITY;       // opcode
	cmd->cmd_data[1] = 0;                   // reserved
	cmd->cmd_data[2] = 0;                   // LBA (MSB), 0 for UFS
	cmd->cmd_data[3] = 0;                   // LBA, 0 for UFS
	cmd->cmd_data[4] = 0;                   // LBA, 0 for UFS
	cmd->cmd_data[5] = 0;                   // LBA (LSB), 0 for UFS
	cmd->cmd_data[6] = 0;                   // reserved
	cmd->cmd_data[7] = 0;                   // reserved
	cmd->cmd_data[8] = 0;                   // reserved, PMI = 0
	cmd->cmd_data[9] = 0;                   // control = 0
	cmd->data_buf = buf;
}

void ufs_aio_scsi_cmd_inquiry(struct ufs_aio_scsi_cmd * cmd, u32 tag, u32 lun, unsigned long * buf)
{
	memset(cmd->cmd_data, 0, MAX_CDB_SIZE);

	cmd->lun = lun;
	cmd->tag = tag;
	cmd->dir = DMA_FROM_DEVICE;
	cmd->exp_len = 36;
	cmd->attr = ATTR_SIMPLE;
	cmd->cmd_len = 6;

	cmd->cmd_data[0] = INQUIRY;     // opcode
	cmd->cmd_data[1] = 0x0;         // evpd (0: standared INQUIRY DATA)
	cmd->cmd_data[2] = 0x0;         // page code
	cmd->cmd_data[3] = 0x0;         // allocation length (MSB)
	cmd->cmd_data[4] = 36;          // allocation length (LSB)
	cmd->cmd_data[5] = 0x0;         // control
	cmd->data_buf = buf;
}

void ufs_aio_scsi_cmd_read10(struct ufs_aio_scsi_cmd * cmd, u32 tag, u32 lun, u32 lba, u32 blk_cnt, unsigned long * buf, u32 attr)
{
	memset(cmd->cmd_data, 0, MAX_CDB_SIZE);

	cmd->lun = lun;
	cmd->tag = tag;
	cmd->dir = DMA_FROM_DEVICE;
	cmd->exp_len = blk_cnt * UFS_BLOCK_SIZE;
	cmd->attr = attr;
	cmd->cmd_len = 10;
	cmd->cmd_data[0] = READ_10;             // opcode
	cmd->cmd_data[1] = (1 << 3);            // flags, FUA = 1
	cmd->cmd_data[2] = (lba >> 24) & 0xff;  // LBA (MSB)
	cmd->cmd_data[3] = (lba >> 16) & 0xff;  // LBA
	cmd->cmd_data[4] = (lba >> 8) & 0xff;   // LBA
	cmd->cmd_data[5] = (lba) & 0xff;        // LBA (LSB)
	cmd->cmd_data[6] = 0x0;                 // reserved and group number
	cmd->cmd_data[7] = (blk_cnt >> 8);      // transfer length (MSB)
	cmd->cmd_data[8] = blk_cnt;             // transfer length (LSB)
	cmd->cmd_data[9] = 0x0;                 // control
	cmd->data_buf = buf;
}

void ufs_aio_scsi_cmd_write10(struct ufs_aio_scsi_cmd * cmd, u32 tag, u32 lun, u32 lba, u32 blk_cnt, unsigned long * buf, u32 attr)
{
	memset(cmd->cmd_data, 0, MAX_CDB_SIZE);

	cmd->lun = lun;
	cmd->tag = tag;
	cmd->dir = DMA_TO_DEVICE;
	cmd->exp_len = blk_cnt * UFS_BLOCK_SIZE;
	cmd->attr = attr;
	cmd->cmd_len = 10;
	cmd->cmd_data[0] = WRITE_10;            // opcode
	cmd->cmd_data[1] = (1<<3);              // flags, FUA = 1
	cmd->cmd_data[2] = (lba >> 24) & 0xff;  // LBA (MSB)
	cmd->cmd_data[3] = (lba >> 16) & 0xff;  // LBA
	cmd->cmd_data[4] = (lba >> 8) & 0xff;   // LBA
	cmd->cmd_data[5] = (lba) & 0xff;        // LBA (LSB)
	cmd->cmd_data[6] = 0x0;                 // reserved and group number
	cmd->cmd_data[7] = (blk_cnt>>8);        // transfer length (MSB)
	cmd->cmd_data[8] = blk_cnt;             // transfer length (LSB)
	cmd->cmd_data[9] = 0x0;                 // control
	cmd->data_buf = buf;
}

void ufs_aio_scsi_cmd_write_buffer(struct ufs_aio_scsi_cmd *cmd, u32 tag, unsigned long *buf, u32 size)
{
	memset(cmd->cmd_data, 0, MAX_CDB_SIZE);

	cmd->lun = 0;
	cmd->tag = tag;
	cmd->dir = DMA_TO_DEVICE;
	cmd->exp_len = size;
	cmd->attr = ATTR_SIMPLE;
	cmd->cmd_len = 10;
	cmd->cmd_data[0] = WRITE_BUFFER;        /* Opcode */
	cmd->cmd_data[1] = 0xE;                 /* 0xE: Download firmware */
	cmd->cmd_data[2] = 0;                   /* Buffer ID = 0 */
	cmd->cmd_data[3] = 0;                   /* Buffer Offset[23:16] = 0 */
	cmd->cmd_data[4] = 0;                   /* Buffer Offset[15:08] = 0 */
	cmd->cmd_data[5] = 0;                   /* Buffer Offset[07:00] = 0 */
	cmd->cmd_data[6] = (size >> 16) & 0xff; /* Length[23:16] */
	cmd->cmd_data[7] = (size >> 8) & 0xff;  /* Length[15:08] */
	cmd->cmd_data[8] = (size) & 0xff;       /* Length[07:00] */
	cmd->cmd_data[9] = 0x0;                 /* Control = 0 */
	cmd->data_buf = buf;
}

void ufs_aio_scsi_cmd_test_unit_ready(struct ufs_aio_scsi_cmd *cmd, u32 tag, u32 lun)
{
	memset(cmd->cmd_data, 0, MAX_CDB_SIZE);

	cmd->lun = lun;
	cmd->tag = tag;
	cmd->dir = DMA_NONE;
	cmd->exp_len = 0;
	cmd->attr = ATTR_SIMPLE;
	cmd->cmd_len = 6;
	cmd->cmd_data[0] = TEST_UNIT_READY; //opcode
	cmd->cmd_data[1] = 0x0; //rsvd, BIT 0: 0
	cmd->cmd_data[2] = 0x0; //rsvd
	cmd->cmd_data[3] = 0x0; //rsvd
	cmd->cmd_data[4] = 0x0; //rsvd
	cmd->cmd_data[5] = 0x0; //control
	cmd->data_buf = NULL;
}

int ufs_aio_block_read(u32 host_id, u32 lun, u32 blk_start, u32 blk_cnt, unsigned long * buf)
{
	int ret;
	u32 limit_blk_cnt = UFS_AIO_MAX_DATA_SIZE_PER_CMD_MB * 1024 * 1024 / UFS_BLOCK_SIZE;
	u32 read_blk_cnt;

	struct ufs_hba * hba = ufs_aio_get_host(host_id);

	if (hba->blk_read) {

		while (blk_cnt) {
			read_blk_cnt = (blk_cnt > limit_blk_cnt) ? limit_blk_cnt : blk_cnt;

			ret = hba->blk_read(hba, lun, blk_start, read_blk_cnt, buf);

			if (ret)
				return ret;

			blk_start += read_blk_cnt;
			blk_cnt -= read_blk_cnt;
			buf += ((read_blk_cnt * UFS_BLOCK_SIZE) / sizeof(unsigned long));
		}
	} else {
		UFS_DBG_LOGD("[UFS] err: null blk_read ptr\n");
		return -1;
	}

	return 0;
}

int ufs_aio_block_write(u32 host_id, u32 lun, u32 blk_start, u32 blk_cnt, unsigned long * buf)
{
	int ret;
	u32 limit_blk_cnt = UFS_AIO_MAX_DATA_SIZE_PER_CMD_MB * 1024 * 1024 / UFS_BLOCK_SIZE;
	u32 write_blk_cnt;

	struct ufs_hba * hba = ufs_aio_get_host(host_id);

	if (hba->blk_write) {

		while (blk_cnt) {
			write_blk_cnt = (blk_cnt > limit_blk_cnt) ? limit_blk_cnt : blk_cnt;

			ret = hba->blk_write(hba, lun, blk_start, write_blk_cnt, buf);

			if (ret)
				return ret;

			blk_start += write_blk_cnt;
			blk_cnt -= write_blk_cnt;
			buf += ((write_blk_cnt * UFS_BLOCK_SIZE) / sizeof(unsigned long));
		}
	} else {
		UFS_DBG_LOGD("[UFS] err: null blk_write ptr\n");
		return -1;
	}

	return 0;
}

int ufs_aio_dma_erase(struct ufs_hba * hba, u32 lun, u32 blk_start, u32 blk_cnt)
{
	struct ufs_aio_scsi_cmd cmd;
	int tag;
	int ret;

	if (!ufshcd_get_free_tag(hba, &tag))
		return -1;

	ret = ufs_aio_scsi_unmap(&cmd, tag, lun, blk_start, blk_cnt, (unsigned long *)&g_ufs_temp_buf[0], UFS_TEMP_BUF_SIZE);

	if (0 != ret)
		return ret;

	ret = ufshcd_queuecommand(hba, &cmd);

	ufshcd_put_tag(hba, tag);

	return ret;
}

int ufs_aio_dma_read(struct ufs_hba * hba, u32 lun, u32 blk_start, u32 blk_cnt, unsigned long * buf)
{
	struct ufs_aio_scsi_cmd cmd;
	int tag;
	int ret;

	UFS_DBG_LOGV("[UFS] info: ufs_aio_dma_read,L:%d,S:%d,C:%d,buf:%p\n", lun, blk_start, blk_cnt, buf);

	if (!ufshcd_get_free_tag(hba, &tag))
		return -1;

	ufs_aio_scsi_cmd_read10(&cmd, tag, lun, blk_start, blk_cnt, buf, ATTR_SIMPLE);
	ret = ufshcd_queuecommand(hba, &cmd);

	ufshcd_put_tag(hba, tag);

	return ret;
}

int ufs_aio_dma_write(struct ufs_hba * hba, u32 lun, u32 blk_start, u32 blk_cnt, unsigned long * buf)
{
	struct ufs_aio_scsi_cmd cmd;
	int tag;
	int ret;

	UFS_DBG_LOGV("[UFS] info: ufs_aio_dma_write,L:%d,S:%d,C:%d,buf:%p\n", lun, blk_start, blk_cnt, buf);

	if (!ufshcd_get_free_tag(hba, &tag))
		return -1;

	ufs_aio_scsi_cmd_write10(&cmd, tag, lun, blk_start, blk_cnt, buf, ATTR_SIMPLE);
	ret = ufshcd_queuecommand(hba, &cmd);

	ufshcd_put_tag(hba, tag);

	return ret;
}

int ufs_aio_dma_ffu(struct ufs_hba * hba, unsigned long * buf, u32 size)
{
	struct ufs_aio_scsi_cmd cmd;
	int tag;
	int ret;

	UFS_DBG_LOGV("[UFS] info: ufs_aio_dma_ffu,buf:%p,size:%d\n", buf, size);

	if (!ufshcd_get_free_tag(hba, &tag))
		return -1;

	ufs_aio_scsi_cmd_write_buffer(&cmd, tag, buf, size);
	ret = ufshcd_queuecommand(hba, &cmd);

	ufshcd_put_tag(hba, tag);

	return ret;
}


int ufs_aio_cfg_callback(struct ufs_hba * hba, u8 mode)
{
	int ret = 0;

	if (UFS_MODE_DMA == mode) {
		hba->blk_read = ufs_aio_dma_read;
		hba->blk_write = ufs_aio_dma_write;
		hba->nopin_nopout = ufs_aio_dma_nopin_nopout;
		hba->query_flag = ufs_aio_dma_query_flag;
		hba->read_descriptor = ufs_aio_dma_read_desc;
		hba->dme_get = ufs_aio_dma_dme_get;
		hba->dme_peer_get = ufs_aio_dma_dme_peer_get;
		hba->dme_set = ufs_aio_dma_dme_set;
#if defined(MTK_UFS_DRV_DA) || defined(MTK_UFS_DRV_LK)
		hba->blk_erase = ufs_aio_dma_erase;
		hba->ffu_write = ufs_aio_dma_ffu;
#endif
		hba->query_attr = ufs_aio_dma_query_attr;
#if defined(MTK_UFS_DRV_DA)
		hba->write_descriptor = ufs_aio_dma_write_desc;
#endif
	}
	else {
		UFS_DBG_LOGD("[UFS] err: ufs_aio_cfg_callback - invalid mode\n");
		ret = -1;
	}

	return ret;
}

int ufs_aio_cfg_mode(u32 host_id, u8 mode)
{
	int ret;
	struct ufs_hba * hba = ufs_aio_get_host(host_id);

	if (UFS_MODE_DEFAULT == mode) {
#if defined(UFS_CFG_DEFAULT_DMA)
		hba->mode = UFS_MODE_DMA;
#else
#error "ufs_aio_cfg_mode: unknown default mode"
#endif

		ret = ufs_aio_cfg_callback(hba, hba->mode);
	} else if (UFS_MODE_MAX > mode) {
		hba->mode = mode;
		ret = ufs_aio_cfg_callback(hba, hba->mode);
	} else {
		UFS_DBG_LOGD("[UFS] err: unknown mode\n");
		ret = -1;
	}

	return ret;
}

#if defined(MTK_UFS_DRV_DA)

#include "malloc.h"
#include "ufs_aio_blkdev.h"

int ufs_aio_generic_write(u64 address, u8* buffer, u64 length)
{
	int ret = 0;
	struct ufs_hba *hba = ufs_aio_get_host(UFS_DEFAULT_HOST_ID);
	ufs_aio_blkdev_t *bdev = ufs_aio_blkdev_get(BLKDEV_UFS);

	if (((length & (UFS_BLOCK_SIZE - 1)) == 0) && ((address & (UFS_BLOCK_SIZE - 1)) == 0)) {
		ret = ufs_aio_blkdev_bwrite(bdev, address / UFS_BLOCK_SIZE, length / UFS_BLOCK_SIZE, buffer, hba->active_lun);
	} else {
		ret = ufs_aio_blkdev_write(bdev, address, length, buffer, hba->active_lun);
	}

	return ret;
}

int ufs_aio_generic_read(u64 address, u8* buffer, u64 length)
{
	int ret = 0;
	struct ufs_hba *hba = ufs_aio_get_host(UFS_DEFAULT_HOST_ID);
	ufs_aio_blkdev_t *bdev = ufs_aio_blkdev_get(BLKDEV_UFS);

	if (((length & (UFS_BLOCK_SIZE - 1)) == 0) && ((address & (UFS_BLOCK_SIZE - 1)) == 0)) {
		ret = ufs_aio_blkdev_bread(bdev, address / UFS_BLOCK_SIZE, length / UFS_BLOCK_SIZE, buffer, hba->active_lun);
	} else {
		ret = ufs_aio_blkdev_read(bdev, address, length, buffer, hba->active_lun);
	}

	return ret;
}

#define UFS_OTP_REGION_SIZE_BYTE  (1 * 1024 * 1024) /* OTP region size: 1 MB. Shall be aligned as libstorage_otp */
#define UFS_OTP_REGION_CNT        (4)               /* OTP region count: 4. Shall be aligned as libstorage_otp */

int ufs_aio_otp_update_lock_mark(struct ufs_hba * hba, u64 otp_start_addr, u32 lock)
{
	u64 otp_lock_mark_addr;
	u8 *lock_mark;
	int ret = 0;

	otp_lock_mark_addr = otp_start_addr + (UFS_OTP_REGION_SIZE_BYTE * UFS_OTP_REGION_CNT);

	UFS_DBG_LOGD("[UFS][%s] otp_lock_mark_addr: %llx (blk %d)\n", __func__, otp_lock_mark_addr, (u32)(otp_lock_mark_addr / UFS_BLOCK_SIZE));

	lock_mark = (u8 *)memalign(ufs_aio_get_device_buf_alignment_req(hba), UFS_BLOCK_SIZE);

	if (lock_mark == NULL) {
		UFS_DBG_LOGE("[UFS][%s] alloc memory failed\n", __func__);
		ret = UFS_ERR_MEM_ALLOC_FAIL;
		goto out;
	}

	memset(lock_mark, 0, UFS_BLOCK_SIZE);

	if (lock)
		memcpy(lock_mark, "LOCK", 4);

	ret = ufs_aio_generic_write(otp_lock_mark_addr, lock_mark, UFS_BLOCK_SIZE);

	if (ret)
		UFS_DBG_LOGE("[UFS][%s] update OTP lock mark failed\n", __func__);

out:
	return ret;
}

int ufs_aio_otp_get_lock_status(struct ufs_hba * hba, u64 otp_start_addr)
{
	u64 otp_lock_mark_addr;
	u8 *lock_mark;
	int ret = 0;

	otp_lock_mark_addr = otp_start_addr + (UFS_OTP_REGION_SIZE_BYTE * UFS_OTP_REGION_CNT);

	UFS_DBG_LOGD("[UFS][%s] otp_lock_mark_addr: %llx (blk %d)\n", __func__, otp_lock_mark_addr, (u32)(otp_lock_mark_addr / UFS_BLOCK_SIZE));

	lock_mark = (u8 *)memalign(ufs_aio_get_device_buf_alignment_req(hba), UFS_BLOCK_SIZE);

	if (lock_mark == NULL) {
		UFS_DBG_LOGE("[UFS][%s] alloc memory failed\n", __func__);
		ret = UFS_ERR_MEM_ALLOC_FAIL;
		goto out;
	}

	ret = ufs_aio_generic_read(otp_lock_mark_addr, lock_mark, UFS_BLOCK_SIZE);

	if (ret)
		UFS_DBG_LOGE("[UFS][%s] get OTP lock mark failed\n", __func__);

	if (!memcmp(lock_mark, "LOCK", 4))
		ret = 1;
	else
		ret = 0;

out:
	return ret;
}


int ufs_aio_otp_lock(struct ufs_hba * hba, u64 otp_start_addr)
{
	return ufs_aio_otp_update_lock_mark(hba, otp_start_addr, 1);
}

int ufs_aio_otp_unlock(struct ufs_hba * hba, u64 otp_start_addr)
{
	return ufs_aio_otp_update_lock_mark(hba, otp_start_addr, 0);
}

#endif


#if defined(MTK_UFS_DRV_LK)

#include <malloc.h>
#include <platform/partition.h>
#include "part_interface.h"
#include "partition_wp.h"

#define UFS_OTP_REGION_SIZE_BYTE  (1 * 1024 * 1024) /* OTP region size: 1 MB. Shall be aligned as libstorage_otp */
#define UFS_OTP_REGION_CNT        (4)               /* OTP region count: 4. Shall be aligned as libstorage_otp */
#define UFS_OTP_LOCK_SIZE         (4)

int ufs_switch_part(u32 part_id)
{
	u8 lun;

	switch (part_id) {
		case UFS_LU_BOOT1:
			lun = UFS_LU_0;
			break;
		case UFS_LU_BOOT2:
			lun = UFS_LU_1;
			break;
		case UFS_LU_USER:
			lun = UFS_LU_2;
			break;
		default:
			UFS_DBG_LOGE("[UFS] err: ufs_switch_part, invalid UFS LU %d\n", part_id);
			return UFS_ERR_INVALID_LU;
	}

	return (int)lun;
}

int ufs_aio_otp_lock_req(char *otp_part_name)
{
	int ret = 0;
	u32 blk_start;
	u8 *buf = NULL;

	if (partition_exists(otp_part_name) != PART_OK) {
		UFS_DBG_LOGE("[UFS][%s] OTP partition %s is not found\n", __func__, otp_part_name);
		ret = -1;
		goto out;
	}

	blk_start = partition_get_offset_by_name(otp_part_name) / UFS_BLOCK_SIZE;

	UFS_DBG_LOGD("[UFS][%s] otp start blk %d\n", __func__, blk_start);

	blk_start = blk_start + (UFS_OTP_REGION_SIZE_BYTE / UFS_BLOCK_SIZE) * UFS_OTP_REGION_CNT;

	UFS_DBG_LOGD("[UFS][%s] otp lock mark blk %d\n", __func__, blk_start);

	buf = (u8 *)memalign(4, UFS_BLOCK_SIZE);

	if (!buf) {
		UFS_DBG_LOGE("[UFS][%s] alloc buf failed\n", __func__);
		ret = -1;
		goto out;
	}

	ret = ufs_aio_block_read(UFS_DEFAULT_HOST_ID, UFS_LU_2,
		blk_start, 1, (unsigned long *)buf);

	if (ret) {
		UFS_DBG_LOGE("[UFS][%s] read failed\n", __func__);
		ret = -1;
		goto out;
	}

	if (!strncmp((const char *)buf, "LOCK", 4))
		ret = 1;
	else
		ret = 0;

out:
	if (buf)
		free(buf);

	UFS_DBG_LOGD("[UFS][%s] ret :%d\n", __func__, ret);

	return ret;
}

int ufs_aio_otp_read(u32 current_user_id, off_t offset, u8* data, size_t size)
{
	int ret = 0;
	off_t real_offset;

	if (!data) {
		UFS_DBG_LOGE("[UFS][%s] data buffer is NULL! \n", __func__);
		ret = -1;
		goto out;
	}

	if (offset >=  UFS_OTP_REGION_SIZE_BYTE || ((offset + size) > UFS_OTP_REGION_SIZE_BYTE)) {
		UFS_DBG_LOGE("[UFS][%s] offset(%lld) or size(%zu) > otp region size(%d) \n", __func__, offset, size, UFS_OTP_REGION_SIZE_BYTE);
		ret = -1;
		goto out;
	}
	if (current_user_id >= UFS_OTP_REGION_CNT) {
		UFS_DBG_LOGE("[UFS][%s] current_user_id %d > %d \n", __func__, current_user_id, UFS_OTP_REGION_CNT);
		ret = -1;
		goto out;
	}

	real_offset = (off_t)(current_user_id * UFS_OTP_REGION_SIZE_BYTE) + offset;

	ret = partition_read("otp", real_offset, data, size);

	if (ret < 0 || (size != (size_t)ret)) {
		UFS_DBG_LOGE("[UFS][%s] read failed\n", __func__);
		ret = -1;
		goto out;
	}

out:
	return ret;
}

int ufs_aio_otp_write(u32 current_user_id, off_t offset, u8* data, size_t size)
{
	int ret = 0;
	off_t real_offset;

	if (!data) {
		UFS_DBG_LOGE("[UFS][%s] data buffer is NULL! \n", __func__);
		ret = -1;
		goto out;
	}

	if (offset >=  UFS_OTP_REGION_SIZE_BYTE || ((offset + size) > UFS_OTP_REGION_SIZE_BYTE)) {
		UFS_DBG_LOGE("[UFS][%s] offset(%lld) or size(%zu) > otp region size(%d) \n", __func__, offset, size, UFS_OTP_REGION_SIZE_BYTE);
		ret = -1;
		goto out;
	}
	if (current_user_id >= UFS_OTP_REGION_CNT) {
		UFS_DBG_LOGE("[UFS][%s] current_user_id %d > %d \n", __func__, current_user_id, UFS_OTP_REGION_CNT);
		ret = -1;
		goto out;
	}

	real_offset = (off_t)(current_user_id * UFS_OTP_REGION_SIZE_BYTE) + offset;

	ret = partition_write("otp", real_offset, data, size);

	if (ret < 0 || (size != (size_t)ret)) {
		UFS_DBG_LOGE("[UFS][%s] write failed\n", __func__);
		ret = -1;
		goto out;
	}
out:
	return ret;
}

/* Important: This function can not be called in normal mode. */
/* Suggest to call ufs_aio_otp_lock() in fastboot mode */
/* Because partition_write_prot_set("otp", "otp", WP_PERMANENT) will be called in normal boot */
/* -> set_write_protect() if MTK_UFS_OTP is enabled. */
/* 2nd call to partition_write_prot_set("otp", "otp", WP_PERMANENT)  in normal boot will fail */
/* and return UFS_OTP_ALREADY_LOCKED */
int ufs_aio_otp_lock(void)
{
	int ret = 0;
	off_t real_offset;
	size_t size = UFS_OTP_LOCK_SIZE;
	u8 buf[UFS_OTP_LOCK_SIZE] = "LOCK";

	real_offset = UFS_OTP_REGION_SIZE_BYTE * UFS_OTP_REGION_CNT;
	/* Write "LOCK" mark */

	ret = partition_write("otp", real_offset, buf, size);

	if (ret < 0 || size != (size_t)ret) {
		UFS_DBG_LOGE("[UFS][%s] write failed\n", __func__);
		ret = -1;
		goto out;
	}

	/* Lock OTP partition */
	ret = partition_write_prot_set("otp", "otp", WP_PERMANENT);

	if (ret != 0) {
		UFS_DBG_LOGE("[UFS][%s] Lock OTP failed %d \n", __func__, ret);
		ret = -1;
		goto out;
	}

out:
	return ret;
}

#endif

