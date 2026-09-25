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

#include <phNxpNciHal_utils.h>
#include <cstddef>
#include <cstdint>

/* Function pointer types for HAL calls used by the handler. */
using SendExtCmdFn = NFCSTATUS (*)(size_t, uint8_t*, uint16_t*, uint8_t*);
using ConfigMergeSakFn = NFCSTATUS (*)();

/*
 * Register the HAL function pointers used by handleCustomTagEmulation.
 * Must be called once before the first handleCustomTagEmulation call.
 * In production: pass phNxpNciHal_send_ext_cmd and
 * phNxpNciHal_configure_merge_sak.
 */
void initCustomTagEmulationHooks(SendExtCmdFn send_fn,
                                 ConfigMergeSakFn merge_sak_fn);

/*
 * Handle a NCI SET_CONFIG command for custom NFC-A tag emulation.
 *
 * Processes NFCC_CONFIG_CONTROL (0x85) enable/disable and 0x32 (LA_SEL_INFO)
 * params in fixed order regardless of how many params are in the command or
 * their byte order.
 *
 * Based on the LA_SEL_INFO value, this handler updates the MERGE_SAK
 * configuration and sends the corresponding MERGE_SAK SET_CONFIG command
 * to the NFCC to support the required NFC-A tag emulation behavior.
 *
 * Must only be called when the command is a SET_CONFIG (GID=0x20, OID=0x02)
 * and isMergeSakSetConfigAllowed is true.
 */
void handleCustomTagEmulation(uint16_t data_len, const uint8_t* p_data);

/*
 * Reset all custom tag emulation state (bCustomTagActive,
 * bOrigSakMergeConfValid, origSakMergeConf).
 *
 * Called from NfcWriter::resetCustomTagEmulationState() and from
 * handleCustomTagEmulation on NFCC_CONFIG_CONTROL disable.
 */
void resetCustomTagEmulationHandler();
