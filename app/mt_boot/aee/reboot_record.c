#include <string.h>
#include <arch/ops.h>
#include <dev/mrdump.h>
#include <debug.h>
#include "aee.h"
#include "mrdump_private.h"

struct mrdump_control_block *mrdump_cb_addr(void)
{
	/* directly return the address of debug service on SRAM */
	return (struct mrdump_control_block *)MRDUMP_CB_ADDR;
}


int aee_mrdump_get_info(struct mrdump_control_block *mcb)
{
	if (mcb == NULL)
		return -1;

	struct mrdump_control_block *bufp = NULL;

	memset(mcb, 0, sizeof(struct mrdump_control_block));

	bufp = mrdump_cb_addr();
	if (bufp == NULL)
		return -2;

	if (memcmp(bufp->sig, MRDUMP_GO_DUMP, 8) == 0) {
		memcpy(mcb, bufp, sizeof(struct mrdump_control_block));
		return 0;
	} else {
		return -3;
	}
}
