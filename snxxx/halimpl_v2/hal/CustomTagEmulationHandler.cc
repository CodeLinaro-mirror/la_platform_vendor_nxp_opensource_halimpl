/*
 * Copyright 2026 NXP
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *      http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#include "CustomTagEmulationHandler.h"

#include <phNxpLog.h>
#include <phNxpNciHal_utils.h>
#include "CustomTagEmulationParser.h"

/* Function pointers set by initCustomTagEmulationHooks */
static SendExtCmdFn g_send_ext_cmd = nullptr;
static ConfigMergeSakFn g_configure_merge_sak = nullptr;

/* State for custom NFC-A tag emulation */
bool bAllowSAKModification = false;
bool bOrigSakMergeConfValid = false;
uint8_t origSakMergeConf = 0;

/******************************************************************************
 * Function         initCustomTagEmulationHooks
 *
 * Description      Registers the HAL function pointers used by the handler.
 *                  Call this once before handleCustomTagEmulation is invoked.
 *
 * Returns          None
 *
 ******************************************************************************/
void initCustomTagEmulationHooks(SendExtCmdFn send_fn,
                                 ConfigMergeSakFn merge_sak_fn) {
  g_send_ext_cmd = send_fn;
  g_configure_merge_sak = merge_sak_fn;
}

/******************************************************************************
 * Function         backupMergeSak
 *
 * Description      Reads the current A11B (SAK merge config) value from NFCC
 *                  and stores it in origSakMergeConf for later restoration.
 *                  Retries up to 3 times on failure.
 *
 * Returns          None
 *
 ******************************************************************************/
static void backupMergeSak() {
  if (bOrigSakMergeConfValid) return;

  uint8_t get_merge_sak_cmd[] = {0x20, 0x03, 0x03, 0x01, 0xA1, 0x1B};
  uint16_t rsp_len = 0;
  uint8_t rsp_data[256] = {0};
  NFCSTATUS status = NFCSTATUS_FAILED;
  uint8_t retry = 0;

  do {
    status = g_send_ext_cmd(sizeof(get_merge_sak_cmd), get_merge_sak_cmd,
                            &rsp_len, rsp_data);
  } while (status != NFCSTATUS_SUCCESS && retry++ < 2);

  if (status == NFCSTATUS_SUCCESS && rsp_len >= 9 && rsp_data[3] == 0x00) {
    origSakMergeConf = rsp_data[8];
    bOrigSakMergeConfValid = true;
    NXPLOG_NCIHAL_D("0xA11B backed up successfully (val=0x%02X)",
                    origSakMergeConf);
  } else {
    bOrigSakMergeConfValid = false;
    NXPLOG_NCIHAL_E("Failed to read original 0xA11B, status: 0x%02X", status);
  }
}

/******************************************************************************
 * Function         applySelInfo
 *
 * Description      Sets A11B based on the LA_SEL_INFO SAK bit and modifies the
 *                  LA_SEL_INFO value in-place to include bit 0x20.
 *
 * Returns          None
 *
 ******************************************************************************/
static void applySelInfo(uint8_t* p_sel_info_val) {
  uint8_t orig_sak = *p_sel_info_val;
  uint8_t merge_sak_value = (orig_sak & 0x20) ? 0x01 : 0x02;

  NXPLOG_NCIHAL_D("Custom tag active: SAK=0x%02X -> Setting 0xA11B to 0x%02X",
                  orig_sak, merge_sak_value);

  uint8_t set_a11b_cmd[] = {0x20, 0x02, 0x05, 0x01,
                            0xA1, 0x1B, 0x01, merge_sak_value};
  uint16_t rsp_len = 0;
  uint8_t rsp_data[64] = {0};
  g_send_ext_cmd(sizeof(set_a11b_cmd), set_a11b_cmd, &rsp_len, rsp_data);

  *p_sel_info_val |= 0x20;
  NXPLOG_NCIHAL_D(
      "Custom tag active: LA_SEL_INFO modified: 0x%02X -> 0x%02X (SAK | 0x20)",
      orig_sak, *p_sel_info_val);
}

/******************************************************************************
 * Function         restoreMergeSak
 *
 * Description      Restores A11B to the backed-up value, or falls back to
 *                  OEM config if no backup is available.
 *
 * Returns          None
 *
 ******************************************************************************/
static void restoreMergeSak() {
  if (bOrigSakMergeConfValid) {
    uint8_t restore_cmd[] = {0x20, 0x02, 0x05, 0x01,
                             0xA1, 0x1B, 0x01, origSakMergeConf};
    uint16_t rsp_len = 0;
    uint8_t rsp_data[64] = {0};
    g_send_ext_cmd(sizeof(restore_cmd), restore_cmd, &rsp_len, rsp_data);
    NXPLOG_NCIHAL_D("0xA11B restored to original value (val=0x%02X)",
                    origSakMergeConf);
  } else {
    NXPLOG_NCIHAL_D("0xA11B backup was invalid, restoring via OEM config");
    if (g_configure_merge_sak) g_configure_merge_sak();
  }
}

/******************************************************************************
 * Function         resetCustomTagEmulationHandler
 *
 * Description      Resets all custom tag emulation state variables.
 *
 * Returns          None
 *
 ******************************************************************************/
void resetCustomTagEmulationHandler() {
  bAllowSAKModification = false;
  bOrigSakMergeConfValid = false;
  origSakMergeConf = 0;
}

/******************************************************************************
 * Function         handleCustomTagEmulation
 *
 * Description      Handles custom NFC-A tag emulation for SET_CONFIG commands
 *                  containing 0x85 (NFCC_CONFIG_CONTROL) and/or 0x32
 * (LA_SEL_INFO).
 *
 *                  Processes all TLV params in order: enable first, then
 *                  LA_SEL_INFO, then disable. This handles both single-param
 *                  and multi-param commands correctly.
 *
 *                  Fast-path guard: only enters full parsing when the first
 *                  param is NFCC_CONFIG_CONTROL (0x85), or when custom tag
 *                  emulation is already active (for standalone 0x32 commands).
 *
 * Returns          None
 *
 ******************************************************************************/
void handleCustomTagEmulation(uint16_t data_len, const uint8_t* p_data) {
  /* Guard: must be a SET_CONFIG command with at least 5 bytes */
  if (data_len < 5u || p_data[0] != NCI_SET_CONFIG_GID ||
      p_data[1] != NCI_SET_CONFIG_OID)
    return;

  /* Fast-path: skip parsing unless first param is NFCC_CONFIG_CONTROL or
   * emulation active */
  bool isNFCCConfigControlCmd =
      (data_len >= 7u && p_data[4] == PARAM_ID_NFCC_CONFIG_CONTROL);
  if (!isNFCCConfigControlCmd && !bAllowSAKModification) return;

  uint8_t* p_buf = const_cast<uint8_t*>(p_data);
  NfcATagConfig info = parseCustomTagSetConfigParams(data_len, p_buf);

  /* Process in fixed order: enable -> sel-info -> disable */
  if (info.has_nfcc_config_control && info.nfcc_config_control_enable) {
    NXPLOG_NCIHAL_D(
        "NFCC_CONFIG_CONTROL enabled (0x85=0): Backing up 0xA11B...");
    backupMergeSak();
    bAllowSAKModification = true;
  }

  if (info.has_sel_info && bAllowSAKModification &&
      !(info.has_nfcc_config_control && !info.nfcc_config_control_enable)) {
    applySelInfo(info.p_sel_info_val);
  }

  if (info.has_nfcc_config_control && !info.nfcc_config_control_enable &&
      bAllowSAKModification) {
    NXPLOG_NCIHAL_D(
        "NFCC_CONFIG_CONTROL disabled (0x85=1): Restoring 0xA11B...");
    restoreMergeSak();
    resetCustomTagEmulationHandler();
  }
}
