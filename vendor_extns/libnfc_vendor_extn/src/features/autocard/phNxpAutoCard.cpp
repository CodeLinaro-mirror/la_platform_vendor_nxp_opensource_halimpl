/******************************************************************************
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
 ******************************************************************************/

#include "phNxpAutoCard.h"

#define HCI_TRANSCEIVE_TIMEOUT 2000
#define NCI_GID_IDX 0
#define NCI_OID_IDX 1
#define NCI_LEN_IDX 2
#define HCI_PKT_HDR_IDX 3
#define HCI_MSG_HDR_IDX 4
#define MIN_NCI_PAYLOAD 2
#define CREDIT_NTF_CONN_ID_IDX 4
#define CREDIT_NTF_CREDITS_IDX 5
#define NCI_CORE_CREDIT_NTF 0x06
#define HCI_APDU_PIPE_ID 0x19
#define DEFAULT_MAX_WTX_COUNT 30
#define HCI_CHAIN_MASK 0x80
#define HCI_PIPE_ID_MASK 0x7F
#define HCI_MSG_TYPE_MASK 0xC0
#define HCI_MSG_INS_MASK 0x3F
#define INST_EVT_WTX 0x11
#define HCI_MSG_TYPE_EVT 1
#define HCI_MSG_TYPE_RSP 2
#define HCI_MSG_TYPE_INVALID 3
#define STATUS_MAX_WTX_REACHED 0xE0
#define NCI_GID(NciPkt) ((NciPkt[NCI_GID_IDX] & NCI_GID_MASK))
#define NCI_OID(NciPkt) ((NciPkt[NCI_OID_IDX] & NCI_OID_MASK))
#define HCI_UNCHAINED(NciPkt) ((NciPkt[HCI_PKT_HDR_IDX] & HCI_CHAIN_MASK) >> 7)
#define HCI_CHAINED(NciPkt) !HCI_UNCHAINED(NciPkt)
#define HCI_PIPE_ID(NciPkt) (NciPkt[HCI_PKT_HDR_IDX] & HCI_PIPE_ID_MASK)
#define HCI_MSG_TYPE(NciPkt)                                                   \
  ((NciPkt[HCI_MSG_HDR_IDX] & HCI_MSG_TYPE_MASK) >> 6)
#define HCI_MSG_INS(NciPkt) (NciPkt[HCI_MSG_HDR_IDX] & HCI_MSG_INS_MASK)
#define FRAME_HCI_MSG_HEADER(MsgType, Ins) ((MsgType << 6) | Ins)
#define CREDITS_AVAILABLE(NciPkt) (NciPkt[CREDIT_NTF_CREDITS_IDX])
#define INST_EVT_UNKNOWN 0x00

#define STR_MAX_TIME_OUT 50
#define STR_MAX_DEFAULT_VALUE 30
#define DEFAULT_PROFILE_MATCH_THR_VAL_IN_PERCENTAGE 80
#define STR_PHONE_ON_MW_SUPPORTED 0x01
#define STR_PHONE_ON_FW_SUPPORTED 0x02

std::unique_ptr<AutoCard> AutoCard::sAutoCard = nullptr;
std::mutex AutoCard::sAutoCardMutex;

AutoCard::AutoCard() {
  NXPLOG_EXTNS_D(NXPLOG_ITEM_NXP_GEN_EXTN, "AutoCard::%s Enter ", __func__);
  autoCardCmdType = 0;
  isPipeToBeCreated = false;
  isHciCmdSent = false;
  mFirstFragment = true;
  mWTX = false;
  mWtxCount = 0;
  mMaxWtxCount = DEFAULT_MAX_WTX_COUNT;
  mAutoCardEnableStatus = 0;
  mAutoCardCounters.clear();
  mLastSentCmd.clear();
  mResponseTimeout = std::chrono::milliseconds(0);
  mWaitForResponse = false;
  mIsStrPhoneOffEnabled = false;
  strMaxNoOfEvents = STR_MAX_DEFAULT_VALUE;
  strReaderSelectionTimeOut = STR_MAX_TIME_OUT;
  mStrEvtWeight = 5;
  mStrProfileMatchThreshold = DEFAULT_PROFILE_MATCH_THR_VAL_IN_PERCENTAGE;
  mTransitToPreSelectAidTime = STR_MAX_DEFAULT_VALUE;
  mStrPhoneOnSupport = 0;
  mIsPutAppletStatusBackEnabled = false;
}

AutoCard::~AutoCard() {
  NXPLOG_EXTNS_D(NXPLOG_ITEM_NXP_GEN_EXTN, "AutoCard::%s Enter ", __func__);
  mAutoCardEnableStatus = 0;
}

AutoCard *AutoCard::getInstance() {
  const std::lock_guard<std::mutex> lock(sAutoCardMutex);
  if (!sAutoCard) {
    sAutoCard = std::unique_ptr<AutoCard>(new AutoCard());
  }
  return sAutoCard.get();
}

NFCSTATUS AutoCard::phNxpNciHal_handleHciAutoCardRsp(uint8_t *rsp,
                                                     uint16_t rspLen) {
  uint8_t autocard_selection_mode = 0x00;

  if (PlatformAbstractionLayer::getInstance()->palGetChipType() != sn220u ||
      !mWaitForResponse) {
    return NFCSTATUS_FAILED;
  }

  if (!PlatformAbstractionLayer::getInstance()->palGetNxpNumValue(
          NAME_NXP_AUTOCARD_SELECTION_PHONE_OFF, &autocard_selection_mode,
          sizeof(autocard_selection_mode))) {
    return NFCSTATUS_FAILED;
  }
  if (autocard_selection_mode != AUTOCARD_FEATURE_ENABLED) {
    return NFCSTATUS_FAILED;
  }

  if (isCreditNtfForHci(rsp, rspLen)) {
    return NFCSTATUS_SUCCESS;
  } else if (isValidHciPacket(rsp, rspLen)) {
    return processHciPacket(rsp, rspLen);
  }

  return NFCSTATUS_FAILED;
}

bool AutoCard::isCreditNtfForHci(uint8_t *rsp, uint16_t rspLen) {
  (void)rspLen;
  if (rsp[NCI_GID_IDX] == 0x60 && rsp[NCI_OID_IDX] == NCI_CORE_CREDIT_NTF &&
      rsp[NCI_LEN_IDX] == 0x03 && rsp[CREDIT_NTF_CONN_ID_IDX] == 0x01 &&
      rsp[CREDIT_NTF_CREDITS_IDX] == 0x01) {
    return true;
  }
  return false;
}

bool AutoCard::isValidHciPacket(uint8_t *rsp, uint16_t rspLen) {
  // Expect at least 3 bytes NCI Header & 2 bytes HCI Header.
  if (rspLen < (NCI_HEADER_LEN + MIN_NCI_PAYLOAD)) {
    NXPLOG_EXTNS_E(NXPLOG_ITEM_NXP_GEN_EXTN, "is Not valid HCI Pkt");
    return false;
  }
  // Check if it is valid Event for apdu pipe
  if (NCI_GID(rsp) == 0x01 && NCI_OID(rsp) == 0x00 &&
      HCI_PIPE_ID(rsp) == HCI_APDU_PIPE_ID) {
    return true;
  }
  // Check if it is valid response for last sent packet.
  if (mLastSentCmd.size() > 0) {
    if (NCI_GID(mLastSentCmd) == NCI_GID(rsp) &&
        NCI_OID(mLastSentCmd) == NCI_OID(rsp) &&
        HCI_PIPE_ID(mLastSentCmd) == HCI_PIPE_ID(rsp)) {
      return true;
    }
  }
  // It is neither APDU PIPE EVT nor RESPONSE to LastSentCommand.
  // Treat it not a WiredSe Pkt
  return false;
}

NFCSTATUS AutoCard::processHciPacket(uint8_t *rsp, uint16_t rspLen) {
  if (!rsp || rspLen == 0) {
    return NFCSTATUS_FAILED;
  }

  const uint8_t pipeId = HCI_PIPE_ID(rsp);
  const bool isChained = HCI_CHAINED(rsp);
  int dataIdx = HCI_MSG_HDR_IDX;
  const uint8_t msgType = HCI_MSG_TYPE(rsp);
  const uint8_t inst = HCI_MSG_INS(rsp);

  const std::unique_lock lk(mRspMutex);

  switch (msgType) {
  case HCI_MSG_TYPE_RSP:
    if (mFirstFragment) {
      mResponse.pipeId = pipeId;
      mResponse.status = inst;
    }
    break;

  case HCI_MSG_TYPE_EVT:
    if (inst == INST_EVT_WTX) {
      if (mWtxCount < mMaxWtxCount) {
        mWtxCount++;
      } else {
        NXPLOG_EXTNS_E(NXPLOG_ITEM_NXP_GEN_EXTN,
                       "%s WTX count reached max (%u), holding at limit",
                       __func__, mWtxCount);
      }
      NXPLOG_EXTNS_E(NXPLOG_ITEM_NXP_GEN_EXTN,
                     "%s EVT_WTX received, WtxCount=%u", __func__, mWtxCount);
      mWTX = true;
      mRspCond.notify_one(); // Wake up waiting thread
      return NFCSTATUS_SUCCESS;
    }
    break;

  default:
    return NFCSTATUS_FAILED;
  }
  // Common data handling for RSP and EVT
  mResponse.data.insert(mResponse.data.end(), rsp + dataIdx, rsp + rspLen);
  if (!isChained) {
    mWaitForResponse = false;
    mRspCond.notify_one();
    mFirstFragment = true;
  } else {
    mFirstFragment = false;
  }

  return NFCSTATUS_SUCCESS;
}

NFCSTATUS AutoCard::sendHciCmd(std::vector<uint8_t> &data, HciRspPkt &rsp) {
  const std::vector<uint8_t> endOfApduCmd = {0x01, 0x00, 0x02, 0x99, 0x61};
  NFCSTATUS status = NFCSTATUS_FAILED;
  if (data.empty()) {
    return status;
  }
  const bool isChained = HCI_CHAINED(data.data());
  mResponseTimeout = std::chrono::milliseconds(HCI_TRANSCEIVE_TIMEOUT);

  // Cache last command for potential retransmission
  mLastSentCmd.insert(mLastSentCmd.end(), data.begin(), data.end());
  mWaitForResponse = true;

  status = PlatformAbstractionLayer::getInstance()->palNfcTmlWrite(data.data(),
                                                                   data.size());
  if (status != NFCSTATUS_SUCCESS) {
    const struct timespec sleep_time = {0, 10 * 1000 * 1000};
    nanosleep(&sleep_time, NULL);
    status = PlatformAbstractionLayer::getInstance()->palNfcTmlWrite(
        data.data(), data.size());
    if (status != NFCSTATUS_SUCCESS) {
      NXPLOG_EXTNS_E(NXPLOG_ITEM_NXP_GEN_EXTN, "Failed to write, status = %x",
                     status);
    }
  }

  if (status != NFCSTATUS_SUCCESS) {
    NXPLOG_EXTNS_E(NXPLOG_ITEM_NXP_GEN_EXTN, "Failed to write, status = %x",
                   status);
    mLastSentCmd.clear();
    return status;
  }

  if (data == endOfApduCmd) {
    // No response for End of APDU cmd.
    mLastSentCmd.clear();
    return NFCSTATUS_SUCCESS;
  }

  if (!isChained) {
    std::unique_lock lock(mRspMutex);
    mWtxCount = 0;

    // Wait for response or WTX events
    while (true) {
      mWTX = false; // Reset before wait
      if (!mRspCond.wait_for(lock, mResponseTimeout,
                             [this] { return !mWaitForResponse || mWTX; })) {
        ALOGE("Response timeout");
        mLastSentCmd.clear();
        return NFCSTATUS_FAILED;
      }

      if (!mWTX) {
        break; // Got response
      }

      mWtxCount++;
      if (mWtxCount >= mMaxWtxCount) {
        mLastSentCmd.clear();
        mWtxCount = 0;
        return STATUS_MAX_WTX_REACHED;
      }
    }

    // Copy response and cleanup
    rsp = mResponse;
    mResponse.pipeId = 0;
    mResponse.status = 0;
    mResponse.data.clear();
    mLastSentCmd.clear();
  }

  return NFCSTATUS_SUCCESS;
}

void AutoCard::phNxpNciHal_checkAndCreateApduPipe() {
  std::vector<uint8_t> powerLinkOnCmd = {0x22, 0x03, 0x02, 0xC0, 0x03};
  std::vector<uint8_t> modeSetCmd = {0x22, 0x01, 0x02, 0xC0, 0x01};
  std::vector<uint8_t> apduPipeStatusCmd = {0x20, 0x03, 0x03, 0x01, 0xA0, 0x23};
  std::vector<uint8_t> createPipeCmd = {0x01, 0x00, 0x05, 0x81,
                                        0x10, 0x11, 0xC0, 0x30};
  std::vector<uint8_t> openPipeCmd = {0x01, 0x00, 0x02, 0x99, 0x03};
  std::vector<uint8_t> hciEvtAbort = {0x01, 0x00, 0x02, 0x99, 0x51};
  std::vector<uint8_t> endOfApduCmd = {0x01, 0x00, 0x02, 0x99, 0x61};
  uint8_t rsp[PHNCI_MAX_DATA_LEN] = {0};
  uint16_t rsp_len = 0;
  bool isPipeOpenCmdSent = false;

  HciRspPkt hciRsp{};

  if (PlatformAbstractionLayer::getInstance()->palGetChipType() != sn220u ||
      !isPipeToBeCreated) {
    return;
  }

  isPipeToBeCreated = false;

  NFCSTATUS status = PlatformAbstractionLayer::getInstance()->palNfcSendExtCmd(
      powerLinkOnCmd.size(), powerLinkOnCmd.data(), &rsp_len, rsp);
  if (status != NFCSTATUS_SUCCESS || rsp_len != 4 || rsp[3] != 0x00) {
    return;
  }

  status = PlatformAbstractionLayer::getInstance()->palNfcSendExtCmd(
      modeSetCmd.size(), modeSetCmd.data(), &rsp_len, rsp);
  if (status != NFCSTATUS_SUCCESS || rsp_len != 4 || rsp[3] != 0x00) {
    goto disable_pwr_link;
  }

  status = PlatformAbstractionLayer::getInstance()->palNfcSendExtCmd(
      apduPipeStatusCmd.size(), apduPipeStatusCmd.data(), &rsp_len, rsp);
  if (status == NFCSTATUS_SUCCESS && rsp_len == 9 && rsp[8] == 0x00) {
    status = AutoCard::getInstance()->sendHciCmd(createPipeCmd, hciRsp);
    if (status != NFCSTATUS_SUCCESS || hciRsp.status != 0x00) {
      goto disable_pwr_link;
    }

    isPipeOpenCmdSent = true;
    status = AutoCard::getInstance()->sendHciCmd(openPipeCmd, hciRsp);
    if (status != NFCSTATUS_SUCCESS || hciRsp.status != 0x00) {
      goto disable_pwr_link;
    }

    status = AutoCard::getInstance()->sendHciCmd(hciEvtAbort, hciRsp);
    if (status != NFCSTATUS_SUCCESS || hciRsp.status != 0x00) {
      goto disable_pwr_link;
    }
  }
// Deactivate link
disable_pwr_link:
  powerLinkOnCmd[4] = 0x01;
  status = PlatformAbstractionLayer::getInstance()->palNfcSendExtCmd(
      powerLinkOnCmd.size(), powerLinkOnCmd.data(), &rsp_len, rsp);
  if (status != NFCSTATUS_SUCCESS)
    NXPLOG_EXTNS_E(NXPLOG_ITEM_NXP_GEN_EXTN,
                   "%s Deactivate power link failed.: %d", __func__, status);

  if (!isPipeOpenCmdSent) {
    return;
  }

  status = AutoCard::getInstance()->sendHciCmd(endOfApduCmd, hciRsp);
  if (status != NFCSTATUS_SUCCESS)
    NXPLOG_EXTNS_E(NXPLOG_ITEM_NXP_GEN_EXTN,
                   "%s Failed to send End of APDU: %d", __func__, status);

  mWaitForResponse = false;
}

bool AutoCard::sendStrPhoneOnOffCmd(bool enableStrAcsFeature,
                                    StrConfigAction action) {
  constexpr uint8_t STR_GET_CONFIG_INDEX = 0x05;
  constexpr uint8_t STR_PHONE_OFF_ENABLE_RSP_LEN = 0x05;

  constexpr uint8_t STR_CFG_PHONE_OFF_STR_BIT = (1U << 0);
  constexpr uint8_t STR_CFG_PHONE_ON_STR_BIT = (1U << 2);
  constexpr uint8_t STR_CFG_STR_ACS_PHONE_ON_BIT = (1U << 3);
  constexpr uint8_t STR_CFG_STR_ACS_PHONE_OFF_BIT = (1U << 4);
  constexpr uint8_t STR_CFG_RFU_BITS_MASK = 0xE2;

  uint8_t rsp[PHNCI_MAX_DATA_LEN] = {0};
  uint16_t rsp_len = 0;

  /* Get current NFCC configuration */
  std::vector<uint8_t> getStrConfigs = {0x2F, 0x43, 0x01,
                                        STR_GET_CONFIG_SUB_OID};

  NFCSTATUS status = PlatformAbstractionLayer::getInstance()->palNfcSendExtCmd(
      getStrConfigs.size(), getStrConfigs.data(), &rsp_len, rsp);

  bool validResponse =
      (status == NFCSTATUS_SUCCESS) && (rsp_len > (STR_GET_CONFIG_INDEX + 2)) &&
      (rsp[NCI_MSG_INDEX_FOR_FEATURE] == STR_GET_CONFIG_SUB_OID);

  uint8_t currentConfig = validResponse ? rsp[STR_GET_CONFIG_INDEX] : 0x00;

  /* Preserve RFU bits[7:5] */
  uint8_t newStrConfigVal = currentConfig & STR_CFG_RFU_BITS_MASK;

  /* ---------------- Phone-Off Configuration ---------------- */

  if (action == StrConfigAction::FEATURE_UPDATE) {
    if (enableStrAcsFeature && mIsStrPhoneOffEnabled) {
      // Enable Phone-Off STR/ACS-Prop
      newStrConfigVal |= STR_CFG_STR_ACS_PHONE_OFF_BIT;
      newStrConfigVal |= STR_CFG_PHONE_OFF_STR_BIT;
    }
    if (enableStrAcsFeature &&
        (mStrPhoneOnSupport == STR_PHONE_ON_FW_SUPPORTED)) {
      newStrConfigVal |= STR_CFG_STR_ACS_PHONE_ON_BIT;
      newStrConfigVal |= STR_CFG_PHONE_ON_STR_BIT;
    }
  } else {  // BOOT_SYNC
    bool phoneOffConfigured = (currentConfig & STR_CFG_PHONE_OFF_STR_BIT);
    if (phoneOffConfigured && mIsStrPhoneOffEnabled) {
      // Restore configuration after reboot
      newStrConfigVal |= STR_CFG_STR_ACS_PHONE_OFF_BIT;
      newStrConfigVal |= STR_CFG_PHONE_OFF_STR_BIT;
    }

    bool phoneOnConfigured = (currentConfig & STR_CFG_PHONE_ON_STR_BIT);
    if (phoneOnConfigured &&
        (mStrPhoneOnSupport == STR_PHONE_ON_FW_SUPPORTED)) {
      newStrConfigVal |= STR_CFG_STR_ACS_PHONE_ON_BIT;
      newStrConfigVal |= STR_CFG_PHONE_ON_STR_BIT;
    }
  }

  bool updateRequired = !validResponse;

  if (validResponse) {
    updateRequired =
        (newStrConfigVal != rsp[STR_GET_CONFIG_INDEX]) ||
        (rsp[STR_GET_CONFIG_INDEX + 1] != strReaderSelectionTimeOut) ||
        (rsp[STR_GET_CONFIG_INDEX + 2] != strMaxNoOfEvents);
  }

  if (!updateRequired) {
    NXPLOG_EXTNS_D(NXPLOG_ITEM_NXP_GEN_EXTN,
                   "%s: STR/ACS-Prop configuration already up-to-date",
                   __func__);
    return true;
  }

  std::vector<uint8_t> setStrAutoSelection = {0x2F,
                                              0x43,
                                              0x04,
                                              STR_SET_CONFIG_SUB_OID,
                                              newStrConfigVal,
                                              strReaderSelectionTimeOut,
                                              strMaxNoOfEvents};

  status = PlatformAbstractionLayer::getInstance()->palNfcSendExtCmd(
      setStrAutoSelection.size(), setStrAutoSelection.data(), &rsp_len, rsp);

  validResponse = (status == NFCSTATUS_SUCCESS) &&
                  (rsp_len == STR_PHONE_OFF_ENABLE_RSP_LEN) &&
                  (rsp[NCI_MSG_INDEX_FOR_FEATURE] == STR_SET_CONFIG_SUB_OID);

  if (!validResponse) {
    NXPLOG_EXTNS_E(NXPLOG_ITEM_NXP_GEN_EXTN,
                   "%s: Failed to update STR_ACS configuration", __func__);
  }

  return validResponse;
}

void AutoCard::phNxpNciHal_updateStrAutocardPhoneOffConfig() {
  constexpr uint8_t FEATURE_ENABLED = 0x01;

  uint8_t strConfigVal = 0x00;
  uint8_t rsp[PHNCI_MAX_DATA_LEN] = {0};
  uint16_t rsp_len = 0;

  strMaxNoOfEvents = STR_MAX_DEFAULT_VALUE;
  strReaderSelectionTimeOut = STR_MAX_TIME_OUT;

  if (PlatformAbstractionLayer::getInstance()->palGetNxpNumValue(
          NAME_NXP_MAX_NO_RF_EVENTS, &strMaxNoOfEvents,
          sizeof(strMaxNoOfEvents))) {
    if (strMaxNoOfEvents > STR_MAX_DEFAULT_VALUE) {
      strMaxNoOfEvents = STR_MAX_DEFAULT_VALUE;
    }
  }

  if (PlatformAbstractionLayer::getInstance()->palGetNxpNumValue(
          NAME_NXP_STR_READER_SELECTION_TIMEOUT, &strReaderSelectionTimeOut,
          sizeof(strReaderSelectionTimeOut))) {
    if (strReaderSelectionTimeOut > STR_MAX_TIME_OUT) {
      strReaderSelectionTimeOut = STR_MAX_TIME_OUT;
    }
  }

  std::vector<uint8_t> setEvtWeight = {
      0x2F, 0x43, 0x02, STR_CMD_SET_TIME_DIFF_WEIGHT, mStrEvtWeight};
  NFCSTATUS status = PlatformAbstractionLayer::getInstance()->palNfcSendExtCmd(
      setEvtWeight.size(), setEvtWeight.data(), &rsp_len, rsp);

  std::vector<uint8_t> setMatchThreshold = {0x2F, 0x43, 0x02,
                                            STR_CMD_SET_PROFILE_MATCH_THRESHOLD,
                                            mStrProfileMatchThreshold};
  status = PlatformAbstractionLayer::getInstance()->palNfcSendExtCmd(
      setMatchThreshold.size(), setMatchThreshold.data(), &rsp_len, rsp);

  std::vector<uint8_t> setTransTime = {0x2F, 0x43, 0x02,
                                       STR_CMD_SET_PROFILE_TRANSITION_TIMER,
                                       mTransitToPreSelectAidTime};
  status = PlatformAbstractionLayer::getInstance()->palNfcSendExtCmd(
      setTransTime.size(), setTransTime.data(), &rsp_len, rsp);

  constexpr bool enableStrPhoneOnFeature = false;

  if (!sendStrPhoneOnOffCmd(enableStrPhoneOnFeature,
                            StrConfigAction::BOOT_SYNC)) {
    NXPLOG_EXTNS_E(NXPLOG_ITEM_NXP_GEN_EXTN,
                   "%s: Failed to update STR_ACS configuration", __func__);
  }
}

bool AutoCard::isFwSupportStr() {
  const auto fwRsp = NciStateMonitor::getInstance()->getFwVersion();

  if (fwRsp.size() <= 2) {
    return false;
  }

  const uint32_t fwVer = (((uint32_t)fwRsp[0]) << 16U) |
                         (((uint32_t)fwRsp[1]) << 8U) | ((uint32_t)fwRsp[2]);

  switch (PlatformAbstractionLayer::getInstance()->palGetChipType()) {
    case sn300u:
      return fwVer >= DEFAULT_STR_PHONEOFF_SUPPORT_SN300_MIN_FW_VER;

    case sn220u:
      return fwVer >= DEFAULT_STR_PHONEOFF_SUPPORT_SN220_MIN_FW_VER;

    default:
      return false;
  }
}

void AutoCard::phNxpNciHal_getAutoCardConfig() {
  constexpr uint8_t AUTOCARD_FEATURE_CONFIG_GET_INDEX = 0x05;
  constexpr uint8_t AUTOCARD_GET_CNT_RSP_LEN = 12;
  constexpr uint8_t AUTOCARD_GET_TIMER_RSP_LEN = 6;
  constexpr uint8_t COUNTER_START_INDEX = 6;
  constexpr uint8_t NO_OF_CNT_TO_UPDATE = 6;
  constexpr uint8_t AUTOCARD_TIMER_GET_INDEX = 0x05;
  constexpr uint8_t AUTOCARD_TIMER_GET_STATUS_INDEX = 0x04;
  constexpr uint8_t FEATURE_ENABLED = 0x01;

  uint8_t rsp[PHNCI_MAX_DATA_LEN] = {0};
  uint16_t rsp_len = 0;

  if ((PlatformAbstractionLayer::getInstance()->palGetChipType() != sn220u) &&
      (PlatformAbstractionLayer::getInstance()->palGetChipType() != sn300u)) {
    return;
  }

  uint8_t autocard_selection_mode = 0x00;
  if (!PlatformAbstractionLayer::getInstance()->palGetNxpNumValue(
          NAME_NXP_AUTOCARD_SELECTION_PHONE_OFF, &autocard_selection_mode,
          sizeof(autocard_selection_mode))) {
    return;
  }

  if (autocard_selection_mode != AUTOCARD_FEATURE_ENABLED) {
    return;
  }

  uint8_t value = 0x00;
  mIsPutAppletStatusBackEnabled = false;
  if (PlatformAbstractionLayer::getInstance()->palGetNxpNumValue(
          NAME_NXP_AUTOCARD_PUT_APPLET_STATUS_BACK, &value, sizeof(value))) {
    if (value == AUTOCARD_FEATURE_ENABLED) {
      mIsPutAppletStatusBackEnabled = true;
    }
  }

  mIsStrPhoneOffEnabled = false;
  mStrPhoneOnSupport = 0;
  mStrEvtWeight = 5;
  mStrProfileMatchThreshold = DEFAULT_PROFILE_MATCH_THR_VAL_IN_PERCENTAGE;
  mTransitToPreSelectAidTime = STR_MAX_DEFAULT_VALUE;
  /* Read Str Acs Phone OFF support */
  value = 0;
  if (PlatformAbstractionLayer::getInstance()->palGetNxpNumValue(
          NAME_NXP_STR_ACS_ENABLE_PHONE_OFF, &value, sizeof(value))) {
    mIsStrPhoneOffEnabled = (value == FEATURE_ENABLED);
  }

  /* Read Str ACS Phone ON support */
  value = 0;
  if (PlatformAbstractionLayer::getInstance()->palGetNxpNumValue(
          NAME_NXP_STR_ACS_ENABLE_PHONE_ON, &value, sizeof(value))) {
    mStrPhoneOnSupport = value;
  }

  value = 0;
  if (PlatformAbstractionLayer::getInstance()->palGetNxpNumValue(
          NAME_NXP_STR_TIME_DIFF_WEIGHTAGE, &value, sizeof(value))) {
    mStrEvtWeight = value;
  }

  value = 0;
  if (PlatformAbstractionLayer::getInstance()->palGetNxpNumValue(
          NAME_NXP_STR_PROFILE_MATCH_THRESHOLD, &value, sizeof(value))) {
    constexpr uint8_t minProfileMatchThreshold = 10;
    constexpr uint8_t maxProfileMatchThreshold = 99;
    if (value < minProfileMatchThreshold || value > maxProfileMatchThreshold)
      value = DEFAULT_PROFILE_MATCH_THR_VAL_IN_PERCENTAGE;

    mStrProfileMatchThreshold = value;
  }

  value = 0;
  if (!PlatformAbstractionLayer::getInstance()->palGetNxpNumValue(
          NAME_NXP_TRANSIT_TO_PRE_SELECT_AID_TIMER, &value, sizeof(value))) {
    mTransitToPreSelectAidTime = value;
  }

  if (isFwSupportStr()) {
    phNxpNciHal_updateStrAutocardPhoneOffConfig();
  } else {
    NXPLOG_EXTNS_E(NXPLOG_ITEM_NXP_GEN_EXTN,
                   "%s: FW not supported for STR Phone Off detection feature",
                   __func__);
  }

  isPipeToBeCreated = true;

  std::vector<uint8_t> getAutoCardCounters = {0x2F, 0x43, 0x01, 0x02};
  NFCSTATUS status = PlatformAbstractionLayer::getInstance()->palNfcSendExtCmd(
      getAutoCardCounters.size(), getAutoCardCounters.data(), &rsp_len, rsp);

  bool validResponse =
      (status == NFCSTATUS_SUCCESS) && (rsp_len == AUTOCARD_GET_CNT_RSP_LEN) &&
      (rsp[NCI_MSG_INDEX_FOR_FEATURE] == AUTOCARD_GET_COUNTERS_SUB_OID);

  if (!validResponse) {
    return;
  }

  mAutoCardEnableStatus = rsp[AUTOCARD_FEATURE_CONFIG_GET_INDEX];

  mAutoCardCounters.assign(rsp + COUNTER_START_INDEX,
                           rsp + COUNTER_START_INDEX + NO_OF_CNT_TO_UPDATE);

  uint8_t buffer[CNT_CONFIG_BUFF_MAX_SIZE] = {0};
  const unsigned long bufflen = CNT_CONFIG_BUFF_MAX_SIZE;
  long retlen = 0;

  const int isFound =
      PlatformAbstractionLayer::getInstance()->palGetNxpByteArrayValue(
          NAME_NXP_AUTOCARD_COUNTERS, reinterpret_cast<char *>(buffer), bufflen,
          &retlen);
  if (isFound > 0 && retlen == NO_OF_CNT_TO_UPDATE) {
    std::vector<uint8_t> readConfCnt(buffer, buffer + NO_OF_CNT_TO_UPDATE);
    if ((readConfCnt != mAutoCardCounters) ||
        (mAutoCardEnableStatus != 0x00 &&
         mStrPhoneOnSupport == STR_PHONE_ON_FW_SUPPORTED)) {
      std::vector<uint8_t> setAutoCardCounters = {0x2F, 0x43, 0x08, 0x01, 0x00};
      setAutoCardCounters.insert(setAutoCardCounters.end(), readConfCnt.begin(),
                                 readConfCnt.end());
      if (mIsPutAppletStatusBackEnabled) {
        mAutoCardEnableStatus |= 0x02;
      } else {
        mAutoCardEnableStatus &= ~0x02;
      }

      if (mStrPhoneOnSupport == STR_PHONE_ON_FW_SUPPORTED)
        mAutoCardEnableStatus = 0x00;
      setAutoCardCounters[NCI_MSG_INDEX_FEATURE_VALUE] = mAutoCardEnableStatus;

      status = PlatformAbstractionLayer::getInstance()->palNfcSendExtCmd(
          setAutoCardCounters.size(), setAutoCardCounters.data(), &rsp_len,
          rsp);
      if (status == NFCSTATUS_SUCCESS) {
        mAutoCardCounters = readConfCnt;
      }
    }
  }

  uint8_t autocard_timer_val = 0x00;
  if (!PlatformAbstractionLayer::getInstance()->palGetNxpNumValue(
          NAME_NXP_AUTOCARD_AID_SWITCH_TIME, &autocard_timer_val,
          sizeof(autocard_timer_val)) ||
      !autocard_timer_val) {
    return;
  }
  std::vector<uint8_t> getTimerValue = {0x2F, 0x43, 0x01, 0x08};
  status = PlatformAbstractionLayer::getInstance()->palNfcSendExtCmd(
      getTimerValue.size(), getTimerValue.data(), &rsp_len, rsp);
  validResponse =
      (status == NFCSTATUS_SUCCESS) &&
      (rsp_len == AUTOCARD_GET_TIMER_RSP_LEN) &&
      (rsp[NCI_MSG_INDEX_FOR_FEATURE] == AUTOCARD_GET_TIMER_SUB_OID) &&
      (rsp[AUTOCARD_TIMER_GET_STATUS_INDEX] == AUTOCARD_STATUS_SUCCESS);

  if (!validResponse) {
    return;
  }
  if (rsp[AUTOCARD_TIMER_GET_INDEX] == autocard_timer_val) {
    return;
  }
  std::vector<uint8_t> setTimerValue = {0x2F, 0x43, 0x02, 0x07,
                                        autocard_timer_val};
  status = PlatformAbstractionLayer::getInstance()->palNfcSendExtCmd(
      setTimerValue.size(), setTimerValue.data(), &rsp_len, rsp);
  if (status != NFCSTATUS_SUCCESS)
    NXPLOG_EXTNS_E(NXPLOG_ITEM_NXP_GEN_EXTN,
                   "%s Set autocard timer value failed. Error: %d", __func__,
                   status);
}

NFCSTATUS AutoCard::handleVendorNciRspNtf(uint16_t dataLen, uint8_t *pData) {
  NXPLOG_EXTNS_V(NXPLOG_ITEM_NXP_GEN_EXTN, "AutoCard:: %s Enter ", __func__);

  if (AutoCard::getInstance()->phNxpNciHal_handleHciAutoCardRsp(
          pData, dataLen) == NFCSTATUS_SUCCESS) {
    NXPLOG_EXTNS_D(NXPLOG_ITEM_NXP_GEN_EXTN, "%s => %d, HCI Autocard Packet",
                   __func__, __LINE__);
    return NFCSTATUS_EXTN_FEATURE_SUCCESS;
  }

  if (((mAutoCardEnableStatus & STR_ACS_FEATURE_ENABLE_STATUS) ==
       STR_ACS_FEATURE_ENABLE_STATUS) &&
      dataLen > RF_ACT_CMD_AID_INDEX &&
      pData[NCI_GID_INDEX] == (NCI_MT_NTF | NCI_GID_RF_MANAGE) &&
      pData[NCI_OID_INDEX] == NCI_MSG_RF_EE_ACTION &&
      pData[NCI_MSG_INDEX_FOR_FEATURE] == NCI_ROUTE_ESE_ID) {
    std::vector<uint8_t> eSEActivatedNTF = {
        (NCI_MT_NTF | NCI_GID_PROP),  NCI_ROW_MAINLINE_OID,
        AUTOCARD_HEADER_LEN,          AUTOCARD_FEATURE_SUB_GID,
        AUTOCARD_HEADER_LEN,          AUTOCARD_SET_APPLET_STATUS_SUB_OID,
        AUTOCARD_AID_ACTIVATED_STATUS};
    uint8_t aidLen = pData[RF_ACT_CMD_AID_INDEX];
    // AID length, NCI header and 2 bytes of applet sub oid and activated
    // status.
    eSEActivatedNTF[NCI_MSG_LEN_INDEX] = static_cast<uint8_t>(
        (pData[RF_ACT_CMD_AID_INDEX] + 2U + AUTOCARD_HEADER_LEN) & 0xFFU);
    // Updating length byte of Prop ntf.
    eSEActivatedNTF[4] =
        static_cast<uint8_t>(((uint32_t)aidLen + AUTOCARD_HEADER_LEN) & 0xFFU);
    size_t requiredLen =
        static_cast<size_t>(RF_ACT_CMD_AID_INDEX) + 1U + aidLen;
    if (dataLen < requiredLen) return NFCSTATUS_EXTN_FEATURE_FAILURE;

    eSEActivatedNTF.insert(eSEActivatedNTF.end(),
                           pData + RF_ACT_CMD_AID_INDEX + 1,
                           pData + RF_ACT_CMD_AID_INDEX + 1 + aidLen);
    PlatformAbstractionLayer::getInstance()->palSendNfcDataCallback(
        eSEActivatedNTF.size(), &eSEActivatedNTF[0]);
    NXPLOG_EXTNS_I(NXPLOG_ITEM_NXP_GEN_EXTN, "AutoCard::%s Activated ntf",
                   __func__);
    return NFCSTATUS_EXTN_FEATURE_FAILURE;
  }

  if ((pData[NCI_GID_INDEX] != (NCI_MT_RSP | NCI_GID_PROP) &&
       (pData[NCI_GID_INDEX] != (NCI_MT_NTF | NCI_GID_PROP))) ||
      (pData[NCI_OID_INDEX] != AUTOCARD_FW_API_OID) ||
      ((dataLen > AUTOCARD_STATUS_INDEX) && (pData[3] > STR_MAX_SUB_OID_VAL))) {
    return NFCSTATUS_EXTN_FEATURE_FAILURE;
  }

  if (pData[NCI_GID_INDEX] == (NCI_MT_NTF | NCI_GID_PROP)) {
    std::vector<uint8_t> autocardNtf = {
        (NCI_MT_NTF | NCI_GID_PROP), NCI_ROW_MAINLINE_OID, AUTOCARD_PAYLOAD_LEN,
        AUTOCARD_FEATURE_SUB_GID};
    autocardNtf[NCI_MSG_LEN_INDEX] = static_cast<uint8_t>(
        ((pData[NCI_MSG_LEN_INDEX]) + (uint32_t)AUTOCARD_HEADER_LEN) & 0xFFU);
    autocardNtf.insert(autocardNtf.end(), pData + NCI_MSG_LEN_INDEX,
                       pData + dataLen);
    PlatformAbstractionLayer::getInstance()->palSendNfcDataCallback(
        autocardNtf.size(), &autocardNtf[0]);
    NXPLOG_EXTNS_I(NXPLOG_ITEM_NXP_GEN_EXTN, "AutoCard::%s handled NciRspNtf",
                   __func__);
    return NFCSTATUS_EXTN_FEATURE_SUCCESS;
  }
  const uint8_t status = (dataLen > AUTOCARD_STATUS_INDEX)
                             ? pData[AUTOCARD_STATUS_INDEX]
                             : pData[3];
  std::vector<uint8_t> autocardRsp = {
      (NCI_MT_RSP | NCI_GID_PROP), NCI_ROW_MAINLINE_OID, AUTOCARD_PAYLOAD_LEN,
      AUTOCARD_FEATURE_SUB_GID};

  if (status != NFCSTATUS_SUCCESS) {
    NXPLOG_EXTNS_E(NXPLOG_ITEM_NXP_GEN_EXTN,
                   "%s Set autocard failed. Error: %d", __func__, status);
    autocardRsp.push_back(AUTOCARD_HEADER_LEN);
    autocardRsp.push_back(AutoCard::getInstance()->autoCardCmdType);
    autocardRsp.push_back(status);
  } else {
    autocardRsp[NCI_MSG_LEN_INDEX] = static_cast<uint8_t>(
        ((pData[NCI_MSG_LEN_INDEX]) + (uint32_t)AUTOCARD_HEADER_LEN) & 0xFFU);
    autocardRsp.insert(autocardRsp.end(), pData + NCI_MSG_LEN_INDEX,
                       pData + dataLen);
    if (autocardRsp[AUTOCARD_SUB_OID_INDEX] == AUTOCARD_SET_COUNTERS_SUB_OID) {
      autocardRsp[AUTOCARD_SUB_OID_INDEX] =
          AutoCard::getInstance()->autoCardCmdType;
    }
  }
  PlatformAbstractionLayer::getInstance()->palSendNfcDataCallback(
      autocardRsp.size(), &autocardRsp[0]);
  NXPLOG_EXTNS_I(NXPLOG_ITEM_NXP_GEN_EXTN, "AutoCard::%s handled NciRspNtf",
                 __func__);
  return NFCSTATUS_EXTN_FEATURE_SUCCESS;
}

NFCSTATUS AutoCard::handleVendorNciMessage(uint16_t dataLen, uint8_t* pData) {
  if (pData == nullptr || !isAutoCardCommand(dataLen, pData)) {
    return NFCSTATUS_EXTN_FEATURE_FAILURE;
  }

  if (dataLen <= AUTOCARD_SUB_OID_INDEX) return NFCSTATUS_EXTN_FEATURE_FAILURE;

  const uint8_t subOid = pData[AUTOCARD_SUB_OID_INDEX];

  autoCardCmdType = subOid;

  if (AUTOCARD_STATUS_SUCCESS == getAutoCardConfigValues(subOid))
    return NFCSTATUS_EXTN_FEATURE_SUCCESS;

  const bool fwSupportsStr = isFwSupportStr();
  if (subOid >= STR_START_STOP_CMD && subOid <= STR_MAX_SUB_OID_VAL &&
      !fwSupportsStr) {
    sendAutoCardResponse(subOid, AUTOCARD_STATUS_CMD_FAIL);
    return NFCSTATUS_EXTN_FEATURE_SUCCESS;
  }

  const uint8_t validationStatus = validateAutocardRequest(subOid);

  if (validationStatus != AUTOCARD_STATUS_SUCCESS) {
    sendAutoCardResponse(subOid, validationStatus);
    return NFCSTATUS_EXTN_FEATURE_SUCCESS;
  }

  std::vector<uint8_t> cmd(pData, pData + dataLen);
  // Build the command here
  cmd[NCI_OID_INDEX] = AUTOCARD_FW_API_OID;
  if (cmd[NCI_MSG_LEN_INDEX] > 0) {
    cmd[NCI_MSG_LEN_INDEX]--;
  } else {
    NXPLOG_EXTNS_D(NXPLOG_ITEM_NXP_GEN_EXTN,
                   "AutoCard::%s Invalid NCI MSG Length ", __func__);
  }
  cmd.erase(cmd.begin() + NCI_MSG_INDEX_FOR_FEATURE);

  if (isFeatureControlCmd(subOid)) {
    const bool strAcsEnableFlag =
        (dataLen > STR_ACS_FEATURE_STATUS_INDEX) &&
        (pData[STR_ACS_FEATURE_STATUS_INDEX] == STR_ACS_FEATURE_ENABLE_STATUS);

    if (fwSupportsStr) {
      if (mStrPhoneOnSupport == STR_PHONE_ON_FW_SUPPORTED) {
        const bool status = sendStrPhoneOnOffCmd(
            strAcsEnableFlag, StrConfigAction::FEATURE_UPDATE);

        sendAutoCardResponse(subOid, status ? AUTOCARD_STATUS_SUCCESS
                                            : AUTOCARD_STATUS_CMD_FAIL);
        return NFCSTATUS_EXTN_FEATURE_SUCCESS;
      }

      if (mStrPhoneOnSupport == STR_PHONE_ON_MW_SUPPORTED) {
        sendStrPhoneOnOffCmd(strAcsEnableFlag, StrConfigAction::FEATURE_UPDATE);
      }
    }
    if (isAutocardAlreadyEnabled(dataLen, pData, subOid)) {
      sendAutoCardResponse(subOid, AUTOCARD_STATUS_SUCCESS);
      return NFCSTATUS_EXTN_FEATURE_SUCCESS;
    }

    updateFeatureStatus(dataLen, pData, subOid);

    if (AUTOCARD_STATUS_SUCCESS != appendAutocardCounterConfig(cmd)) {
      sendAutoCardResponse(subOid, AUTOCARD_STATUS_CMD_FAIL);
      return NFCSTATUS_EXTN_FEATURE_SUCCESS;
    }
  }

  if (PlatformAbstractionLayer::getInstance()->palenQueueWrite(
          cmd.data(), cmd.size()) != NFCSTATUS_SUCCESS) {
    sendAutoCardResponse(subOid, AUTOCARD_STATUS_CMD_FAIL);
  }

  return NFCSTATUS_EXTN_FEATURE_SUCCESS;
}

void AutoCard::sendAutoCardResponse(uint8_t subOid, uint8_t status) {
  auto* pal = PlatformAbstractionLayer::getInstance();

  const std::vector<uint8_t> rsp = {
      static_cast<uint8_t>(NCI_MT_RSP | NCI_GID_PROP),
      NCI_ROW_MAINLINE_OID,
      AUTOCARD_PAYLOAD_LEN,
      AUTOCARD_FEATURE_SUB_GID,
      AUTOCARD_HEADER_LEN,
      subOid,
      status};

  pal->palSendNfcDataCallback(rsp.size(), rsp.data());
}

uint8_t AutoCard::getAutoCardConfigValues(uint8_t subOid) {
  auto* pal = PlatformAbstractionLayer::getInstance();
  uint8_t retval;
  bool isValidReq = false;
  constexpr uint8_t STR_PHONE_OFF_MASK = 0x10;
  NXPLOG_EXTNS_D(NXPLOG_ITEM_NXP_GEN_EXTN, "AutoCard::%s Enter suboid:%02x ",
                 __func__, subOid);
  switch (subOid) {
    case GET_STR_ACS_FEATURE_STATUS:
      retval = mStrPhoneOnSupport;
      if(mIsStrPhoneOffEnabled)
        retval |= STR_PHONE_OFF_MASK;

      isValidReq = true;
      break;
    case STR_CMD_GET_TIME_DIFF_WEIGHT:
      retval = mStrEvtWeight;
      isValidReq = true;
      break;
    case STR_CMD_GET_PROFILE_MATCH_THRESHOLD:
      retval = mStrProfileMatchThreshold;
      isValidReq = true;
      break;
    case STR_CMD_GET_PROFILE_TRANSITION_TIMER:
      retval = mTransitToPreSelectAidTime;
      isValidReq = true;
      NXPLOG_EXTNS_D(NXPLOG_ITEM_NXP_GEN_EXTN,
                     "AutoCard::%s STR_GET_TRANS_TIMER_VAL ", __func__);
      break;
  }
  if (isValidReq == true) {
    const std::vector<uint8_t> rsp = {
        static_cast<uint8_t>(NCI_MT_RSP | NCI_GID_PROP),
        NCI_ROW_MAINLINE_OID,
        AUTOCARD_PAYLOAD_LEN + 1,
        AUTOCARD_FEATURE_SUB_GID,
        AUTOCARD_HEADER_LEN + 1,
        subOid,
        AUTOCARD_STATUS_SUCCESS,
        retval};

    pal->palSendNfcDataCallback(rsp.size(), rsp.data());
    return AUTOCARD_STATUS_SUCCESS;
  }
  return AUTOCARD_STATUS_CMD_FAIL;
}

uint8_t AutoCard::validateAutocardRequest(uint8_t subOid) {
  auto* pal = PlatformAbstractionLayer::getInstance();

  if (subOid == SET_STR_ACS_FEATURE_ENABLE ||
      ((mAutoCardEnableStatus & STR_ACS_FEATURE_ENABLE_STATUS) ==
       STR_ACS_FEATURE_ENABLE_STATUS)) {
    return AUTOCARD_STATUS_SUCCESS;
  }

  const uint8_t chipType = pal->palGetChipType();
  const bool readerProfileCmd = (subOid > STR_MAX_SUB_OID_VAL);

  if ((chipType != sn220u && chipType != sn300u) || readerProfileCmd) {
    return AUTOCARD_STATUS_FEATURE_NOT_SUPPORTED;
  }

  uint8_t selectionMode = 0;

  if (!pal->palGetNxpNumValue(NAME_NXP_AUTOCARD_SELECTION_PHONE_OFF,
                              &selectionMode, sizeof(selectionMode))) {
    return AUTOCARD_STATUS_NOT_CONFIGURED;
  }

  return AUTOCARD_STATUS_SUCCESS;
}

uint8_t AutoCard::appendAutocardCounterConfig(std::vector<uint8_t>& cmd) {
  if (cmd.size() < NCI_MSG_INDEX_FEATURE_VALUE) return AUTOCARD_STATUS_CMD_FAIL;

  cmd[NCI_MSG_INDEX_FOR_FEATURE] = AUTOCARD_SET_COUNTERS_SUB_OID;

  cmd[NCI_MSG_LEN_INDEX] += CNT_CONFIG_BUFF_MAX_SIZE;

  cmd[NCI_MSG_INDEX_FEATURE_VALUE] = mAutoCardEnableStatus;

  cmd.insert(cmd.end(), mAutoCardCounters.begin(), mAutoCardCounters.end());

  return AUTOCARD_STATUS_SUCCESS;
}

void AutoCard::updateFeatureStatus(uint16_t dataLen, const uint8_t* pData,
                                   uint8_t subOid) {
  if (subOid == AUTOCARD_FEATURE_ENABLE_SUB_OID) {
    mAutoCardEnableStatus = AUTOCARD_FEATURE_ENABLED;

    if (mIsPutAppletStatusBackEnabled) {
      mAutoCardEnableStatus |= 0x02;
    } else {
      mAutoCardEnableStatus &= (~0x02U & 0xFFU);
    }
  } else if (subOid == SET_STR_ACS_FEATURE_ENABLE) {
    mAutoCardEnableStatus = pData[dataLen - 1];
  } else {
    mAutoCardEnableStatus = 0;
  }
}

bool AutoCard::isFeatureControlCmd(uint8_t subOid) const {
  return subOid == AUTOCARD_FEATURE_ENABLE_SUB_OID ||
         subOid == AUTOCARD_FEATURE_DISABLE_SUB_OID ||
         subOid == SET_STR_ACS_FEATURE_ENABLE;
}

bool AutoCard::isAutocardAlreadyEnabled(uint16_t dataLen, const uint8_t* pData,
                                        uint8_t subOid) const {
  const bool autoCardEnabled =
      ((mAutoCardEnableStatus & AUTOCARD_FEATURE_ENABLED) ==
       AUTOCARD_FEATURE_ENABLED);

  const bool strAcsEnabled =
      (dataLen > STR_ACS_FEATURE_STATUS_INDEX) &&
      ((mAutoCardEnableStatus & STR_ACS_FEATURE_ENABLE_STATUS) ==
       STR_ACS_FEATURE_ENABLE_STATUS) &&
      (pData[STR_ACS_FEATURE_STATUS_INDEX] == STR_ACS_FEATURE_ENABLE_STATUS);

  return (subOid == AUTOCARD_FEATURE_ENABLE_SUB_OID && autoCardEnabled &&
          !strAcsEnabled) ||
         (subOid == SET_STR_ACS_FEATURE_ENABLE && strAcsEnabled &&
          !autoCardEnabled);
}

bool AutoCard::isAutoCardCommand(uint16_t dataLen, const uint8_t* pData) const {
  return (dataLen > NCI_MSG_INDEX_FEATURE_VALUE) &&
         (pData[NCI_GID_INDEX] == (NCI_MT_CMD | NCI_GID_PROP)) &&
         (pData[NCI_OID_INDEX] == NCI_ROW_PROP_OID_VAL) &&
         (pData[NCI_MSG_INDEX_FOR_FEATURE] == AUTOCARD_FEATURE_SUB_GID) &&
         (pData[AUTOCARD_SUB_OID_INDEX] <= STR_MAX_SUB_OID_VAL);
}
