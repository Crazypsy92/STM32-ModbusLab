#ifndef MODBUS_STAGE5_H
#define MODBUS_STAGE5_H

#include <stdint.h>

/* Stage 5 master experiment results, exposed for SWD sampling after the
 * scripted run finishes. All values are plain integers so an external tool can
 * read them by symbol address without understanding firmware structures. */
extern volatile uint32_t g_mb5_phase;
extern volatile uint32_t g_mb5_done;
extern volatile uint32_t g_mb5_cfg_bursts;
extern volatile uint32_t g_mb5_cmd_posts;
extern volatile uint32_t g_mb5_bcast_posts;

/* MB-E1: 10 s windows, successful unit-1 polls. */
extern volatile uint32_t g_mb5_base_ok[5];
extern volatile uint32_t g_mb5_noback_ok[5];
extern volatile uint32_t g_mb5_back_ok[5];
extern volatile uint32_t g_mb5_base_ok01;
extern volatile uint32_t g_mb5_noback_ok01;
extern volatile uint32_t g_mb5_back_ok01;
extern volatile uint32_t g_mb5_noback_ratio_permille;
extern volatile uint32_t g_mb5_back_ratio_permille;

/* MB-E1: reconnect after restoring node 3. */
extern volatile uint32_t g_mb5_recover_ms;
extern volatile uint32_t g_mb5_recover_ok;

/* High-priority write insertion. */
extern volatile uint32_t g_mb5_write_posts;
extern volatile uint32_t g_mb5_write_ok;
extern volatile uint32_t g_mb5_write_bypass;
extern volatile uint32_t g_mb5_write_lat_last_ms;
extern volatile uint32_t g_mb5_write_lat_max_ms;
extern volatile uint32_t g_mb5_write_lat_total_ms;

/* MB-E2: slow node / malformed replies. */
extern volatile uint32_t g_mb5_crc_rejects;
extern volatile uint32_t g_mb5_unit_rejects;
extern volatile uint32_t g_mb5_crc_node1_ok;
extern volatile uint32_t g_mb5_unit_node1_ok;
extern volatile uint32_t g_mb5_busy_node1_ok;

/* Final scheduler totals. */
extern volatile uint32_t g_mb5_node_ok[5];
extern volatile uint32_t g_mb5_node_fail[5];
extern volatile uint32_t g_mb5_offline_events;
extern volatile uint32_t g_mb5_restores;
extern volatile uint32_t g_mb5_probe_attempts;
extern volatile uint32_t g_mb5_probe_ok;
extern volatile uint32_t g_mb5_polls_ok;
extern volatile uint32_t g_mb5_polls_fail;
extern volatile uint32_t g_mb5_writes_ok;
extern volatile uint32_t g_mb5_writes_fail;
extern volatile uint32_t g_mb5_bad_crc_total;
extern volatile uint32_t g_mb5_bad_unit_total;
extern volatile uint32_t g_mb5_queue_left;

void Mb5_Init(void);
void Mb5_Poll(void);

#endif /* MODBUS_STAGE5_H */
