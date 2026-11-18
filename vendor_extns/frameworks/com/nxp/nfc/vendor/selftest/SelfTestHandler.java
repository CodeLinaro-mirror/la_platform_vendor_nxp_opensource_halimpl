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

package com.nxp.nfc.vendor.selftest;

import android.annotation.IntDef;
import android.nfc.NfcAdapter;

import com.nxp.nfc.INxpNfcNtfHandler;
import com.nxp.nfc.INxpOEMCallbacks;
import com.nxp.nfc.NxpNfcConstants;
import com.nxp.nfc.NxpNfcLogger;
import com.nxp.nfc.core.NfcOperations;
import com.nxp.nfc.core.NxpNciPacketHandler;

import java.lang.annotation.Retention;
import java.lang.annotation.RetentionPolicy;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.atomic.AtomicBoolean;

/** This class is responsible to control selftest features */
public class SelfTestHandler implements INxpOEMCallbacks, INxpNfcNtfHandler {

    private static final String TAG = "SelfTestHandler";

    public static final byte SELFTEST_TRANSACT_A_GID_OID = (byte) 0xB0;
    public static final byte SELFTEST_TRANSACT_B_GID_OID = (byte) 0xB1;
    public static final byte SELFTEST_DISC_STARTED_GID_OID = (byte) 0xB2;
    public static final byte SELFTEST_RF_NTF_GID_OID = (byte) 0xB3;
    public static final byte SELFTEST_STOP_DISC_GID_OID = (byte) 0xB4;

    private final NfcOperations mNfcOperations;
    private final NxpNciPacketHandler mNxpNciPacketHandler;

    private static final int SELFTEST_STATUS_FAILED = 0x01;
    private static final int SELFTEST_STATUS_SUCCESS = 0x00;
    private static final int SELFTEST_STATUS_BUSY = 0x02;
    private static final int SELFTEST_STATUS_NOT_SUPPORTED = 0x03;

    private static final int SELFTEST_TRANSACT_A = 0x04;
    private static final int SELFTEST_TRANSACT_B = 0x05;

    private static final int SELFTEST_UNKNOWN_ERROR = 0xFF;

    private static final byte CONF_GID = 0x20;
    private static final byte SET_CONF_OID = 0x02;
    private static final byte GET_CONF_OID = 0x03;
    private volatile CountDownLatch mDiscStartCountDownLatch;
    private volatile CountDownLatch mRfNtfCountDownLatch;
    private byte mLastDiscStartStatus = (byte) SELFTEST_UNKNOWN_ERROR;
    private byte mLastRfNtfStatus = (byte) SELFTEST_UNKNOWN_ERROR;
    private static final int WAIT_FOR_DISC_TIMEOUT = 3000;
    private static final int RF_NTF_WAIT_TIMEOUT = 8000;
    private final AtomicBoolean mIsBusy = new AtomicBoolean(false);
    private static final ExecutorService SELFTEST_CALLBACK_EXECUTOR =
            Executors.newSingleThreadExecutor();

    @IntDef(
            value = {
                SELFTEST_STATUS_SUCCESS,
                SELFTEST_STATUS_FAILED,
                SELFTEST_STATUS_BUSY,
                SELFTEST_STATUS_NOT_SUPPORTED,
                SELFTEST_UNKNOWN_ERROR,
            })
    @Retention(RetentionPolicy.SOURCE)
    public @interface SelfTestErrorCode {}

    public SelfTestHandler(NfcAdapter nfcAdapter) {
        this.mNxpNciPacketHandler = NxpNciPacketHandler.getInstance(nfcAdapter);
        this.mNfcOperations = NfcOperations.getInstance(nfcAdapter);
    }

    @Override
    public boolean onEnableRequested() {
        NxpNfcLogger.d(TAG, "onEnableRequested: ");
        return true;
    }

    @Override
    public void onEnableFinished(int status) {
        NxpNfcLogger.d(TAG, "onEnableFinished: ");
    }

    @Override
    public void onBootFinished(int status) {
        NxpNfcLogger.d(TAG, "onBootFinished: ");
    }

    private boolean initialize() {
        mNfcOperations.setControllerAlwaysOn(true);
        if (!mNfcOperations.isControllerAlwaysOn()) {
            NxpNfcLogger.d(TAG, "Controller AlwaysOn Failed!");
            return false;
        }
        mDiscStartCountDownLatch = new CountDownLatch(1);
        mRfNtfCountDownLatch = new CountDownLatch(1);
        mNfcOperations.registerNxpOemCallback(this);
        mNxpNciPacketHandler.registerNtfCallback(SELFTEST_CALLBACK_EXECUTOR, this);
        return true;
    }

    private void deInitialize() {
        mNfcOperations.setControllerAlwaysOn(false);
        mNxpNciPacketHandler.unregisterNtfCallback(this);
        mNfcOperations.unregisterNxpOemCallback();
    }

    private int executeSelfTestTransactAB(boolean isTypeB) {
        NxpNfcLogger.d(TAG, "Entry executeSelfTestTransactAB:  isTypeB " + isTypeB);
        if (mNxpNciPacketHandler == null || !initialize()) {
            return SELFTEST_STATUS_FAILED;
        }
        try {
            byte[] cmd =
                    new byte[] {
                        isTypeB ? SELFTEST_TRANSACT_B_GID_OID : SELFTEST_TRANSACT_A_GID_OID
                    };
            byte[] response =
                    mNxpNciPacketHandler.sendVendorNciMessage(
                            NxpNfcConstants.NFC_NCI_PROP_GID,
                            NxpNfcConstants.NXP_NFC_PROP_OID,
                            cmd);
            if (response == null
                    || response.length < 2
                    || response[1] != SELFTEST_STATUS_SUCCESS
                    || !waitForDiscStartNotification()) {
                NxpNfcLogger.e(TAG, "Failed to start discovery for selftest");
                return SELFTEST_STATUS_FAILED;
            }
            if (!waitForRFNotification()) {
                NxpNfcLogger.e(TAG, "Wait for RF Notification failed");
                stopDiscovery();
                return SELFTEST_STATUS_FAILED;
            }
            stopDiscovery();
            return SELFTEST_STATUS_SUCCESS;
        } finally {
            deInitialize();
        }
    }

    private void stopDiscovery() {
        byte[] cmd = new byte[] {SELFTEST_STOP_DISC_GID_OID};
        byte[] response =
                mNxpNciPacketHandler.sendVendorNciMessage(
                        NxpNfcConstants.NFC_NCI_PROP_GID, NxpNfcConstants.NXP_NFC_PROP_OID, cmd);
        if (response == null || response.length < 2 || response[1] != SELFTEST_STATUS_SUCCESS) {
            NxpNfcLogger.e(TAG, "Send vendor for stop discovery failed or returned no response");
        }
    }

    private boolean waitForDiscStartNotification() {
        if (mDiscStartCountDownLatch == null) {
            NxpNfcLogger.e(TAG, "waitForDiscStartNotification CountDown latch is null");
            return false;
        }
        try {
            if (!mDiscStartCountDownLatch.await(WAIT_FOR_DISC_TIMEOUT, TimeUnit.MILLISECONDS)) {
                NxpNfcLogger.d(TAG, "waitForDiscStartNotification Timeout");
                return false;
            }
            if (mLastDiscStartStatus == SELFTEST_STATUS_SUCCESS) {
                return true;
            }
        } catch (InterruptedException e) {
            NxpNfcLogger.e(TAG, "InterruptedException " + e);
        }
        return false;
    }

    private boolean waitForRFNotification() {
        if (mRfNtfCountDownLatch == null) {
            NxpNfcLogger.e(TAG, "waitForRFNotification CountDown latch is null");
            return false;
        }
        try {
            if (!mRfNtfCountDownLatch.await(RF_NTF_WAIT_TIMEOUT, TimeUnit.MILLISECONDS)) {
                NxpNfcLogger.d(TAG, "waitForRFNotification Timeout");
                return false;
            }
        } catch (InterruptedException e) {
            NxpNfcLogger.e(TAG, "InterruptedException " + e);
        }
        if (mLastRfNtfStatus == SELFTEST_STATUS_SUCCESS) {
            return true;
        }
        return false;
    }

    @Override
    public void onVendorNciNotification(int gid, int oid, byte[] payload) {
        if (oid != NxpNfcConstants.NXP_NFC_PROP_OID || payload == null || payload.length < 2) {
            return;
        }
        NxpNfcLogger.d(TAG, "onVendorNciNotification GID: " + gid + " OID: " + oid);
        int subGidOid = payload[0];
        switch (subGidOid) {
            case SELFTEST_DISC_STARTED_GID_OID:
                mLastDiscStartStatus = payload[1];
                if (mDiscStartCountDownLatch != null) {
                    mDiscStartCountDownLatch.countDown();
                }
                break;
            case SELFTEST_RF_NTF_GID_OID:
                mLastRfNtfStatus = payload[1];
                if (mRfNtfCountDownLatch != null) {
                    mRfNtfCountDownLatch.countDown();
                }
                break;
            default:
                break;
        }
    }

    /**
     * This API starts performs self test
     * @param testId      Test ID.
     *                    Supports only transact A (0x04)
     *                    and transact B (0x05) tests
     * @return status     :-0x00 :SELFTEST_STATUS_SUCCESS
     *                      0x01 :SELFTEST_STATUS_FAILED
     *                      0x02 :SELFTEST_STATUS_BUSY
     *                      0x03 :SELFTEST_STATUS_NOT_SUPPORTED
     *                      0xFF :SELFTEST_UNKNOWN_ERROR
     */
    public @SelfTestErrorCode int nfcSelfTest(int type) {
        NxpNfcLogger.d(TAG, "Entry nfcSelfTest");
        if (type != SELFTEST_TRANSACT_A && type != SELFTEST_TRANSACT_B) {
            return SELFTEST_STATUS_NOT_SUPPORTED;
        }
        if (!mIsBusy.compareAndSet(false, true)) {
            NxpNfcLogger.e(TAG, "Another test is already running");
            return SELFTEST_STATUS_BUSY;
        }
        try {
            if (mNfcOperations == null) {
                NxpNfcLogger.e(TAG, "NFC Operations is null");
                return SELFTEST_UNKNOWN_ERROR;
            }
            if (mNfcOperations.isEnabled()) {
                NxpNfcLogger.e(TAG, "Turn Off NFC before running selftest");
                return SELFTEST_STATUS_FAILED;
            }
            return executeSelfTestTransactAB((type == SELFTEST_TRANSACT_B));
        } finally {
            mIsBusy.set(false);
        }
    }
}
