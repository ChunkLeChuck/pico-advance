#include "snes_pack.h"

const snes_res_entry *snes_res_find(const snes_pack *p, uint32_t hash)
{
	uint32_t mask = p->res_mask, i;
	if (!p->hdr->res_count || !hash)
		return 0;
	i = hash & mask;
	for (;;) {
		const snes_res_entry *e = &p->res[i];
		if (e->id_hash == 0)
			return 0;                 /* empty slot: not present */
		if (e->id_hash == hash)
			return e;
		i = (i + 1) & mask;
	}
}

const char *(*snes_text_hook)(const char *text);
const char *(*snes_text_order)(const char *text);
