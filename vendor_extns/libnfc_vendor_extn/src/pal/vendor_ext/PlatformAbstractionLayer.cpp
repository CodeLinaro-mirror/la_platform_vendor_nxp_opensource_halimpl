/**
 *
 *  Copyright 2024-2026 NXP
 *
 *  Licensed under the Apache License, Version 2.0 (the "License");
 *  you may not use this file except in compliance with the License.
 *  You may obtain a copy of the License at
 *
 *  http://www.apache.org/licenses/LICENSE-2.0
 *
 *  Unless required by applicable law or agreed to in writing, software
 *  distributed under the License is distributed on an "AS IS" BASIS,
 *  WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 *  See the License for the specific language governing permissions and
 *  limitations under the License.
 *
 **/

#include "PlatformAbstractionLayer.h"
#include "NfcExtensionConstants.h"
#include "NfcExtensionController.h"
#include <NfcExtension.h>
#include <ProprietaryExtn.h>
#include <phNxpLog.h>
#include <phNxpNciHal_IoctlOperations.h>
#include <thread>

using std::map;
using std::string;
extern uint8_t phNxpLog_EnableDisableLogLevel(uint8_t enable);

std::unique_ptr<PlatformAbstractionLayer>
    PlatformAbstractionLayer::sPlatformAbstractionLayer = nullptr;

PlatformAbstractionLayer::PlatformAbstractionLayer() {
  NXPLOG_EXTNS_D(NXPLOG_ITEM_NXP_GEN_EXTN, "%s Enter", __func__);
}

PlatformAbstractionLayer::~PlatformAbstractionLayer() {
  NXPLOG_EXTNS_D(NXPLOG_ITEM_NXP_GEN_EXTN, "%s Enter", __func__);
}

PlatformAbstractionLayer *PlatformAbstractionLayer::getInstance() {
  if (!sPlatformAbstractionLayer) {
    sPlatformAbstractionLayer = std::unique_ptr<PlatformAbstractionLayer>(
        new PlatformAbstractionLayer());
  }
  return sPlatformAbstractionLayer.get();
}

NFCSTATUS PlatformAbstractionLayer::palenQueueWrite(const uint8_t *pBuffer,
                                                    size_t wLength) {
  NXPLOG_EXTNS_V(NXPLOG_ITEM_NXP_GEN_EXTN,
                 "%s Enter enqueue using separate thread wLength:%zu", __func__,
                 wLength);
  uint8_t pBufferCpy[wLength];
  palMemCpy(pBufferCpy, wLength, pBuffer, wLength);
  return phNxpHal_EnqueueWrite(pBufferCpy, wLength);
}

NFCSTATUS PlatformAbstractionLayer::palenQueueRspNtf(const uint8_t *pBuffer,
                                                     size_t wLength) {
  NXPLOG_EXTNS_D(NXPLOG_ITEM_NXP_GEN_EXTN, "%s Enter wLength:%zu", __func__,
                 wLength);
  if (wLength >= NCI_OID_INDEX &&
      pBuffer[NCI_OID_INDEX] == NCI_OEM_PROP_OID_VAL) {
    NXPLOG_EXTNS_D("SecNciR", "len = %zu > %s", wLength,
                   toString(pBuffer, wLength).c_str());
  }
  uint8_t pBufferCpy[wLength];
  palMemCpy(pBufferCpy, wLength, pBuffer, wLength);
  return phNxpHal_EnqueueRsp(pBufferCpy, wLength);
}

void PlatformAbstractionLayer::palRequestHalControl(void) {
  NXPLOG_EXTNS_D(NXPLOG_ITEM_NXP_GEN_EXTN, "%s Enter", __func__);
  phNxpHal_RequestControl();
}

void PlatformAbstractionLayer::palReleaseHalControl(void) {
  NXPLOG_EXTNS_D(NXPLOG_ITEM_NXP_GEN_EXTN, "%s Enter", __func__);
  phNxpHal_ReleaseControl();
}

void PlatformAbstractionLayer::palSendNfcDataCallback(size_t dataLen,
                                                      const uint8_t *pData) {
  NXPLOG_EXTNS_D(NXPLOG_ITEM_NXP_GEN_EXTN, "%s Enter", __func__);
  uint16_t wLength = static_cast<uint16_t>(dataLen & 0xFFFFU);
  ProprietaryExtn::getInstance()->mapGidOidToPropRspNtf(wLength,
                                                        const_cast<uint8_t *>(pData));
  if (wLength >= NCI_OID_INDEX &&
      pData[NCI_OID_INDEX] == NCI_OEM_PROP_OID_VAL) {
    NXPLOG_EXTNS_D("SecNciR", "len = %u > %s", wLength,
                   toString(pData, wLength).c_str());
  }
  phNxpHal_NfcDataCallback(wLength, pData);
}

uint8_t PlatformAbstractionLayer::palGetNxpByteArrayValue(const char* name,
                                                          char* pValue,
                                                          unsigned long bufflen,
                                                          long* len) {
  return phNxpHal_GetNxpByteArrayValue(name, pValue, bufflen, len);
}

uint8_t PlatformAbstractionLayer::palGetNxpNumValue(const char *name,
                                                    void *pValue,
                                                    unsigned long len) {
  return phNxpHal_GetNxpNumValue(name, pValue, len);
}

uint8_t PlatformAbstractionLayer::palEnableDisableDebugLog(uint8_t enable) {
  phNxpExtLog_EnableDisableLogLevel(enable);
  return phNxpLog_EnableDisableLogLevel(enable);
}

bool PlatformAbstractionLayer::coverAttached(string state, string type) {
  phNxpNciHal_setSystemProperty(COVER_ID_PROP, std::move(type));
  return phNxpNciHal_setSystemProperty(COVER_STATE_PROP, std::move(state));
}

bool PlatformAbstractionLayer::setVendorParam(const std::string& paramKey,
                                                 const std::string& paramValue){
  NXPLOG_EXTNS_D(NXPLOG_ITEM_NXP_GEN_EXTN, "%s Enter Not supported", __func__);
  return false;
}

string PlatformAbstractionLayer::getVendorParam(const std::string& paramKey) {
  NXPLOG_EXTNS_D(NXPLOG_ITEM_NXP_GEN_EXTN, "%s Enter", __func__);
  return phNxpNciHal_getSystemProperty(paramKey);
}

void PlatformAbstractionLayer::updateHalConfig(map<string, ConfigValue>*) {}

void PlatformAbstractionLayer::palEnQueueEvt(uint8_t, uint8_t){}

unsigned PlatformAbstractionLayer::palGetLibNciConfig(const char* key, bool& found) {
  return 0;
}

NFCSTATUS PlatformAbstractionLayer::palNfcTmlWrite(uint8_t *pBuffer,
                                                   size_t wLength) {
  return phNxpHal_NfcTmlWrite(pBuffer, wLength);
}
bool PlatformAbstractionLayer::palIsHciPipeRequireToCreate() {
  return phNxpNciHal_IsHciPipeRequireToCreate();
}
std::vector<uint8_t> PlatformAbstractionLayer::palGetDiscoveryCommand() {
  return phNxpNciHal_GetDiscoveryCommand();
}

NFCSTATUS PlatformAbstractionLayer::palNfcSendExtCmd(size_t cmd_len,
                                                     uint8_t *p_cmd,
                                                     uint16_t *rsp_len,
                                                     uint8_t *p_rsp) {
  return phNxpHal_NfcSendExtCmd(cmd_len, p_cmd, rsp_len, p_rsp);
}

bool PlatformAbstractionLayer::palGetObserveModeStatus() {
  return phNxpNciHal_GetObserveModeStatus();
}

bool PlatformAbstractionLayer::palIsSN220P() { return phNxpNciHal_isSN220P(); }
