/*
 *
 *  The original Work has been changed by NXP.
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
 */

#ifndef SelfTest_H
#define SelfTest_H

#include <stdint.h>
#include <condition_variable>
#include <iostream>
#include <mutex>
#include <string>
#include <vector>
#include "IEventHandler.h"

#define NFC_WRITE(pData, len) \
  NfcExtensionWriter::getInstance()->write(pData, len)

typedef enum : uint8_t {
  TRANSC_A = 0x00,
  TRANSC_B,
} SELFTEST_TRANSC_t;

typedef enum : uint8_t {
  TRANSC_INIT,
  TRANSC_W4_SET_CONF_RESP,
  TRANSC_W4_READER_PROF_SEL_RESP,
  TRANSC_W4_DISC_MAP_RESP,
  TRANSC_W4_DISC_START_RESP,
  TRANSC_W4_RF_ACT_DEACT_NTF,
  TRANSC_COMPLETE,
  TRANSC_W4_DISC_STOP_RESP,
} TRANSAC_SELFTEST_STATE_t;

class SelfTest {
 public:
  /**
   * @brief Get the singleton instance of Mpos.
   * @return SelfTest* Pointer to the instance.
   */
  static SelfTest* getInstance();

  /**
   * @brief starts the transac A or B selftest by
   * starting the specific discovery with required configs
   * successfully
   */
  void startTransAB(SELFTEST_TRANSC_t type);

  /**
   * @brief handles the vendor NCI response and notification
   * @return returns NFCSTATUS_EXTN_FEATURE_SUCCESS, if it is vendor specific
   * feature and handled by extension library otherwise
   * NFCSTATUS_EXTN_FEATURE_FAILURE.
   *
   */
  NFCSTATUS handleVendorRespNtf(uint16_t dataLen, uint8_t* pData);

  /**
   * @brief stop discovery if started by selftest module
   */
  NFCSTATUS stopDiscovery();

  /**
   * @brief Releases all the resources
   * @return None
   *
   */
  static inline void finalize() {
    std::lock_guard<std::mutex> lock(sInstanceMutex);
    if (instance != nullptr) {
      instance.reset();
    }
  }

 private:
  static constexpr uint8_t SELFTEST_SUB_DISC_STARTED_NTF_GID_OID = 0xB2;
  static constexpr uint8_t SELFTEST_SUB_RF_NTF_GID_OID = 0xB3;
  static constexpr uint8_t STATUS_SUCCESS = 0x00;
  static constexpr uint8_t STATUS_FAILED = 0x00;
  static constexpr uint8_t NCI_GID_RF_NTF = 0x61;
  static constexpr uint8_t NCI_OID_RF_ACT = 0x05;
  static constexpr uint8_t NCI_OID_CORE_GEN_ERR = 0x07;
  static constexpr uint8_t NCI_GID_RF_RESP = 0x41;
  static constexpr uint8_t NCI_GID_SET_CONF_RESP = 0x40;
  static constexpr uint8_t NCI_OID_SET_CONF = 0x02;
  static constexpr uint8_t NCI_OID_START_DISC = 0x03;
  static constexpr uint8_t NCI_OID_RF_DEACT = 0x06;
  static constexpr uint8_t NCI_OID_DISC_MAP = 0x00;
  static std::unique_ptr<SelfTest> instance;
  static std::mutex sInstanceMutex;
  /* Private constructor to make class singleton*/
  SelfTest() = default;
  /* Private destructor to make class singleton*/
  ~SelfTest() = default;
  SelfTest(const SelfTest&) = delete; /* Deleted copy constructor */
  SelfTest& operator=(const SelfTest&) =
      delete; /* Deleted assignment operator */
  friend struct std::default_delete<SelfTest>;
  SELFTEST_TRANSC_t mType = TRANSC_A;
  TRANSAC_SELFTEST_STATE_t mState = TRANSC_INIT;
  std::mutex mDiscStopMutex;
  std::condition_variable mDiscStopCv;
  bool mIsDiscStopped = true;
  void updateDiscStop(bool value);
  bool waitforStopDiscovery();
  NFCSTATUS handleSetConfigResponse(uint16_t dataLen, uint8_t* pData);
  NFCSTATUS handleProfileSelectResponse(uint16_t dataLen, uint8_t* pData);
  NFCSTATUS handleDiscoveryMapResponse(uint16_t dataLen, uint8_t* pData);
  NFCSTATUS handleDiscoveryStartResponse(uint16_t dataLen, uint8_t* pData);
  NFCSTATUS handleDiscoveryStopResponse(uint16_t dataLen, uint8_t* pData);
  void sendNotificationStatus(uint8_t subGidOid, uint8_t status,
                              const std::vector<uint8_t>& payload);
  NFCSTATUS handleRFNotification(uint16_t dataLen, uint8_t* pData);
  bool checkStatusAndSendFailureNotification(uint8_t status);
  bool isRFActNotification(uint16_t dataLen, uint8_t* pData);
  bool isCoreGenError(uint16_t dataLen, uint8_t* pData);
  void stopSelftest();
};
#endif  // SelfTest_H
