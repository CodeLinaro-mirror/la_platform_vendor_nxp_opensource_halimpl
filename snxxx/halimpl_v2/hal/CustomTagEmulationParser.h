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

#pragma once

#include <phNxpLog.h>
#include <cstdint>

/* NCI SET_CONFIG command identifiers */
static constexpr uint8_t NCI_SET_CONFIG_GID = 0x20;
static constexpr uint8_t NCI_SET_CONFIG_OID = 0x02;

/* Param IDs used in custom NFC-A tag emulation */
static constexpr uint8_t PARAM_ID_NFCC_CONFIG_CONTROL = 0x85;
static constexpr uint8_t PARAM_ID_LA_SEL_INFO = 0x32;

/* Values for the NFCC_CONFIG_CONTROL (0x85) parameter */
static constexpr uint8_t NFCC_CONFIG_CONTROL_ENABLE = 0x00;
static constexpr uint8_t NFCC_CONFIG_CONTROL_DISABLE = 0x01;

/*
 * Parsed result from a NCI SET_CONFIG command for custom tag emulation.
 * All flags are false when the input is invalid or no relevant params found.
 */
struct NfcATagConfig {
  bool has_nfcc_config_control;    /* true if 0x85 was found in params */
  bool nfcc_config_control_enable; /* true = 0x85=0x00 (enable), false =
                                      0x85=0x01 (disable); valid only when
                                      has_nfcc_config_control */
  bool has_sel_info;               /* 0x32 found in params */
  uint8_t* p_sel_info_val; /* pointer into command buffer for in-place modify */
};

/*
 * Process a single TLV entry and update info.
 * Handles 0x85 (NFCC_CONFIG_CONTROL enable/disable) and 0x32 (LA_SEL_INFO).
 */
inline void processCustomTagParam(uint8_t param_id, uint8_t param_len,
                                  uint8_t* p_val, NfcATagConfig& info) {
  if (param_id == PARAM_ID_NFCC_CONFIG_CONTROL && param_len >= 1) {
    if (*p_val == NFCC_CONFIG_CONTROL_ENABLE ||
        *p_val == NFCC_CONFIG_CONTROL_DISABLE) {
      info.has_nfcc_config_control = true;
      info.nfcc_config_control_enable = (*p_val == NFCC_CONFIG_CONTROL_ENABLE);
    }
  } else if (param_id == PARAM_ID_LA_SEL_INFO && param_len >= 1) {
    info.has_sel_info = true;
    info.p_sel_info_val = p_val;
  }
}

/*
 * Parse all TLV params from a NCI SET_CONFIG command.
 *
 * Handles both single-param and multi-param commands.
 * Returns a zeroed struct on invalid input.
 */
inline NfcATagConfig parseCustomTagSetConfigParams(uint16_t data_len,
                                                   uint8_t* p_data) {
  NfcATagConfig info = {};

  if (!p_data || data_len < 5u) {
    NXPLOG_NCIHAL_E(
        "parseCustomTagSetConfigParams: invalid input"
        " (p_data=%p data_len=%u)",
        (void*)p_data, (unsigned)data_len);
    return info;
  }
  if (p_data[0] != NCI_SET_CONFIG_GID || p_data[1] != NCI_SET_CONFIG_OID) {
    NXPLOG_NCIHAL_D(
        "parseCustomTagSetConfigParams: not a SET_CONFIG cmd"
        " (GID=0x%02X OID=0x%02X)",
        p_data[0], p_data[1]);
    return info;
  }

  uint8_t num_params = p_data[3];
  uint16_t offset = 4u;

  for (uint8_t i = 0; i < num_params; i++) {
    /* need at least param_id + param_len */
    if (offset + 2u > data_len) break;
    uint8_t param_id = p_data[offset];
    uint8_t param_len = p_data[offset + 1u];
    /* guard against truncated TLV value */
    if (offset + 2u + param_len > data_len) break;
    processCustomTagParam(param_id, param_len, &p_data[offset + 2u], info);
    offset += 2u + param_len;
  }
  return info;
}
