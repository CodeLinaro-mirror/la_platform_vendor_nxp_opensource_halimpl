/*
 *
 *  Copyright 2021-2026 NXP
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
#define LOG_TAG "NxpNfcThreadMutex"

#include "NxpNfcThreadMutex.h"

#include <android-base/logging.h>
#include <android-base/stringprintf.h>

using android::base::StringPrintf;

/*******************************************************************************
**
** Function:    NfcHalThreadMutex::NfcHalThreadMutex()
**
** Description: class constructor
**
** Returns:     none
**
*******************************************************************************/
NfcHalThreadMutex::NfcHalThreadMutex() {
  pthread_mutexattr_t mutexAttr;

  pthread_mutexattr_init(&mutexAttr);
  if (!pthread_mutex_init(&mMutex, &mutexAttr)) {
    LOG(DEBUG) << StringPrintf("init mutex success");
  } else {
    LOG(ERROR) << StringPrintf("fail to init mutex");
  }
  if (pthread_mutexattr_destroy(&mutexAttr) != 0) {
    LOG(ERROR) << StringPrintf("%s Fail to destroy mutex attribute", __func__);
  }
}

/*******************************************************************************
**
** Function:    NfcHalThreadMutex::~NfcHalThreadMutex()
**
** Description: class destructor
**
** Returns:     none
**
*******************************************************************************/
NfcHalThreadMutex::~NfcHalThreadMutex() {
  if (pthread_mutex_destroy(&mMutex) != 0) {
    LOG(ERROR) << StringPrintf("%s Fail to destroy mutex", __func__);
  }
}

/*******************************************************************************
**
** Function:    NfcHalThreadMutex::lock()
**
** Description: lock the mutex
**
** Returns:     none
**
*******************************************************************************/
void NfcHalThreadMutex::lock() {
  if (pthread_mutex_lock(&mMutex) != 0) {
    LOG(ERROR) << StringPrintf("%s Fail to lock mutex", __func__);
  }
}

/*******************************************************************************
**
** Function:    NfcHalThreadMutex::unblock()
**
** Description: unlock the mutex
**
** Returns:     none
**
*******************************************************************************/
void NfcHalThreadMutex::unlock() { pthread_mutex_unlock(&mMutex); }

/*******************************************************************************
**
** Function:    NfcHalThreadCondVar::NfcHalThreadCondVar()
**
** Description: class constructor
**
** Returns:     none
**
*******************************************************************************/
NfcHalThreadCondVar::NfcHalThreadCondVar() {
  pthread_condattr_t CondAttr;

  if (pthread_condattr_init(&CondAttr) != 0) {
    LOG(ERROR) << StringPrintf("%s Fail to init condition attribute", __func__);
  }
  if (pthread_condattr_setclock(&CondAttr, CLOCK_MONOTONIC) != 0) {
    LOG(ERROR) << StringPrintf("%s Fail to set clock for condition attribute",
                               __func__);
  }
  if (pthread_cond_init(&mCondVar, &CondAttr) != 0) {
    LOG(ERROR) << StringPrintf("%s Fail to init condition variable", __func__);
  }

  if (pthread_condattr_destroy(&CondAttr) != 0) {
    LOG(ERROR) << StringPrintf("%s Fail to destroy condition attribute",
                               __func__);
  }
}

/*******************************************************************************
**
** Function:    NfcHalThreadCondVar::~NfcHalThreadCondVar()
**
** Description: class destructor
**
** Returns:     none
**
*******************************************************************************/
NfcHalThreadCondVar::~NfcHalThreadCondVar() {
  if (pthread_cond_destroy(&mCondVar) != 0) {
    LOG(ERROR) << StringPrintf("%s Fail to destroy condition variable",
                               __func__);
  }
}

/*******************************************************************************
**
** Function:    NfcHalThreadCondVar::timedWait()
**
** Description: wait on the mCondVar or till timeout happens
**
** Returns:     none
**
*******************************************************************************/
void NfcHalThreadCondVar::timedWait(struct timespec* time) {
  int ret = pthread_cond_timedwait(&mCondVar,
                                   static_cast<pthread_mutex_t*>(*this), time);
  if (ret != 0 && ret != ETIMEDOUT) {
    LOG(ERROR) << StringPrintf(
        "%s Fail to timedwait on condition variable ret=0x%X", __func__, ret);
  }
}

/*******************************************************************************
**
** Function:    NfcHalThreadCondVar::timedWait()
**
** Description: wait on the mCondVar or till timeout happens
**
** Returns:     none
**
*******************************************************************************/
void NfcHalThreadCondVar::timedWait(uint8_t sec) {
  struct timespec timeout_spec;
  if (clock_gettime(CLOCK_MONOTONIC, &timeout_spec) == -1) {
    LOG(ERROR) << StringPrintf("%s Fail to get time errno=0x%X", __func__, errno);
  }
  timeout_spec.tv_sec += sec;
  int ret = pthread_cond_timedwait(
      &mCondVar, static_cast<pthread_mutex_t*>(*this), &timeout_spec);
  if (ret != 0 && ret != ETIMEDOUT) {
    LOG(ERROR) << StringPrintf(
        "%s Fail to timedwait on condition variable ret=0x%X", __func__, ret);
  }
}

/*******************************************************************************
**
** Function:    NfcHalThreadCondVar::signal()
**
** Description: signal the mCondVar
**
** Returns:     none
**
*******************************************************************************/
void NfcHalThreadCondVar::signal() {
  const NfcHalAutoThreadMutex a(*this);
  if (pthread_cond_signal(&mCondVar) != 0) {
    LOG(ERROR) << StringPrintf("%s Fail to signal condition variable",
                               __func__);
  }
}

/*******************************************************************************
**
** Function:    NfcHalAutoThreadMutex::NfcHalAutoThreadMutex()
**
** Description: class constructor, automatically lock the mutex
**
** Returns:     none
**
*******************************************************************************/
NfcHalAutoThreadMutex::NfcHalAutoThreadMutex(NfcHalThreadMutex& m) : mm(m) {
  mm.lock();
}

/*******************************************************************************
**
** Function:    NfcHalAutoThreadMutex::~NfcHalAutoThreadMutex()
**
** Description: class destructor, automatically unlock the mutex
**
** Returns:     none
**
*******************************************************************************/
NfcHalAutoThreadMutex::~NfcHalAutoThreadMutex() { mm.unlock(); }
