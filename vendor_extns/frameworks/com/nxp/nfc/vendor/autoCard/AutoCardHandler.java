/*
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

package com.nxp.nfc.vendor.autoCard;

import android.nfc.NfcAdapter;
import com.nxp.nfc.INxpNfcAdapter;
import com.nxp.nfc.INxpNfcAdapter.AutoCardConfigParam;
import com.nxp.nfc.INxpNfcAdapter.AutoCardStatus;
import com.nxp.nfc.INxpNfcNtfHandler;
import com.nxp.nfc.NxpNfcAdapter.AutoCardStatusCallback;
import com.nxp.nfc.NxpNfcConstants;
import com.nxp.nfc.NxpNfcLogger;
import com.nxp.nfc.NxpNfcUtils;
import com.nxp.nfc.core.NxpNciPacketHandler;
import java.io.IOException;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

public class AutoCardHandler implements INxpNfcNtfHandler {
    private final NxpNciPacketHandler mNxpNciPacketHandler;
    private NfcAdapter mNfcAdapter;
    private AutoCardStatusCallback mAutoCardStatusCallback;

    private static final ExecutorService AUTOCARD_CALLBACK_EXECUTOR =
            Executors.newSingleThreadExecutor();

    private static int NFC_NCI_PROP_GID = 0x2F;
    private static int NXP_NFC_AUTO_CARD_SUB_GID = 0x50;
    private static int NXP_NFC_AUTO_CARD_SUB_OID_INDEX = 0;
    private static int AUTO_CARD_AID_PAYLOAD_OFFSET = 0x03;
    private static int AUTO_CARD_PAYLOAD_OFFSET = 0x02;
    private static int AUTO_CARD_STATUS_RSP_INDEX = 0x03;
    private static int AUTO_CARD_CONFIG_INDEX = 0x01;
    private static int AUTO_CARD_ENABLE_INDEX = 0x02;
    private static int AID_LENGTH_INDEX = 0x02;
    private static int STR_AID_MIN_LENGTH = 4;
    private static int STR_AID_MAX_LENGTH = 16;
    private static int STR_ACS_FEATURE_ENABLE_STATUS = 0x04;

    public static Object autoCardSync = new Object();
    private static final String TAG = "AutoCardHandler";

    public AutoCardHandler(NfcAdapter nfcAdapter) {
        this.mNfcAdapter = nfcAdapter;
        this.mNxpNciPacketHandler = NxpNciPacketHandler.getInstance(nfcAdapter);
    }

    public enum AutoCardSubOid {
        SetCounter(0x01),
        GetCounter(0x02),
        SetAid(0x03),
        GetAid(0x04),
        SetAppletStatus(0x05),
        Suspend(0x06),
        Enable(0x07),
        Disable(0x08),
        SetRfParams(0x0A),
        GetRfParams(0x0B),
        GetStrAcsStatus(0x1E),
        SetStrAcsStatus(0x1F),
        SetStrProfile(0x22),
        SetStrActivateAid(0x24),
        SetStrEventWeightVal(0x25),
        GetStrEventWeightVal(0x26),
        SetStrProfilematchThresholdVal(0x27),
        GetStrProfileMatchThresholdVal(0x28),
        SetStrStop(0x29),
        MatchResultNtf(0x2A),
        SetTransitTimer(0x2B),
        GetTransitTimer(0x2C),
        DeleteProfile(0x2D);
        public int value;

        AutoCardSubOid(int value) {
            this.value = (int) value;
        }
    }

    @Override
    public void onVendorNciNotification(int gid, int oid, byte[] payload) {
        if (payload == null || payload.length < 3) {
            NxpNfcLogger.d(TAG, "Invalid payload");
            return;
        }

        byte subGidOid = payload[0];
        byte notificationType = payload[2];
        NxpNfcLogger.d(
                TAG, "Sub-GidOid: " + subGidOid + ", Notification Type: " + notificationType);

        synchronized (autoCardSync) {
            if (subGidOid == NXP_NFC_AUTO_CARD_SUB_GID) {
                if (notificationType == AutoCardSubOid.SetAppletStatus.value) {
                    if (payload.length > 5) {
                        byte appletStatus[] = new byte[payload.length - 3];
                        System.arraycopy(payload, 3, appletStatus, 0, payload.length - 3);
                        if (mAutoCardStatusCallback != null)
                            mAutoCardStatusCallback.AutocardAppletStatusNtf(appletStatus);

                        NxpNfcLogger.d(TAG,
                            "Applet Status Ntf:" + NxpNfcUtils.toHexString(appletStatus));
                    }
                } else if (notificationType == AutoCardSubOid.MatchResultNtf.value) {
                    if (payload.length > 3) {
                        byte matchStatus[] = new byte[payload.length - 2];
                        System.arraycopy(payload, 2, matchStatus, 0, payload.length - 2);
                        if (mAutoCardStatusCallback != null)
                            mAutoCardStatusCallback.AutocardAppletStatusNtf(matchStatus);

                        NxpNfcLogger.d(TAG,
                            "Match Status Ntf:" + NxpNfcUtils.toHexString(matchStatus));
                    }
                }
            }
        }
    }

    public @AutoCardStatus int enableStrAcs(AutoCardStatusCallback autoCardStatusCallback)
        throws IOException {
      if (mNfcAdapter.getAdapterState() == NfcAdapter.STATE_OFF) {
        NxpNfcLogger.e(TAG, "NFC is disabled");
        return INxpNfcAdapter.EACSTATUS_ERROR_NFC_IS_OFF;
      }
      if (autoCardStatusCallback == null)
        return INxpNfcAdapter.EACSTATUS_ERROR_INVALID_PARAM;

      byte[] payload = new byte[AUTO_CARD_PAYLOAD_OFFSET + 1];

      payload[NXP_NFC_AUTO_CARD_SUB_OID_INDEX] = (byte) NXP_NFC_AUTO_CARD_SUB_GID;
      payload[AUTO_CARD_CONFIG_INDEX] = (byte) AutoCardSubOid.SetStrAcsStatus.value;
      payload[AUTO_CARD_ENABLE_INDEX] = (byte) (STR_ACS_FEATURE_ENABLE_STATUS);

      mNxpNciPacketHandler.registerNtfCallback(AUTOCARD_CALLBACK_EXECUTOR, this);

      this.mAutoCardStatusCallback = autoCardStatusCallback;

      try {
        byte[] vendorRsp = mNxpNciPacketHandler.sendVendorNciMessage(
            NxpNfcConstants.NFC_NCI_PROP_GID, NxpNfcConstants.NXP_NFC_PROP_OID, payload);
        if (vendorRsp == null) {
          NxpNfcLogger.e(TAG, "No response received");
          return NfcAdapter.SEND_VENDOR_NCI_STATUS_FAILED;
        }
        if (vendorRsp.length > AUTO_CARD_STATUS_RSP_INDEX) {
          return vendorRsp[AUTO_CARD_STATUS_RSP_INDEX];
        } else {
          mNxpNciPacketHandler.unregisterNtfCallback(this);
          NxpNfcLogger.e(TAG, "Invalid response failed");
          return NfcAdapter.SEND_VENDOR_NCI_STATUS_FAILED;
        }
      } catch (Exception e) {
        mNxpNciPacketHandler.unregisterNtfCallback(this);
        NxpNfcLogger.e(TAG, "Exception in sendVendorNciMessage");
        return NfcAdapter.SEND_VENDOR_NCI_STATUS_FAILED;
      }
    }

    public @AutoCardStatus int disableStrAcs() throws IOException {
      if (mNfcAdapter.getAdapterState() == NfcAdapter.STATE_OFF) {
        NxpNfcLogger.e(TAG, "NFC is disabled");
        return INxpNfcAdapter.EACSTATUS_ERROR_NFC_IS_OFF;
      }
      byte[] payload = new byte[AUTO_CARD_PAYLOAD_OFFSET + 1];

      payload[NXP_NFC_AUTO_CARD_SUB_OID_INDEX] = (byte) NXP_NFC_AUTO_CARD_SUB_GID;
      payload[AUTO_CARD_CONFIG_INDEX] = (byte) AutoCardSubOid.SetStrAcsStatus.value;
      payload[AUTO_CARD_ENABLE_INDEX] = (byte) (0x00);

      mNxpNciPacketHandler.unregisterNtfCallback(this);

      try {
        byte[] vendorRsp = mNxpNciPacketHandler.sendVendorNciMessage(
            NxpNfcConstants.NFC_NCI_PROP_GID, NxpNfcConstants.NXP_NFC_PROP_OID, payload);
        if (vendorRsp == null) {
          NxpNfcLogger.e(TAG, "disableStrAcs response: Null");
          return NfcAdapter.SEND_VENDOR_NCI_STATUS_FAILED;
        }
        if (vendorRsp.length > AUTO_CARD_STATUS_RSP_INDEX) {
          return vendorRsp[AUTO_CARD_STATUS_RSP_INDEX];
        } else {
          NxpNfcLogger.e(TAG, "Invalid response failed");
          return NfcAdapter.SEND_VENDOR_NCI_STATUS_FAILED;
        }
      } catch (Exception e) {
        NxpNfcLogger.e(TAG, "Exception in sendVendorNciMessage");
        return NfcAdapter.SEND_VENDOR_NCI_STATUS_FAILED;
      }
    }

    /** Enables AutoCard feature in NFCC. */
    public @AutoCardStatus int enableAutoCard(AutoCardStatusCallback autoCardStatusCallback)
            throws IOException {
        if (mNfcAdapter.getAdapterState() == NfcAdapter.STATE_OFF) {
            NxpNfcLogger.e(TAG, "NFC is disabled");
            return INxpNfcAdapter.EACSTATUS_ERROR_NFC_IS_OFF;
        }
        if (autoCardStatusCallback == null) return INxpNfcAdapter.EACSTATUS_ERROR_INVALID_PARAM;

        byte[] payload = new byte[AUTO_CARD_PAYLOAD_OFFSET + 1];

        payload[NXP_NFC_AUTO_CARD_SUB_OID_INDEX] = (byte) NXP_NFC_AUTO_CARD_SUB_GID;
        payload[AUTO_CARD_CONFIG_INDEX] = (byte) AutoCardSubOid.Enable.value;
        payload[AUTO_CARD_ENABLE_INDEX] = (byte) (0x01);

        mNxpNciPacketHandler.registerNtfCallback(AUTOCARD_CALLBACK_EXECUTOR, this);

        this.mAutoCardStatusCallback = autoCardStatusCallback;

        try {
            byte[] vendorRsp =
                    mNxpNciPacketHandler.sendVendorNciMessage(
                            NxpNfcConstants.NFC_NCI_PROP_GID,
                            NxpNfcConstants.NXP_NFC_PROP_OID,
                            payload);
            if (vendorRsp == null) {
                NxpNfcLogger.e(TAG, "enableAutoCard response: Null");
                return NfcAdapter.SEND_VENDOR_NCI_STATUS_FAILED;
            }
            if (vendorRsp.length > AUTO_CARD_STATUS_RSP_INDEX) {
                return vendorRsp[AUTO_CARD_STATUS_RSP_INDEX];
            } else {
                mNxpNciPacketHandler.unregisterNtfCallback(this);
                NxpNfcLogger.e(TAG, "sendVendorNciCmd failed");
                return NfcAdapter.SEND_VENDOR_NCI_STATUS_FAILED;
            }
        } catch (Exception e) {
            mNxpNciPacketHandler.unregisterNtfCallback(this);
            NxpNfcLogger.e(TAG, "Exception in sendVendorNciMessage");
            return NfcAdapter.SEND_VENDOR_NCI_STATUS_FAILED;
        }
    }

    public @AutoCardStatus int disableAutoCard() throws IOException {
        if (mNfcAdapter.getAdapterState() == NfcAdapter.STATE_OFF) {
            NxpNfcLogger.e(TAG, "NFC is disabled");
            return INxpNfcAdapter.EACSTATUS_ERROR_NFC_IS_OFF;
        }
        byte[] payload = new byte[AUTO_CARD_PAYLOAD_OFFSET + 1];

        payload[NXP_NFC_AUTO_CARD_SUB_OID_INDEX] = (byte) NXP_NFC_AUTO_CARD_SUB_GID;
        payload[AUTO_CARD_CONFIG_INDEX] = (byte) AutoCardSubOid.Disable.value;
        payload[AUTO_CARD_ENABLE_INDEX] = (byte) (0x00);

        mNxpNciPacketHandler.unregisterNtfCallback(this);

        try {
            byte[] vendorRsp =
                    mNxpNciPacketHandler.sendVendorNciMessage(
                            NxpNfcConstants.NFC_NCI_PROP_GID,
                            NxpNfcConstants.NXP_NFC_PROP_OID,
                            payload);
            if (vendorRsp == null) {
                NxpNfcLogger.e(TAG, "disableAutoCard response: Null");
                return NfcAdapter.SEND_VENDOR_NCI_STATUS_FAILED;
            }
            if (vendorRsp.length > AUTO_CARD_STATUS_RSP_INDEX) {
                return vendorRsp[AUTO_CARD_STATUS_RSP_INDEX];
            } else {
                NxpNfcLogger.e(TAG, "sendVendorNciCmd failed");
                return NfcAdapter.SEND_VENDOR_NCI_STATUS_FAILED;
            }
        } catch (Exception e) {
            NxpNfcLogger.e(TAG, "Exception in sendVendorNciMessage");
            return NfcAdapter.SEND_VENDOR_NCI_STATUS_FAILED;
        }
    }

    public byte[] getAutoCardConfigVal(@AutoCardConfigParam String configParam) throws IOException {
      if (mNfcAdapter.getAdapterState() == NfcAdapter.STATE_OFF) {
        NxpNfcLogger.e(TAG, "NFC is disabled");
        return new byte[] {(byte) INxpNfcAdapter.EACSTATUS_ERROR_NFC_IS_OFF};
      }

      byte subOid;

      switch (configParam) {
        case AutoCardConfigParam.GET_STR_ACS_STATUS:
          subOid = (byte) AutoCardSubOid.GetStrAcsStatus.value;
          break;

        case AutoCardConfigParam.GET_STR_EVENT_WEIGHT_VAL:
          subOid = (byte) AutoCardSubOid.GetStrEventWeightVal.value;
          break;
        case AutoCardConfigParam.GET_STR_PROFILE_MATCH_THRESHOLD_VAL:
          subOid = (byte) AutoCardSubOid.GetStrProfileMatchThresholdVal.value;
          break;
        case AutoCardConfigParam.GET_TRANSIT_TIMER:
          subOid = (byte) AutoCardSubOid.GetTransitTimer.value;
          break;
        default:
          NxpNfcLogger.e(TAG, "Invalid config param: " + configParam);
          return new byte[] {(byte) NfcAdapter.SEND_VENDOR_NCI_STATUS_FAILED};
      }

      byte[] payload = new byte[AUTO_CARD_PAYLOAD_OFFSET];
      payload[NXP_NFC_AUTO_CARD_SUB_OID_INDEX] = (byte) NXP_NFC_AUTO_CARD_SUB_GID;
      payload[AUTO_CARD_CONFIG_INDEX] = subOid;

      try {
        byte[] vendorRsp = mNxpNciPacketHandler.sendVendorNciMessage(
            NxpNfcConstants.NFC_NCI_PROP_GID, NxpNfcConstants.NXP_NFC_PROP_OID, payload);

        if (vendorRsp == null) {
          NxpNfcLogger.e(TAG, "sendVendorNciCmd response: Null");
          return new byte[] {(byte) NfcAdapter.SEND_VENDOR_NCI_STATUS_FAILED};
        }

        if (vendorRsp.length <= AUTO_CARD_STATUS_RSP_INDEX) {
          NxpNfcLogger.e(TAG, "Get AutoCard ConfigVal Failed!!");
          NxpNfcLogger.e(TAG, "sendVendorNciCmd response length: " + vendorRsp.length);
          return new byte[] {(byte) NfcAdapter.SEND_VENDOR_NCI_STATUS_FAILED};
        }

        if (vendorRsp[AUTO_CARD_STATUS_RSP_INDEX] != INxpNfcAdapter.STATUS_SUCCESS) {
          NxpNfcLogger.e(TAG,
              "Get AutoCard ConfigVal failed, status = " + vendorRsp[AUTO_CARD_STATUS_RSP_INDEX]);
          return new byte[] {vendorRsp[AUTO_CARD_STATUS_RSP_INDEX]};
        }

        byte[] rsp = new byte[vendorRsp.length - AUTO_CARD_AID_PAYLOAD_OFFSET];
        System.arraycopy(vendorRsp, AUTO_CARD_AID_PAYLOAD_OFFSET, rsp, 0, rsp.length);

        return rsp;

      } catch (Exception e) {
        byte[] rspAid = new byte[1];
        rspAid[0] = (byte) NfcAdapter.SEND_VENDOR_NCI_STATUS_FAILED;
        NxpNfcLogger.e(TAG, "Exception in sendVendorNciMessage");
        return rspAid;
      }
    }

    public @AutoCardStatus int enableFwStr(boolean flag) throws IOException {
      if (mNfcAdapter.getAdapterState() == NfcAdapter.STATE_OFF) {
        NxpNfcLogger.e(TAG, "NFC is disabled");
        return INxpNfcAdapter.EACSTATUS_ERROR_NFC_IS_OFF;
      }
      byte[] payload = new byte[AUTO_CARD_PAYLOAD_OFFSET + 1];

      payload[NXP_NFC_AUTO_CARD_SUB_OID_INDEX] = (byte) NXP_NFC_AUTO_CARD_SUB_GID;
      payload[AUTO_CARD_CONFIG_INDEX] = (byte) AutoCardSubOid.SetStrStop.value;
      payload[AUTO_CARD_ENABLE_INDEX] = (byte) (flag ? 0x00 : 0x01);

      try {
        byte[] vendorRsp = mNxpNciPacketHandler.sendVendorNciMessage(
            NxpNfcConstants.NFC_NCI_PROP_GID, NxpNfcConstants.NXP_NFC_PROP_OID, payload);
        if (vendorRsp == null) {
          NxpNfcLogger.e(TAG, "suspendAutoCard response: Null");
          return NfcAdapter.SEND_VENDOR_NCI_STATUS_FAILED;
        }
        if (vendorRsp.length > AUTO_CARD_STATUS_RSP_INDEX) {
          return vendorRsp[AUTO_CARD_STATUS_RSP_INDEX];
        } else {
          NxpNfcLogger.e(TAG, "sendVendorNciCmd failed");
          return NfcAdapter.SEND_VENDOR_NCI_STATUS_FAILED;
        }
      } catch (Exception e) {
        NxpNfcLogger.e(TAG, "Exception in sendVendorNciMessage");
        return NfcAdapter.SEND_VENDOR_NCI_STATUS_FAILED;
      }
    }

    public byte[] getAutoCardAID() throws IOException {
        if (mNfcAdapter.getAdapterState() == NfcAdapter.STATE_OFF) {
            NxpNfcLogger.e(TAG, "NFC is disabled");
            byte[] rspAid = new byte[1];
            rspAid[0] = (byte) INxpNfcAdapter.EACSTATUS_ERROR_NFC_IS_OFF;
            return rspAid;
        }

        byte[] payload = new byte[AUTO_CARD_PAYLOAD_OFFSET];
        payload[NXP_NFC_AUTO_CARD_SUB_OID_INDEX] = (byte) NXP_NFC_AUTO_CARD_SUB_GID;
        payload[AUTO_CARD_CONFIG_INDEX] = (byte) AutoCardSubOid.GetAid.value;

        try {
            byte[] vendorRsp =
                    mNxpNciPacketHandler.sendVendorNciMessage(
                            NxpNfcConstants.NFC_NCI_PROP_GID,
                            NxpNfcConstants.NXP_NFC_PROP_OID,
                            payload);
            if (vendorRsp == null) {
                NxpNfcLogger.e(TAG, "sendVendorNciCmd  response: Null");
                byte[] rspAid = new byte[1];
                rspAid[0] = (byte) NfcAdapter.SEND_VENDOR_NCI_STATUS_FAILED;
                return rspAid;
            }

            if (vendorRsp.length > AUTO_CARD_STATUS_RSP_INDEX) {
                if (vendorRsp[AUTO_CARD_STATUS_RSP_INDEX] != INxpNfcAdapter.STATUS_SUCCESS) {
                    byte[] rspAid = new byte[1];
                    rspAid[0] = vendorRsp[AUTO_CARD_STATUS_RSP_INDEX];
                    NxpNfcLogger.e(TAG, "Get Autocard failed Rsp!!" + rspAid);
                    return rspAid;
                } else {
                    byte[] rspAid = new byte[vendorRsp.length - AUTO_CARD_AID_PAYLOAD_OFFSET];
                    System.arraycopy(
                            vendorRsp,
                            AUTO_CARD_AID_PAYLOAD_OFFSET,
                            rspAid,
                            0,
                            vendorRsp.length - AUTO_CARD_AID_PAYLOAD_OFFSET);
                    return rspAid;
                }
            } else {
                byte[] rspAid = new byte[1];
                rspAid[0] = (byte) NfcAdapter.SEND_VENDOR_NCI_STATUS_FAILED;
                NxpNfcLogger.e(TAG, "Get Autocard Failed!!");
                NxpNfcLogger.e(TAG, "sendVendorNciCmd  response:" + vendorRsp.length);
                return rspAid;
            }
        } catch (Exception e) {
            byte[] rspAid = new byte[1];
            rspAid[0] = (byte) NfcAdapter.SEND_VENDOR_NCI_STATUS_FAILED;
            NxpNfcLogger.e(TAG, "Exception in sendVendorNciMessage");
            return rspAid;
        }
    }

    public @AutoCardStatus int setAutoCardAID(byte[] aids) throws IOException {
        if (aids == null) return INxpNfcAdapter.EACSTATUS_ERROR_INVALID_PARAM;

        if (mNfcAdapter.getAdapterState() == NfcAdapter.STATE_OFF) {
            NxpNfcLogger.e(TAG, "NFC is disabled");
            return INxpNfcAdapter.EACSTATUS_ERROR_NFC_IS_OFF;
        }
        byte[] payload = new byte[aids.length + AUTO_CARD_PAYLOAD_OFFSET];

        payload[NXP_NFC_AUTO_CARD_SUB_OID_INDEX] = (byte) NXP_NFC_AUTO_CARD_SUB_GID;
        payload[AUTO_CARD_CONFIG_INDEX] = (byte) AutoCardSubOid.SetAid.value;

        try {
            System.arraycopy(aids, 0, payload, AUTO_CARD_PAYLOAD_OFFSET, aids.length);

            byte[] vendorRsp =
                    mNxpNciPacketHandler.sendVendorNciMessage(
                            NxpNfcConstants.NFC_NCI_PROP_GID,
                            NxpNfcConstants.NXP_NFC_PROP_OID,
                            payload);
            if (vendorRsp == null) {
                NxpNfcLogger.e(TAG, "setAutoCardAID response: Null");
                return NfcAdapter.SEND_VENDOR_NCI_STATUS_FAILED;
            }
            if (vendorRsp.length > AUTO_CARD_STATUS_RSP_INDEX) {
                return vendorRsp[AUTO_CARD_STATUS_RSP_INDEX];
            } else {
                NxpNfcLogger.e(TAG, "sendVendorNciCmd failed");
                return NfcAdapter.SEND_VENDOR_NCI_STATUS_FAILED;
            }
        } catch (Exception e) {
            NxpNfcLogger.e(TAG, "Exception in sendVendorNciMessage");
            return NfcAdapter.SEND_VENDOR_NCI_STATUS_FAILED;
        }
    }

    public byte[] getAutoCardRfParams() throws IOException {
        byte[] payload = new byte[AUTO_CARD_PAYLOAD_OFFSET];
        payload[NXP_NFC_AUTO_CARD_SUB_OID_INDEX] = (byte) NXP_NFC_AUTO_CARD_SUB_GID;
        payload[AUTO_CARD_CONFIG_INDEX] = (byte) AutoCardSubOid.GetRfParams.value;

        try {
            byte[] vendorRsp =
                    mNxpNciPacketHandler.sendVendorNciMessage(
                            NxpNfcConstants.NFC_NCI_PROP_GID,
                            NxpNfcConstants.NXP_NFC_PROP_OID,
                            payload);
            if (vendorRsp == null) {
                NxpNfcLogger.e(TAG, "sendVendorNciCmd  response: Null");
                byte[] rspAid = new byte[1];
                rspAid[0] = (byte) NfcAdapter.SEND_VENDOR_NCI_STATUS_FAILED;
                return rspAid;
            }

            if (vendorRsp.length > AUTO_CARD_AID_PAYLOAD_OFFSET) {
                if (vendorRsp[AUTO_CARD_STATUS_RSP_INDEX] != INxpNfcAdapter.STATUS_SUCCESS) {
                    byte[] rspAid = new byte[1];
                    rspAid[0] = vendorRsp[AUTO_CARD_STATUS_RSP_INDEX];
                    NxpNfcLogger.e(TAG, "Get Autocard RfParams failed Rsp!!" + rspAid);
                    return rspAid;
                } else {
                    byte[] rspAid = new byte[vendorRsp.length - AUTO_CARD_AID_PAYLOAD_OFFSET];
                    System.arraycopy(
                            vendorRsp,
                            AUTO_CARD_AID_PAYLOAD_OFFSET,
                            rspAid,
                            0,
                            vendorRsp.length - AUTO_CARD_AID_PAYLOAD_OFFSET);
                    return rspAid;
                }
            } else {
                byte[] rspAid = new byte[1];
                rspAid[0] = (byte) NfcAdapter.SEND_VENDOR_NCI_STATUS_FAILED;
                NxpNfcLogger.e(TAG, "Get Autocard RfParams Failed!!");
                NxpNfcLogger.e(TAG, "sendVendorNciCmd  response:" + vendorRsp.length);
                return rspAid;
            }
        } catch (Exception e) {
            byte[] rspAid = new byte[1];
            rspAid[0] = (byte) NfcAdapter.SEND_VENDOR_NCI_STATUS_FAILED;
            NxpNfcLogger.e(TAG, "Exception in sendVendorNciMessage");
            return rspAid;
        }
    }

    public @AutoCardStatus int setAutoCardRfParams(byte[] aidRfParams) throws IOException {
        if (aidRfParams == null) return INxpNfcAdapter.EACSTATUS_ERROR_INVALID_PARAM;

        byte[] payload = new byte[aidRfParams.length + AUTO_CARD_PAYLOAD_OFFSET];

        payload[NXP_NFC_AUTO_CARD_SUB_OID_INDEX] = (byte) NXP_NFC_AUTO_CARD_SUB_GID;
        payload[AUTO_CARD_CONFIG_INDEX] = (byte) AutoCardSubOid.SetRfParams.value;

        try {
            System.arraycopy(aidRfParams, 0, payload, AUTO_CARD_PAYLOAD_OFFSET, aidRfParams.length);

            byte[] vendorRsp =
                    mNxpNciPacketHandler.sendVendorNciMessage(
                            NxpNfcConstants.NFC_NCI_PROP_GID,
                            NxpNfcConstants.NXP_NFC_PROP_OID,
                            payload);
            if (vendorRsp == null) {
                NxpNfcLogger.e(TAG, "setAutoCardRfParams response: Null");
                return NfcAdapter.SEND_VENDOR_NCI_STATUS_FAILED;
            }
            if (vendorRsp.length > AUTO_CARD_STATUS_RSP_INDEX) {
                return vendorRsp[AUTO_CARD_STATUS_RSP_INDEX];
            } else {
                NxpNfcLogger.e(TAG, "sendVendorNciCmd failed");
                return NfcAdapter.SEND_VENDOR_NCI_STATUS_FAILED;
            }
        } catch (Exception e) {
            NxpNfcLogger.e(TAG, "Exception in sendVendorNciMessage");
            return NfcAdapter.SEND_VENDOR_NCI_STATUS_FAILED;
        }
    }

    public @AutoCardStatus int setAutoCardAppletStatus(byte[] appletStatus) throws IOException {
        if (appletStatus == null || appletStatus.length > 10)
            return INxpNfcAdapter.EACSTATUS_ERROR_INVALID_PARAM;

        if (mNfcAdapter.getAdapterState() == NfcAdapter.STATE_OFF) {
            NxpNfcLogger.e(TAG, "NFC is disabled");
            return INxpNfcAdapter.EACSTATUS_ERROR_NFC_IS_OFF;
        }
        byte[] payload = new byte[appletStatus.length + AUTO_CARD_PAYLOAD_OFFSET];

        payload[NXP_NFC_AUTO_CARD_SUB_OID_INDEX] = (byte) NXP_NFC_AUTO_CARD_SUB_GID;
        payload[AUTO_CARD_CONFIG_INDEX] = (byte) AutoCardSubOid.SetAppletStatus.value;

        try {
            System.arraycopy(
                    appletStatus, 0, payload, AUTO_CARD_PAYLOAD_OFFSET, appletStatus.length);

            byte[] vendorRsp =
                    mNxpNciPacketHandler.sendVendorNciMessage(
                            NxpNfcConstants.NFC_NCI_PROP_GID,
                            NxpNfcConstants.NXP_NFC_PROP_OID,
                            payload);
            if (vendorRsp == null) {
                NxpNfcLogger.e(TAG, "setAutoCardAppletStatus response: Null");
                return NfcAdapter.SEND_VENDOR_NCI_STATUS_FAILED;
            }
            if (vendorRsp.length > AUTO_CARD_STATUS_RSP_INDEX) {
                return vendorRsp[AUTO_CARD_STATUS_RSP_INDEX];
            } else {
                NxpNfcLogger.e(TAG, "sendVendorNciCmd failed");
                return NfcAdapter.SEND_VENDOR_NCI_STATUS_FAILED;
            }
        } catch (Exception e) {
            NxpNfcLogger.e(TAG, "Exception in sendVendorNciMessage");
            return NfcAdapter.SEND_VENDOR_NCI_STATUS_FAILED;
        }
    }

    public @AutoCardStatus int suspendAutoCard(boolean flag) throws IOException {
        if (mNfcAdapter.getAdapterState() == NfcAdapter.STATE_OFF) {
            NxpNfcLogger.e(TAG, "NFC is disabled");
            return INxpNfcAdapter.EACSTATUS_ERROR_NFC_IS_OFF;
        }
        byte[] payload = new byte[AUTO_CARD_PAYLOAD_OFFSET + 1];

        payload[NXP_NFC_AUTO_CARD_SUB_OID_INDEX] = (byte) NXP_NFC_AUTO_CARD_SUB_GID;
        payload[AUTO_CARD_CONFIG_INDEX] = (byte) AutoCardSubOid.Suspend.value;
        payload[AUTO_CARD_ENABLE_INDEX] = (byte) (flag ? 0x01 : 0x00);

        try {
            byte[] vendorRsp =
                    mNxpNciPacketHandler.sendVendorNciMessage(
                            NxpNfcConstants.NFC_NCI_PROP_GID,
                            NxpNfcConstants.NXP_NFC_PROP_OID,
                            payload);
            if (vendorRsp == null) {
                NxpNfcLogger.e(TAG, "suspendAutoCard response: Null");
                return NfcAdapter.SEND_VENDOR_NCI_STATUS_FAILED;
            }
            if (vendorRsp.length > AUTO_CARD_STATUS_RSP_INDEX) {
                return vendorRsp[AUTO_CARD_STATUS_RSP_INDEX];
            } else {
                NxpNfcLogger.e(TAG, "sendVendorNciCmd failed");
                return NfcAdapter.SEND_VENDOR_NCI_STATUS_FAILED;
            }
        } catch (Exception e) {
            NxpNfcLogger.e(TAG, "Exception in sendVendorNciMessage");
            return NfcAdapter.SEND_VENDOR_NCI_STATUS_FAILED;
        }
    }

    public @AutoCardStatus int setStrReaderProfiles(byte[] strProfileData) throws IOException {
        if (strProfileData == null) return INxpNfcAdapter.EACSTATUS_ERROR_INVALID_PARAM;
        if (mNfcAdapter.getAdapterState() == NfcAdapter.STATE_OFF) {
            NxpNfcLogger.e(TAG, "NFC is disabled");
            return INxpNfcAdapter.EACSTATUS_ERROR_NFC_IS_OFF;
        }
        byte[] payload = new byte[strProfileData.length + AUTO_CARD_PAYLOAD_OFFSET];
        payload[NXP_NFC_AUTO_CARD_SUB_OID_INDEX] = (byte) NXP_NFC_AUTO_CARD_SUB_GID;
        payload[AUTO_CARD_CONFIG_INDEX] = (byte) AutoCardSubOid.SetStrProfile.value;
        try {
            System.arraycopy(
                    strProfileData, 0, payload, AUTO_CARD_PAYLOAD_OFFSET, strProfileData.length);
            byte[] vendorRsp =
                    mNxpNciPacketHandler.sendVendorNciMessage(
                            NxpNfcConstants.NFC_NCI_PROP_GID,
                            NxpNfcConstants.NXP_NFC_PROP_OID,
                            payload);
            if (vendorRsp == null) {
                NxpNfcLogger.e(TAG, "setStrReaderProfiles response: Null");
                return NfcAdapter.SEND_VENDOR_NCI_STATUS_FAILED;
            }
            if (vendorRsp.length > AUTO_CARD_STATUS_RSP_INDEX) {
                return vendorRsp[AUTO_CARD_STATUS_RSP_INDEX];
            } else {
                NxpNfcLogger.e(TAG, "sendVendorNcicmd failed");
                return NfcAdapter.SEND_VENDOR_NCI_STATUS_FAILED;
            }
        } catch (Exception e) {
            NxpNfcLogger.e(TAG, "Exception in sendVendorNciMessage");
            return NfcAdapter.SEND_VENDOR_NCI_STATUS_FAILED;
        }
    }

    public @AutoCardStatus int deleteStrReaderProfiles(byte[] strProfileData) throws IOException {
      if (strProfileData == null)
        return INxpNfcAdapter.EACSTATUS_ERROR_INVALID_PARAM;
      if (mNfcAdapter.getAdapterState() == NfcAdapter.STATE_OFF) {
        NxpNfcLogger.e(TAG, "NFC is disabled");
        return INxpNfcAdapter.EACSTATUS_ERROR_NFC_IS_OFF;
      }
      byte[] payload = new byte[strProfileData.length + AUTO_CARD_PAYLOAD_OFFSET];
      payload[NXP_NFC_AUTO_CARD_SUB_OID_INDEX] = (byte) NXP_NFC_AUTO_CARD_SUB_GID;
      payload[AUTO_CARD_CONFIG_INDEX] = (byte) AutoCardSubOid.DeleteProfile.value;
      try {
        System.arraycopy(
            strProfileData, 0, payload, AUTO_CARD_PAYLOAD_OFFSET, strProfileData.length);
        byte[] vendorRsp = mNxpNciPacketHandler.sendVendorNciMessage(
            NxpNfcConstants.NFC_NCI_PROP_GID, NxpNfcConstants.NXP_NFC_PROP_OID, payload);
        if (vendorRsp == null) {
          NxpNfcLogger.e(TAG, "deleteStrReaderProfiles response: Null");
          return NfcAdapter.SEND_VENDOR_NCI_STATUS_FAILED;
        }
        if (vendorRsp.length > AUTO_CARD_STATUS_RSP_INDEX) {
          return vendorRsp[AUTO_CARD_STATUS_RSP_INDEX];
        } else {
          NxpNfcLogger.e(TAG, "sendVendorNcicmd failed");
          return NfcAdapter.SEND_VENDOR_NCI_STATUS_FAILED;
        }
      } catch (Exception e) {
        NxpNfcLogger.e(TAG, "Exception in sendVendorNciMessage");
        return NfcAdapter.SEND_VENDOR_NCI_STATUS_FAILED;
      }
    }

    public @AutoCardStatus int setStrActivatedAID(byte[] aid) throws IOException {
        if (aid == null || aid.length > STR_AID_MAX_LENGTH || aid.length < STR_AID_MIN_LENGTH)
            return INxpNfcAdapter.EACSTATUS_ERROR_INVALID_PARAM;
        if (mNfcAdapter.getAdapterState() == NfcAdapter.STATE_OFF) {
            NxpNfcLogger.e(TAG, "NFC is disabled");
            return INxpNfcAdapter.EACSTATUS_ERROR_NFC_IS_OFF;
        }
        byte[] payload = new byte[aid.length + AUTO_CARD_PAYLOAD_OFFSET + 1];
        payload[NXP_NFC_AUTO_CARD_SUB_OID_INDEX] = (byte) NXP_NFC_AUTO_CARD_SUB_GID;
        payload[AUTO_CARD_CONFIG_INDEX] = (byte) AutoCardSubOid.SetStrActivateAid.value;
        payload[AID_LENGTH_INDEX] = (byte) aid.length;
        try {
            System.arraycopy(aid, 0, payload, (AUTO_CARD_PAYLOAD_OFFSET + 1), aid.length);
            byte[] vendorRsp =
                    mNxpNciPacketHandler.sendVendorNciMessage(
                            NxpNfcConstants.NFC_NCI_PROP_GID,
                            NxpNfcConstants.NXP_NFC_PROP_OID,
                            payload);
            if (vendorRsp == null) {
                NxpNfcLogger.e(TAG, "setStrActivatedAID response: Null");
                return NfcAdapter.SEND_VENDOR_NCI_STATUS_FAILED;
            }
            if (vendorRsp.length > AUTO_CARD_STATUS_RSP_INDEX) {
                return vendorRsp[AUTO_CARD_STATUS_RSP_INDEX];
            } else {
                NxpNfcLogger.e(TAG, "sendVendorNcicmd failed");
                return NfcAdapter.SEND_VENDOR_NCI_STATUS_FAILED;
            }
        } catch (Exception e) {
            NxpNfcLogger.e(TAG, "Exception in sendVendorNciMessage");
            return NfcAdapter.SEND_VENDOR_NCI_STATUS_FAILED;
        }
    }

    public @AutoCardStatus int setStrEvtWeight(int eventWeight) throws IOException {
        if (mNfcAdapter.getAdapterState() == NfcAdapter.STATE_OFF) {
            NxpNfcLogger.e(TAG, "NFC is disabled");
            return INxpNfcAdapter.EACSTATUS_ERROR_NFC_IS_OFF;
        }
        byte[] payload = new byte[AUTO_CARD_PAYLOAD_OFFSET + 1];
        payload[NXP_NFC_AUTO_CARD_SUB_OID_INDEX] = (byte) NXP_NFC_AUTO_CARD_SUB_GID;
        payload[AUTO_CARD_CONFIG_INDEX] = (byte) AutoCardSubOid.SetStrEventWeightVal.value;
        payload[AID_LENGTH_INDEX] = (byte) (eventWeight & 0xFF);
        try {
            byte[] vendorRsp =
                    mNxpNciPacketHandler.sendVendorNciMessage(
                            NxpNfcConstants.NFC_NCI_PROP_GID,
                            NxpNfcConstants.NXP_NFC_PROP_OID,
                            payload);
            if (vendorRsp == null) {
                NxpNfcLogger.e(TAG, "setStrEvtWeight response: Null");
                return NfcAdapter.SEND_VENDOR_NCI_STATUS_FAILED;
            }
            if (vendorRsp.length > AUTO_CARD_STATUS_RSP_INDEX) {
                return vendorRsp[AUTO_CARD_STATUS_RSP_INDEX];
            } else {
                NxpNfcLogger.e(TAG, "sendVendorNcicmd failed");
                return NfcAdapter.SEND_VENDOR_NCI_STATUS_FAILED;
            }
        } catch (Exception e) {
            NxpNfcLogger.e(TAG, "Exception in sendVendorNciMessage");
            return NfcAdapter.SEND_VENDOR_NCI_STATUS_FAILED;
        }
    }

    public @AutoCardStatus int setStrEvtThresholdFactor(int thresholdFactor) throws IOException {
        if (mNfcAdapter.getAdapterState() == NfcAdapter.STATE_OFF) {
            NxpNfcLogger.e(TAG, "NFC is disabled");
            return INxpNfcAdapter.EACSTATUS_ERROR_NFC_IS_OFF;
        }
        byte[] payload = new byte[AUTO_CARD_PAYLOAD_OFFSET + 1];
        payload[NXP_NFC_AUTO_CARD_SUB_OID_INDEX] = (byte) NXP_NFC_AUTO_CARD_SUB_GID;
        payload[AUTO_CARD_CONFIG_INDEX] =
            (byte) AutoCardSubOid.SetStrProfilematchThresholdVal.value;
        payload[AID_LENGTH_INDEX] = (byte) (thresholdFactor & 0xFF);
        try {
            byte[] vendorRsp =
                    mNxpNciPacketHandler.sendVendorNciMessage(
                            NxpNfcConstants.NFC_NCI_PROP_GID,
                            NxpNfcConstants.NXP_NFC_PROP_OID,
                            payload);
            if (vendorRsp == null) {
                NxpNfcLogger.e(TAG, "setStrEvtThresholdFactor response: Null");
                return NfcAdapter.SEND_VENDOR_NCI_STATUS_FAILED;
            }
            if (vendorRsp.length > AUTO_CARD_STATUS_RSP_INDEX) {
                return vendorRsp[AUTO_CARD_STATUS_RSP_INDEX];
            } else {
                NxpNfcLogger.e(TAG, "sendVendorNcicmd failed");
                return NfcAdapter.SEND_VENDOR_NCI_STATUS_FAILED;
            }
        } catch (Exception e) {
            NxpNfcLogger.e(TAG, "Exception in sendVendorNciMessage");
            return NfcAdapter.SEND_VENDOR_NCI_STATUS_FAILED;
        }
    }
}
