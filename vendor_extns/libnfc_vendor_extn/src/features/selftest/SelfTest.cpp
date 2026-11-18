/*
 *  Copyright 2026 NXP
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
 */

#include "SelfTest.h"

#include <phNfcNciConstants.h>
#include <phNxpLog.h>
#include <stdlib.h>
#include <string.h>

#include <cstring>

#include "NfcExtensionApi.h"
#include "NfcExtensionController.h"
#include "NfcExtensionWriter.h"
#include "PlatformAbstractionLayer.h"

using std::vector;
std::unique_ptr<SelfTest> SelfTest::instance = nullptr;
std::mutex SelfTest::sInstanceMutex;

SelfTest* SelfTest::getInstance() {
  std::lock_guard<std::mutex> lock(sInstanceMutex);
  if (!instance) {
    instance = std::unique_ptr<SelfTest>(new SelfTest());
  }
  return instance.get();
}

void SelfTest::startTransactAB(SELFTEST_TRANSACT_t type) {
  std::vector<uint8_t> set_config = {0x20, 0x02, 0x04, 0x01, 0x85, 0x01, 0x01};
  mType = type;
  mState = TRANSACT_W4_SET_CONF_RESP;
  NFC_WRITE(set_config.data(), set_config.size());
}

NFCSTATUS SelfTest::handleVendorRespNtf(uint16_t dataLen, uint8_t* pData) {
  NXPLOG_EXTNS_D(NXPLOG_ITEM_NXP_GEN_EXTN, "%s Enter mState %d", __func__,
                 mState);
  switch (mState) {
    case TRANSACT_INIT:
      return NFCSTATUS_EXTN_FEATURE_FAILURE;
    case TRANSACT_W4_SET_CONF_RESP:
      return handleSetConfigResponse(dataLen, pData);
    case TRANSACT_W4_READER_PROF_SEL_RESP:
      return handleProfileSelectResponse(dataLen, pData);
    case TRANSACT_W4_DISC_MAP_RESP:
      return handleDiscoveryMapResponse(dataLen, pData);
    case TRANSACT_W4_DISC_START_RESP:
      return handleDiscoveryStartResponse(dataLen, pData);
    case TRANSACT_W4_RF_ACT_DEACT_NTF:
    case TRANSACT_COMPLETE:
      return handleRFNotification(dataLen, pData);
    case TRANSACT_W4_DISC_STOP_RESP:
      return handleDiscoveryStopResponse(dataLen, pData);
    default:
      return NFCSTATUS_EXTN_FEATURE_FAILURE;
  }
}

NFCSTATUS SelfTest::handleSetConfigResponse(uint16_t dataLen, uint8_t* pData) {
  NXPLOG_EXTNS_D(NXPLOG_ITEM_NXP_GEN_EXTN, "%s Enter", __func__);
  if (pData == nullptr || dataLen < 3 || pData[0] != NCI_GID_SET_CONF_RESP ||
      pData[1] != NCI_OID_SET_CONF) {
    return NFCSTATUS_EXTN_FEATURE_FAILURE;
  }
  if (checkStatusAndSendFailureNotification(pData[dataLen - 1])) {
    return NFCSTATUS_EXTN_FEATURE_SUCCESS;
  }
  std::vector<uint8_t> profile_select = {0x20, 0x02, 0x09, 0x02, 0xA0, 0x3F,
                                         0x01, 0x01, 0xA0, 0x44, 0x01, 0x63};
  mState = TRANSACT_W4_READER_PROF_SEL_RESP;
  if (mType == TRANSACT_B) {
    profile_select[11] = 0x43;
  }
  NFC_WRITE(profile_select.data(), profile_select.size());
  return NFCSTATUS_EXTN_FEATURE_SUCCESS;
}

NFCSTATUS SelfTest::handleProfileSelectResponse(uint16_t dataLen,
                                                uint8_t* pData) {
  NXPLOG_EXTNS_D(NXPLOG_ITEM_NXP_GEN_EXTN, "%s Enter", __func__);
  if (pData == nullptr || dataLen < 3 || pData[0] != NCI_GID_SET_CONF_RESP ||
      pData[1] != NCI_OID_SET_CONF) {
    return NFCSTATUS_EXTN_FEATURE_FAILURE;
  }
  if (checkStatusAndSendFailureNotification(pData[dataLen - 1])) {
    return NFCSTATUS_EXTN_FEATURE_SUCCESS;
  }
  std::vector<uint8_t> disc_map = {0x21, 0x00, 0x07, 0x02, 0x04,
                                   0x01, 0x02, 0x80, 0x01, 0x80};
  mState = TRANSACT_W4_DISC_MAP_RESP;
  NFC_WRITE(disc_map.data(), disc_map.size());
  return NFCSTATUS_EXTN_FEATURE_SUCCESS;
}

NFCSTATUS SelfTest::handleDiscoveryMapResponse(uint16_t dataLen,
                                               uint8_t* pData) {
  NXPLOG_EXTNS_D(NXPLOG_ITEM_NXP_GEN_EXTN, "%s Enter", __func__);
  if (pData == nullptr || dataLen < 3 || pData[0] != NCI_GID_RF_RESP ||
      pData[1] != NCI_OID_DISC_MAP) {
    return NFCSTATUS_EXTN_FEATURE_FAILURE;
  }
  if (checkStatusAndSendFailureNotification(pData[dataLen - 1])) {
    return NFCSTATUS_EXTN_FEATURE_SUCCESS;
  }
  std::vector<uint8_t> rf_discovery_A = {0x21, 0x03, 0x03, 0x01, 0x00, 0x01};
  std::vector<uint8_t> rf_discovery_AB = {0x21, 0x03, 0x05, 0x02,
                                          0x00, 0x01, 0x01, 0x01};
  mState = TRANSACT_W4_DISC_START_RESP;
  if (mType == TRANSACT_B) {
    NFC_WRITE(rf_discovery_AB.data(), rf_discovery_AB.size());
  } else {
    NFC_WRITE(rf_discovery_A.data(), rf_discovery_A.size());
  }
  return NFCSTATUS_EXTN_FEATURE_SUCCESS;
}

NFCSTATUS SelfTest::handleDiscoveryStartResponse(uint16_t dataLen,
                                                 uint8_t* pData) {
  NXPLOG_EXTNS_D(NXPLOG_ITEM_NXP_GEN_EXTN, "%s Enter", __func__);
  if (pData == nullptr || dataLen < 3 || pData[0] != NCI_GID_RF_RESP ||
      pData[1] != NCI_OID_START_DISC) {
    return NFCSTATUS_EXTN_FEATURE_FAILURE;
  }
  if (checkStatusAndSendFailureNotification(pData[dataLen - 1])) {
    return NFCSTATUS_EXTN_FEATURE_SUCCESS;
  }
  mState = TRANSACT_W4_RF_ACT_DEACT_NTF;
  // Send upper layer discovery started now wait for rf notification and then
  // stop discovery
  sendNotificationStatus(SELFTEST_SUB_DISC_STARTED_NTF_GID_OID, STATUS_SUCCESS,
                         {});
  return NFCSTATUS_EXTN_FEATURE_SUCCESS;
}

bool SelfTest::checkStatusAndSendFailureNotification(uint8_t status) {
  if (status != STATUS_SUCCESS) {
    stopSelftest();
    sendNotificationStatus(SELFTEST_SUB_DISC_STARTED_NTF_GID_OID, STATUS_FAILED,
                           {});
    return true;
  }
  return false;
}

NFCSTATUS SelfTest::handleRFNotification(uint16_t dataLen, uint8_t* pData) {
  NXPLOG_EXTNS_D(NXPLOG_ITEM_NXP_GEN_EXTN, "%s Enter", __func__);
  // Send upper layer Rf Activation ntf received now it can trigger stop
  // discovery
  if (isRFActNotification(dataLen, pData) || isCoreGenError(dataLen, pData)) {
    std::vector<uint8_t> ntf(pData, pData + dataLen);
    sendNotificationStatus(SELFTEST_SUB_RF_NTF_GID_OID, STATUS_SUCCESS, ntf);
    mState = TRANSACT_COMPLETE;
    return NFCSTATUS_EXTN_FEATURE_SUCCESS;
  }
  return NFCSTATUS_EXTN_FEATURE_FAILURE;
}

bool SelfTest::isRFActNotification(uint16_t dataLen, uint8_t* pData) {
  if (pData == nullptr || dataLen < 3) {
    return false;
  }
  if (pData[0] == NCI_GID_RF_NTF && pData[1] == NCI_OID_RF_ACT) {
    return true;
  }
  return false;
}

bool SelfTest::isCoreGenError(uint16_t dataLen, uint8_t* pData) {
  if (pData == nullptr || dataLen < 3) {
    return false;
  }
  if (pData[0] == NCI_MT_NTF && pData[1] == NCI_OID_CORE_GEN_ERR) {
    return true;
  }
  return false;
}

NFCSTATUS SelfTest::stopDiscovery() {
  if (mState == TRANSACT_COMPLETE || mState == TRANSACT_W4_RF_ACT_DEACT_NTF) {
    mState = TRANSACT_W4_DISC_STOP_RESP;
    std::vector<uint8_t> rf_discovery_stop = {0x21, 0x06, 0x01, 0x00};
    updateDiscStop(false);
    if (NFC_WRITE(rf_discovery_stop.data(), rf_discovery_stop.size()) ==
        NFCSTATUS_SUCCESS) {
      if (!waitForStopDiscovery()) {
        NXPLOG_EXTNS_E(NXPLOG_ITEM_NXP_GEN_EXTN, "%s Stopping discovery failed",
                       __func__);
        updateDiscStop(true);
      }
    }
    stopSelftest();
    return NFCSTATUS_EXTN_FEATURE_SUCCESS;
  }
  return NFCSTATUS_FAILED;
}

void SelfTest::updateDiscStop(bool value) {
  std::lock_guard<std::mutex> lock(mDiscStopMutex);
  mIsDiscStopped = value;
}

bool SelfTest::waitForStopDiscovery() {
  NXPLOG_EXTNS_D(NXPLOG_ITEM_NXP_GEN_EXTN, "%s Entry ", __func__);
  std::unique_lock<std::mutex> lock(mDiscStopMutex);
  bool status = mDiscStopCv.wait_for(lock, std::chrono::seconds(2),
                                     [this] { return mIsDiscStopped; });
  if (!status) {
    NXPLOG_EXTNS_E(NXPLOG_ITEM_NXP_GEN_EXTN, "%s Timeout ", __func__);
  }
  NXPLOG_EXTNS_D(NXPLOG_ITEM_NXP_GEN_EXTN, "%s Exit", __func__);
  return status;
}

NFCSTATUS SelfTest::handleDiscoveryStopResponse(uint16_t dataLen,
                                                uint8_t* pData) {
  NXPLOG_EXTNS_D(NXPLOG_ITEM_NXP_GEN_EXTN, "%s Enter", __func__);
  if (pData == nullptr || dataLen < 3 || pData[0] != NCI_GID_RF_RESP ||
      pData[1] != NCI_OID_RF_DEACT) {
    return NFCSTATUS_EXTN_FEATURE_FAILURE;
  }
  if (checkStatusAndSendFailureNotification(pData[dataLen - 1])) {
    return NFCSTATUS_EXTN_FEATURE_SUCCESS;
  }
  updateDiscStop(true);
  mDiscStopCv.notify_one();
  return NFCSTATUS_EXTN_FEATURE_SUCCESS;
}

void SelfTest::stopSelftest() {
  mState = TRANSACT_INIT;
  NfcExtensionController::getInstance()->switchEventHandler(
      HandlerType::DEFAULT);
}

void SelfTest::sendNotificationStatus(uint8_t subGidOid, uint8_t status,
                                      const std::vector<uint8_t>& payload) {
  std::vector<uint8_t> ntf;
  ntf.push_back(NCI_PROP_NTF_VAL);
  ntf.push_back(NCI_ROW_PROP_OID_VAL);
  ntf.push_back(
      static_cast<uint8_t>((PAYLOAD_TWO_LEN + payload.size()) & 0xFFU));
  ntf.push_back(subGidOid);
  ntf.push_back(status);
  if (!payload.empty()) {
    ntf.insert(ntf.end(), payload.begin(), payload.end());
  }
  PlatformAbstractionLayer::getInstance()->palSendNfcDataCallback(ntf.size(),
                                                                  ntf.data());
}
