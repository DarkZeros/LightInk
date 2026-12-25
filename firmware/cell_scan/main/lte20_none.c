/* scan.c reads SIB1 of 15 and 20 MHz cells with NoModem's lte20, only on boards with PSRAM: it is written for the S3's
 * vector unit and 40 KB more than there is here. Never called, the scan says "no memory" before. */
#include <errno.h>

#include "lte20.h"

int lte20_cell_set(int pci, int ports, int phich_res, bool phich_ext, int nprb) { return -ENOTSUP; }
uint32_t lte20_rx_next(const struct lte20_cell *cell, unsigned period, unsigned phase, uint32_t lead_us) { return 0; }
int lte20_rx_block(struct lte20_cell *cell, uint32_t sf, uint16_t rnti, uint8_t *out, size_t cap,
		   struct lte20_control *control) { return -ENOTSUP; }
