
/**
 *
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
 **/

#include "SelfTestHandler.h"
#include <phNxpLog.h>
#include "NfcExtensionConstants.h"
#include "NfcExtensionController.h"
#include "NfcExtensionWriter.h"
#include "PlatformAbstractionLayer.h"
#include "SelfTest.h"

using std::vector;
SelfTestHandler::SelfTestHandler() {
  NXPLOG_EXTNS_D(NXPLOG_ITEM_NXP_GEN_EXTN, "SelfTestHandler::%s Enter",
                 __func__);
  mSelfTestMngr = SelfTest::getInstance();
}

SelfTestHandler::~SelfTestHandler() {
  NXPLOG_EXTNS_D(NXPLOG_ITEM_NXP_GEN_EXTN, "SelfTestHandler::%s Enter",
                 __func__);
  SelfTest::finalize();
}

void SelfTestHandler::onFeatureStart() {
  NXPLOG_EXTNS_D(NXPLOG_ITEM_NXP_GEN_EXTN, "SelfTestHandler::%s Enter",
                 __func__);
}

void SelfTestHandler::onFeatureEnd() {
  NXPLOG_EXTNS_D(NXPLOG_ITEM_NXP_GEN_EXTN, "SelfTestHandler::%s Enter",
                 __func__);
}

NFCSTATUS SelfTestHandler::handleVendorNciMessage(uint16_t dataLen,
                                                  const uint8_t* pData) {
  NXPLOG_EXTNS_V(NXPLOG_ITEM_NXP_GEN_EXTN,
                 "SelfTestHandler::%s Enter dataLen:%d", __func__, dataLen);
  const uint8_t subGid = pData[SUB_GID_OID_INDEX] >> 4;
  if (subGid != SELFTEST_SUB_GID) {
    return NFCSTATUS_EXTN_FEATURE_FAILURE;
  }
  std::vector<uint8_t> response;
  response.push_back(NCI_PROP_RSP_VAL);
  response.push_back(NCI_ROW_PROP_OID_VAL);
  response.push_back(PAYLOAD_TWO_LEN);
  response.push_back(SELFTEST_SUB_GID);
  response.push_back(RESPONSE_STATUS_OK);
  const uint8_t subOid = pData[SUB_GID_OID_INDEX] & 0x0F;
  response[SUB_GID_OID_INDEX] = SELFTEST_SUB_GID << 4 | subOid;
  switch (subOid) {
    case SELFTEST_TRANSC_A:
      switchToSelfTestHandler();
      mSelfTestMngr->startTransAB(TRANSC_A);
      break;
    case SELFTEST_TRANSC_B:
      switchToSelfTestHandler();
      mSelfTestMngr->startTransAB(TRANSC_B);
      break;
    case SELFTEST_TRANSC_STOP_DISC:
      if (!mSelfTestMngr->stopDiscovery()) {
        response[response.size() - 1] = RESPONSE_STATUS_FAILED;
      }
      break;
    default:
      NXPLOG_EXTNS_I(NXPLOG_ITEM_NXP_GEN_EXTN,
                     "SelfTestHandler::%s OID not supported", __func__);
      response[response.size() - 1] = RESPONSE_STATUS_OPERATION_NOT_SUPPORTED;
      break;
  }
  PlatformAbstractionLayer::getInstance()->palSendNfcDataCallback(
      response.size(), response.data());
  return NFCSTATUS_EXTN_FEATURE_SUCCESS;
}

void SelfTestHandler::switchToSelfTestHandler() {
  if (NfcExtensionController::getInstance()->getEventHandlerType() !=
      HandlerType::SELFTEST) {
    NfcExtensionController::getInstance()->switchEventHandler(
        HandlerType::SELFTEST);
  }
}

NFCSTATUS SelfTestHandler::handleVendorNciRspNtf(uint16_t dataLen,
                                                 uint8_t* pData) {
  NXPLOG_EXTNS_V(NXPLOG_ITEM_NXP_GEN_EXTN,
                 "SelfTestHandler::%s "
                 "Enter dataLen:%d",
                 __func__, dataLen);
  if (NfcExtensionController::getInstance()->getEventHandlerType() !=
      HandlerType::SELFTEST) {
    return NFCSTATUS_EXTN_FEATURE_FAILURE;
  }
  return mSelfTestMngr->handleVendorRespNtf(dataLen, pData);
}

NFCSTATUS SelfTestHandler::processExtnWrite(uint16_t* dataLen, uint8_t* pData) {
  NXPLOG_EXTNS_V(NXPLOG_ITEM_NXP_GEN_EXTN, "SelfTestHandler %s Enter ",
                 __func__);
  return NFCSTATUS_EXTN_FEATURE_FAILURE;
}
