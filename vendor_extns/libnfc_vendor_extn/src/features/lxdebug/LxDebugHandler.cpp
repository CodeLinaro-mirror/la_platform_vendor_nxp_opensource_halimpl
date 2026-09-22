/**
 *
 *  Copyright 2025-2026 NXP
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

#include "LxDebugHandler.h"
#include "LxDebug.h"
#include "NfcExtensionConstants.h"
#include "NfcExtensionController.h"
#include "NfcExtensionWriter.h"
#include "PlatformAbstractionLayer.h"
#include <phNxpLog.h>

#define NCI_GID_IDX 0
#define NCI_OID_IDX 1
#define NCI_LEN_IDX 2
#define TYPE_F_FILTER_RES_GID 0x4F
#define TYPE_F_FILTER_RES_OID 0x48

using std::vector;
LxDebugHandler::LxDebugHandler() { mLxDebugMngr = LxDebug::getInstance(); }

LxDebugHandler::~LxDebugHandler() { LxDebug::finalize(); }

void LxDebugHandler::onFeatureStart() {
  NXPLOG_EXTNS_D(NXPLOG_ITEM_NXP_GEN_EXTN, "LxDebugHandler::%s Enter",
                 __func__);
}

void LxDebugHandler::onFeatureEnd() {
  NXPLOG_EXTNS_D(NXPLOG_ITEM_NXP_GEN_EXTN, "LxDebugHandler::%s Enter",
                 __func__);
}

NFCSTATUS LxDebugHandler::handleVendorNciMessage(uint16_t dataLen,
                                                 const uint8_t *pData) {
  NXPLOG_EXTNS_V(NXPLOG_ITEM_NXP_GEN_EXTN,
                 "LxDebugHandler::%s Enter dataLen:%d", __func__, dataLen);
  HandlerType currentHandleType;
  NFCSTATUS status = NFCSTATUS_EXTN_FEATURE_FAILURE;

  std::vector<uint8_t> response;
  response.push_back(NCI_PROP_RSP_VAL);
  response.push_back(NCI_ROW_PROP_OID_VAL);
  response.push_back(PAYLOAD_TWO_LEN);
  response.push_back(LXDEBUG_SUB_GID);
  response.push_back(RESPONSE_STATUS_OK);

  const uint8_t subGid = pData[SUB_GID_OID_INDEX] >> 4;
  if (subGid == LXDEBUG_SUB_GID) {
    const uint8_t subOid = pData[SUB_GID_OID_INDEX] & 0x0F;
    status = NFCSTATUS_EXTN_FEATURE_SUCCESS;
    response[SUB_GID_OID_INDEX] = LXDEBUG_SUB_GID << 4 | subOid;
    switch (subOid) {
    case FIELD_DETECT_MODE_SET_SUB_OID: {
      const bool mode =
          (pData[SUB_GID_OID_ACTION_INDEX] == EFDM_ENABLED) ? true : false;
      mLxDebugMngr->handleEFDMModeSet(mode);
      currentHandleType =
          NfcExtensionController::getInstance()->getEventHandlerType();
      if (mode && (currentHandleType != HandlerType::LxDebug)) {
        NfcExtensionController::getInstance()->switchEventHandler(
            HandlerType::LxDebug);
      } else if (currentHandleType == HandlerType::LxDebug) {
        NfcExtensionController::getInstance()->switchEventHandler(
            HandlerType::DEFAULT);
      }

      if (!PlatformAbstractionLayer::getInstance()->palIsSN220P()) {
        std::vector<uint8_t> cmd = {0x2F, 0x48, 0x02, 0x01,
                                    (uint8_t)(mode ? 0x01 : 0x00)};
        isTypeFEnableCommandSent = true;

        NFCSTATUS status = NfcExtensionWriter::getInstance()->write(
            cmd.data(), cmd.size(), NXP_EXTNS_HAL_REQUEST_CTRL_TIMEOUT_IN_MS);
        NXPLOG_EXTNS_I(NXPLOG_ITEM_NXP_GEN_EXTN,
                       "%s Type F filter command write status %d", __func__,
                       status);
      }
      break;
    }
    case IS_FIELD_DETECT_ENABLED_SUB_OID:
      response[NCI_PAYLOAD_LEN_INDEX] += 1;
      response.push_back(mLxDebugMngr->isFieldDetectEnabledFromConfig());
      break;
    case IS_FIELD_DETECT_MODE_STARTED_SUB_OID:
      response[NCI_PAYLOAD_LEN_INDEX] += 1;
      response.push_back((mLxDebugMngr->isEFDMStarted()) ? 1U : 0U);
      break;
    default:
      response.back() = RESPONSE_STATUS_OPERATION_NOT_SUPPORTED;
      status = NFCSTATUS_EXTN_FEATURE_FAILURE;
      break;
    }
    PlatformAbstractionLayer::getInstance()->palSendNfcDataCallback(
        response.size(), response.data());
  }
  if (status == NFCSTATUS_EXTN_FEATURE_SUCCESS) {
    NXPLOG_EXTNS_I(NXPLOG_ITEM_NXP_GEN_EXTN,
                   "LxDebugHandler::%s handled Vendor Nci Message", __func__);
  }
  return status;
}

NFCSTATUS LxDebugHandler::handleVendorNciRspNtf(uint16_t dataLen,
                                                uint8_t *pData) {
  NXPLOG_EXTNS_V(NXPLOG_ITEM_NXP_GEN_EXTN,
                 "LxDebugHandler::%s "
                 "Enter dataLen:%d",
                 __func__, dataLen);

  if (isTypeFEnableCommandSent && dataLen > NCI_LEN_IDX &&
      pData[NCI_GID_IDX] == TYPE_F_FILTER_RES_GID &&
      pData[NCI_OID_IDX] == TYPE_F_FILTER_RES_OID) {
    isTypeFEnableCommandSent = false;
    return NFCSTATUS_EXTN_FEATURE_SUCCESS;
  }
  return NFCSTATUS_EXTN_FEATURE_FAILURE;
}

NFCSTATUS LxDebugHandler::processExtnWrite(uint16_t *dataLen, uint8_t *pData) {
  NXPLOG_EXTNS_V(NXPLOG_ITEM_NXP_GEN_EXTN, "LxDebugHandler %s Enter ",
                 __func__);

  if (mLxDebugMngr->isEFDMStarted()) {
    vector<uint8_t> rfDiscCmd;
    rfDiscCmd.assign(pData, pData + (*dataLen));
    if (mLxDebugMngr->processRfDiscCmd(rfDiscCmd) == NFCSTATUS_EXTN_FEATURE_SUCCESS) {
      if (rfDiscCmd.size() <= NCI_MAX_DATA_LEN) {
        copy(rfDiscCmd.begin(), rfDiscCmd.end(), pData);
        *dataLen = static_cast<uint16_t>(rfDiscCmd.size() & 0xFFFFU);
        /* updated command should be send to controller */
        return NFCSTATUS_EXTN_FEATURE_SUCCESS_CONTINUE;
      } else {
        NXPLOG_EXTNS_E(NXPLOG_ITEM_NXP_GEN_EXTN,
                       "LxDebugHandler::%s dataLen mismatch", __func__);
      }
    }
  }
  return NFCSTATUS_EXTN_FEATURE_FAILURE;
}
