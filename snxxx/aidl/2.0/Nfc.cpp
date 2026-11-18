/******************************************************************************
 *
 *  Copyright 2022-2024, 2026 NXP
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

#include "Nfc.h"

#include <android-base/logging.h>
#include <memunreachable/memunreachable.h>

#include "NfcExtns.h"
#include "phNfcStatus.h"
#include "phNxpConfig.h"
#include "phNxpNciHal_Adaptation.h"
#include "phNxpNciHal_ext.h"
#define CHK_STATUS(x) \
  ((x) == NFCSTATUS_SUCCESS) ? (NfcStatus::OK) : (NfcStatus::FAILED)

namespace aidl {
namespace android {
namespace hardware {
namespace nfc {

std::shared_ptr<INfcClientCallback> Nfc::mCallback = nullptr;
AIBinder_DeathRecipient* clientDeathRecipient = nullptr;
std::mutex halMutex;
pthread_mutex_t sCallbackLock = PTHREAD_MUTEX_INITIALIZER;

/* Called by the binder runtime when the death-recipient link is removed,
 * either explicitly via AIBinder_unlinkToDeath() or automatically when
 * the remote binder dies after the death notification has been delivered.
 * cookie here is the same value passed to AIBinder_linkToDeath() (the
 * Nfc* instance pointer). No heap memory is allocated for the cookie so
 * nothing needs to be freed; the callback exists solely to satisfy the
 * binder requirement and suppress the "will become an abort" warning. */
static void OnUnlinked(void* /* cookie */) {
  LOG(INFO) << "NFC death recipient unlinked";
}

void Nfc::OnDeath(void* cookie) {
  if (Nfc::mCallback != nullptr &&
      !AIBinder_isAlive(Nfc::mCallback->asBinder().get())) {
    std::lock_guard<std::mutex> lk(halMutex);
    phNxpNciHal_configDiscIdle();
    LOG(INFO) << __func__ << " Nfc service has died";
    Nfc* nfc = static_cast<Nfc*>(cookie);
    nfc->closeLocked(NfcCloseType::DISABLE);
    if (pthread_mutex_lock(&sCallbackLock) != 0) {
      LOG(ERROR) << __func__ << "pthread_mutex_lock failed";
    }
    Nfc::mCallback = NULL;
    pthread_mutex_unlock(&sCallbackLock);
    LOG(INFO) << __func__ << " death NTF completed";
  }
}

::ndk::ScopedAStatus Nfc::open(
    const std::shared_ptr<INfcClientCallback>& clientCallback) {
  LOG(INFO) << "Nfc::open";
  if (clientCallback == nullptr) {
    LOG(INFO) << "Nfc::open null callback";
    return ndk::ScopedAStatus::fromServiceSpecificError(
        static_cast<int32_t>(NfcStatus::FAILED));
  }
  std::lock_guard<std::mutex> lk(halMutex);
  if (pthread_mutex_lock(&sCallbackLock) != 0) {
    LOG(ERROR) << __func__ << "pthread_mutex_lock failed";
  }
  Nfc::mCallback = clientCallback;
  pthread_mutex_unlock(&sCallbackLock);

  clientDeathRecipient = AIBinder_DeathRecipient_new(OnDeath);
  /* Register the onUnlinked callback to satisfy the binder runtime
   * requirement and properly manage cookie lifetime. Without this the
   * runtime warns that the code "will become an abort". */
  AIBinder_DeathRecipient_setOnUnlinked(clientDeathRecipient, OnUnlinked);
  auto linkRet = AIBinder_linkToDeath(clientCallback->asBinder().get(),
                                      clientDeathRecipient, this /* cookie */);
  if (linkRet != STATUS_OK) {
    LOG(ERROR) << __func__ << ": linkToDeath failed: " << linkRet;
    // Just ignore the error.
  }

  printNfcMwVersion();
  int ret = phNxpNciHal_open(eventCallback, dataCallback);
  LOG(INFO) << "Nfc::open Exit";
  return ret == NFCSTATUS_SUCCESS
             ? ndk::ScopedAStatus::ok()
             : ndk::ScopedAStatus::fromServiceSpecificError(
                   static_cast<int32_t>(NfcStatus::FAILED));
}

::ndk::ScopedAStatus Nfc::closeLocked(NfcCloseType type) {
  LOG(INFO) << "Nfc::closeLocked";
  if (Nfc::mCallback == nullptr) {
    LOG(ERROR) << __func__ << "mCallback null";
    return ndk::ScopedAStatus::fromServiceSpecificError(
        static_cast<int32_t>(NfcStatus::FAILED));
  }
  int ret = 0;
  if (type == NfcCloseType::HOST_SWITCHED_OFF) {
    ret = phNxpNciHal_configDiscShutdown();
  } else {
    ret = phNxpNciHal_close(false);
  }
  if (clientDeathRecipient != nullptr) {
    /* Explicitly remove the death watch from the binder driver before
     * releasing the death-recipient object. This prevents a stale OnDeath()
     * callback from firing after the recipient is deleted. The unlink may
     * fail with STATUS_DEAD_OBJECT if the remote binder is already dead
     * (the runtime will have already removed the link automatically), which
     * is an expected and benign condition. */
    if (Nfc::mCallback != nullptr) {
      binder_status_t unlinkRet =
          AIBinder_unlinkToDeath(Nfc::mCallback->asBinder().get(),
                                 clientDeathRecipient, this /* cookie */);
      if (unlinkRet != STATUS_OK) {
        LOG(DEBUG) << __func__ << ": unlinkToDeath returned " << unlinkRet
                   << " (remote may already be dead, benign)";
      }
    }
    AIBinder_DeathRecipient_delete(clientDeathRecipient);
    clientDeathRecipient = nullptr;
  }
  if (pthread_mutex_lock(&sCallbackLock) != 0) {
    LOG(ERROR) << __func__ << "pthread_mutex_lock failed";
  }
  Nfc::mCallback = nullptr;
  pthread_mutex_unlock(&sCallbackLock);
  return ret == NFCSTATUS_SUCCESS
             ? ndk::ScopedAStatus::ok()
             : ndk::ScopedAStatus::fromServiceSpecificError(
                   static_cast<int32_t>(NfcStatus::FAILED));
}

::ndk::ScopedAStatus Nfc::close(NfcCloseType type) {
  LOG(INFO) << "Nfc::close";
  std::lock_guard<std::mutex> lk(halMutex);
  return closeLocked(type);
}

::ndk::ScopedAStatus Nfc::coreInitialized() {
  LOG(INFO) << "Nfc::coreInitialized";
  std::lock_guard<std::mutex> lk(halMutex);
  if (Nfc::mCallback == nullptr) {
    LOG(ERROR) << __func__ << "mCallback null";
    return ndk::ScopedAStatus::fromServiceSpecificError(
        static_cast<int32_t>(NfcStatus::FAILED));
  }
  int ret = phNxpNciHal_core_initialized();

  return ret == NFCSTATUS_SUCCESS
             ? ndk::ScopedAStatus::ok()
             : ndk::ScopedAStatus::fromServiceSpecificError(
                   static_cast<int32_t>(NfcStatus::FAILED));
}

::ndk::ScopedAStatus Nfc::factoryReset() {
  LOG(INFO) << "Nfc::factoryReset";
  std::lock_guard<std::mutex> lk(halMutex);
  phNxpNciHal_do_factory_reset();
  return ndk::ScopedAStatus::ok();
}

::ndk::ScopedAStatus Nfc::getConfig(NfcConfig* _aidl_return) {
  LOG(INFO) << "Nfc::getConfig";
  std::lock_guard<std::mutex> lk(halMutex);
  NfcConfig config;
  NfcExtns nfcExtns;
  nfcExtns.getConfig(config);
  *_aidl_return = std::move(config);
  return ndk::ScopedAStatus::ok();
}

::ndk::ScopedAStatus Nfc::powerCycle() {
  LOG(INFO) << "powerCycle";
  std::lock_guard<std::mutex> lk(halMutex);
  if (Nfc::mCallback == nullptr) {
    LOG(ERROR) << __func__ << "mCallback null";
    return ndk::ScopedAStatus::fromServiceSpecificError(
        static_cast<int32_t>(NfcStatus::FAILED));
  }
  int ret = phNxpNciHal_power_cycle();
  return ret == NFCSTATUS_SUCCESS
             ? ndk::ScopedAStatus::ok()
             : ndk::ScopedAStatus::fromServiceSpecificError(
                   static_cast<int32_t>(NfcStatus::FAILED));
}

::ndk::ScopedAStatus Nfc::preDiscover() {
  LOG(INFO) << "preDiscover";
  std::lock_guard<std::mutex> lk(halMutex);
  if (Nfc::mCallback == nullptr) {
    LOG(ERROR) << __func__ << "mCallback null";
    return ndk::ScopedAStatus::fromServiceSpecificError(
        static_cast<int32_t>(NfcStatus::FAILED));
  }
  int ret = phNxpNciHal_pre_discover();
  return ret == NFCSTATUS_SUCCESS
             ? ndk::ScopedAStatus::ok()
             : ndk::ScopedAStatus::fromServiceSpecificError(
                   static_cast<int32_t>(NfcStatus::FAILED));
}

::ndk::ScopedAStatus Nfc::write(const std::vector<uint8_t>& data,
                                int32_t* _aidl_return) {
  LOG(INFO) << "write";
  std::lock_guard<std::mutex> lk(halMutex);
  if (Nfc::mCallback == nullptr) {
    LOG(ERROR) << __func__ << "mCallback null";
    return ndk::ScopedAStatus::fromServiceSpecificError(
        static_cast<int32_t>(NfcStatus::FAILED));
  }
  *_aidl_return = phNxpNciHal_write(data.size(), &data[0]);
  return ndk::ScopedAStatus::ok();
}
::ndk::ScopedAStatus Nfc::setEnableVerboseLogging(bool enable) {
  LOG(INFO) << "setVerboseLogging";
  phNxpNciHal_setVerboseLogging(enable);
  return ndk::ScopedAStatus::ok();
}

::ndk::ScopedAStatus Nfc::isVerboseLoggingEnabled(bool* _aidl_return) {
  *_aidl_return = phNxpNciHal_getVerboseLogging();
  return ndk::ScopedAStatus::ok();
}
binder_status_t Nfc::dump(int /* fd */, const char** /* p */,
                          uint32_t /* q */) {
  LOG(INFO) << "\n NFC AIDL HAL MemoryLeak Info = \n"
            << ::android::GetUnreachableMemoryString(true, 10000).c_str();
  return STATUS_OK;
}

::ndk::ScopedAStatus Nfc::controlGranted(NfcStatus* _aidl_return) {
  LOG(INFO) << "controlGranted";
  std::lock_guard<std::mutex> lk(halMutex);
  int status = phNxpNciHal_control_granted();
  *_aidl_return = CHK_STATUS(status);
  return ndk::ScopedAStatus::ok();
}

}  // namespace nfc
}  // namespace hardware
}  // namespace android
}  // namespace aidl
