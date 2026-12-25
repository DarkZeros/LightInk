/* SPDX-License-Identifier: AGPL-3.0-or-later */
/* NoModem hands half of its timed decodes to the other core. One core here (the Wi-Fi driver's memory is better spent
 * on the scan), and a scan has no deadline: every job runs in the caller. */
#include "sdr_os.h"
#include "lte_phy_internal.h"

int sdr_phy_worker_start_on(int core) { return 0; }
int sdr_phy_worker_start(void) { return 0; }
void sdr_phy_worker_submit(void (*fn)(void *), void *arg) { fn(arg); }
bool sdr_phy_worker_submit_if_idle(void (*fn)(void *), void *arg) { return false; }
void sdr_phy_worker_join(void) {}
bool sdr_phy_worker_try_join(void) { return true; }
