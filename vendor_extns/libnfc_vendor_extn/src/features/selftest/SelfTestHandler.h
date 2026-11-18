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
#ifndef SelfTest_HANDLER_H
#define SelfTest_HANDLER_H
#include <cstdint>
#include <vector>

#include "IEventHandler.h"
#include "SelfTest.h"

/** \addtogroup SelfTest_EVENT_HANDLER_API_INTERFACE
 *  @brief  interface to perform the SelfTest feature functionality.
 *  @{
 */
class SelfTestHandler : public IEventHandler {
 public:
  /**
   * @brief handles the vendor NCI message
   * @return returns NFCSTATUS_EXTN_FEATURE_SUCCESS, if it is vendor specific
   * feature and handled by extension library otherwise
   * NFCSTATUS_EXTN_FEATURE_FAILURE.
   *
   */
  NFCSTATUS handleVendorNciMessage(uint16_t dataLen, const uint8_t* pData);
  /**
   * @brief handles the vendor NCI response and notification
   * @return returns NFCSTATUS_EXTN_FEATURE_SUCCESS, if it is vendor specific
   * feature and handled by extension library otherwise
   * NFCSTATUS_EXTN_FEATURE_FAILURE.
   *
   */
  NFCSTATUS handleVendorNciRspNtf(uint16_t dataLen, uint8_t* pData);
  /**
   * @brief on Feature start, Current Handler have to be registered with
   * controller through switchEventHandler interface
   * @return void
   *
   */
  void onFeatureStart() override;
  /**
   * @brief on Feature End, Default Handler have to be registered with
   * controller through switchEventHandler interface
   * @return void
   *
   */
  void onFeatureEnd() override;
  SelfTestHandler();
  ~SelfTestHandler();
  NFCSTATUS processExtnWrite(uint16_t* dataLen, uint8_t* pData) override;

 private:
  SelfTest* mSelfTestMngr = nullptr;
  static constexpr uint8_t SELFTEST_SUB_GID = 0x0B;
  static constexpr uint8_t SELFTEST_TRANSACT_A = 0x00;
  static constexpr uint8_t SELFTEST_TRANSACT_B = 0x01;
  static constexpr uint8_t SELFTEST_TRANSACT_STOP_DISC = 0x04;
  void switchToSelfTestHandler();
};
/** @}*/
#endif  // SelfTest_HANDLER_H
