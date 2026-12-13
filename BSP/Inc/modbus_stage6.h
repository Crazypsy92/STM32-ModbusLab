#ifndef MODBUS_STAGE6_H
#define MODBUS_STAGE6_H

#include <stdint.h>

/* Stage 6 master experiment: FC08 consistency, safe-config rollback/confirm,
 * IWDG recovery and the steady-state RTT run. All results are plain SWD-visible
 * integers so an external probe can archive them without decoding structs. */
extern volatile uint32_t g_mb6_phase;
extern volatile uint32_t g_mb6_done;

/* MB-HL2: FC08 */
extern volatile uint32_t g_mb6_fc08_echo_ok;
extern volatile uint32_t g_mb6_fc08_std_ok;
extern volatile uint32_t g_mb6_fc08_mismatch;
extern volatile uint32_t g_mb6_fc08_inj_crc;
extern volatile uint32_t g_mb6_fc08_inj_bcast;
extern volatile uint32_t g_mb6_fc08_inj_exception;
extern volatile uint32_t g_mb6_fc08_delta_frames;
extern volatile uint32_t g_mb6_fc08_delta_crc;
extern volatile uint32_t g_mb6_fc08_delta_exception;
extern volatile uint32_t g_mb6_fc08_delta_requests;
extern volatile uint32_t g_mb6_fc08_delta_noresp;
extern volatile uint32_t g_mb6_fc08_delta_bcast;
extern volatile uint32_t g_mb6_fc08_std_frames;
extern volatile uint32_t g_mb6_fc08_std_crc;
extern volatile uint32_t g_mb6_fc08_std_exception;
extern volatile uint32_t g_mb6_fc08_std_requests;
extern volatile uint32_t g_mb6_fc08_std_noresp;

/* MB-E3: safe parameter change */
extern volatile uint32_t g_mb6_e3_req_ok;
extern volatile uint32_t g_mb6_e3_rollback_ok;
extern volatile uint32_t g_mb6_e3_rollback_ms;
extern volatile uint32_t g_mb6_e3_rollback_timeouts;
extern volatile uint32_t g_mb6_e3_confirm_ok;
extern volatile uint32_t g_mb6_e3_confirm_polls;
extern volatile uint32_t g_mb6_e3_restore_ok;
extern volatile uint32_t g_mb6_e3_factory_ok;
extern volatile uint32_t g_mb6_cfg_baud;
extern volatile uint32_t g_mb6_cfg_unit;
extern volatile uint32_t g_mb6_cfg_state;
extern volatile uint32_t g_mb6_cfg_rollbacks;
extern volatile uint32_t g_mb6_cfg_commits;
extern volatile uint32_t g_mb6_rst_cause;

/* Stage 6 V1.0-RC: repeat change request inside PENDING/TRIAL -> 06. */
extern volatile uint32_t g_mb6_busy_ex_ok;
extern volatile uint32_t g_mb6_busy_ex_code;

/* Stage 6 V1.0-RC: unit-id change on the physical bus. */
extern volatile uint32_t g_mb6_unit_rollback_ok;
extern volatile uint32_t g_mb6_unit_rollback_ms;
extern volatile uint32_t g_mb6_unit_rollback_timeouts;
extern volatile uint32_t g_mb6_unit_confirm_ok;
extern volatile uint32_t g_mb6_unit_confirm_polls;
extern volatile uint32_t g_mb6_unit_reset_ok;
extern volatile uint32_t g_mb6_unit_reset_ms;
extern volatile uint32_t g_mb6_unit_reset_timeouts;
extern volatile uint32_t g_mb6_unit_after_reset;
extern volatile uint32_t g_mb6_unit_rst_cause;
extern volatile uint32_t g_mb6_unit_factory_ok;

/* Stage 6 V1.0-RC: 19200 8E1 boundary and 1000+ frame read/write run. */
extern volatile uint32_t g_mb6_p19200_req_ok;
extern volatile uint32_t g_mb6_p19200_commit_ok;
extern volatile uint32_t g_mb6_p19200_frames;
extern volatile uint32_t g_mb6_p19200_fail;
extern volatile uint32_t g_mb6_p19200_timeouts;
extern volatile uint32_t g_mb6_p19200_crc;
extern volatile uint32_t g_mb6_p19200_uart_errors;
extern volatile uint32_t g_mb6_p19200_t15_violations;
extern volatile uint32_t g_mb6_p19200_brr;
extern volatile uint32_t g_mb6_p19200_arr;
extern volatile uint32_t g_mb6_p19200_t15_us;
extern volatile uint32_t g_mb6_p19200_t35_us;
extern volatile uint32_t g_mb6_p19200_ok;
extern volatile uint32_t g_mb6_p19200_restore_ok;
extern volatile uint32_t g_mb6_p19200_active;

/* MB-HL4: IWDG */
extern volatile uint32_t g_mb6_iwdg_ok;
extern volatile uint32_t g_mb6_iwdg_reset_ms;
extern volatile uint32_t g_mb6_iwdg_timeouts;
extern volatile uint32_t g_mb6_iwdg_rst_cause;

/* MB-HL1: steady state + RTT */
extern volatile uint32_t g_mb6_steady_ms;
extern volatile uint32_t g_mb6_steady_frames;
extern volatile uint32_t g_mb6_steady_timeouts;
extern volatile uint32_t g_mb6_steady_crc;
extern volatile uint32_t g_mb6_steady_uart_errors;
extern volatile uint32_t g_mb6_fps_x100;
extern volatile uint32_t g_mb6_rtt_samples;
extern volatile uint32_t g_mb6_rtt_min_us;
extern volatile uint32_t g_mb6_rtt_p50_us;
extern volatile uint32_t g_mb6_rtt_p99_us;
extern volatile uint32_t g_mb6_rtt_max_us;
extern volatile uint32_t g_mb6_rtt_overflow;

/* Final FC08 absolute snapshot for the SWD cross-check:
 * frames_rx, crc_errors, exception_replies, requests, no_response,
 * ignored_frames, broadcast_writes. */
extern volatile uint32_t g_mb6_final_snapshot[7];

void Mb6_Init(void);
void Mb6_Poll(void);

#endif /* MODBUS_STAGE6_H */
