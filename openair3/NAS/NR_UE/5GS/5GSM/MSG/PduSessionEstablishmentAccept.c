/*
 * SPDX-License-Identifier: LicenseRef-CSSL-1.0
 */

#include <netinet/in.h>
#include <arpa/inet.h>
#include "PduSessionEstablishmentAccept.h"
#include "fgsm_lib.h"
#include "common/utils/LOG/log.h"
#include "common/utils/utils.h" // text_info_t, TO_ENUM, TO_TEXT
#include "fgs_nas_utils.h"

/**
 * @brief PDU session establishment accept (8.3.2 of 3GPP TS 24.501)
 *        network to UE
 * @return number of octets decoded, -1 if the message is not valid
 */
int decode_pdu_session_establishment_accept_msg(pdu_session_establishment_accept_msg_t *psea_msg, uint8_t *buffer, uint32_t msg_length)
{
  uint8_t *curPtr = buffer;
  uint8_t *end = buffer + msg_length;

  /* Mandatory PDU Session Establishment Accept IEs */
  if (msg_length < 1)
    return -1;
  // PDU Session Type (half octet)
  psea_msg->pdu_type = *curPtr & 0x0f;
  // SSC Mode (half octet)
  psea_msg->ssc_mode = (*curPtr++ & 0xf0) >> 4;
  // Authorized QoS Rules
  auth_qos_rule_t *qos_rules = &psea_msg->qos_rules;
  const int rules_len = get_len_lv_e(curPtr, end - curPtr);
  if (rules_len < 0) {
    LOG_E(NAS, "PDU Session Establishment Accept: QoS rules longer than the message\n");
    return -1;
  }
  qos_rules->length = rules_len;
  curPtr += sizeof(qos_rules->length);
  /* Decode rule IEs as long as the total length
    of all IEs (qos_rules->length) is not reached */
  uint8_t *rules_end = curPtr + rules_len;
  while (curPtr < rules_end) {
    const int rule_len = decode_qos_rule(curPtr, rules_end - curPtr, &qos_rules->rule[0]);
    if (rule_len < 0)
      return -1;
    curPtr += rule_len;
  }
  // Session-AMBR (M), skip content
  if (end - curPtr < 1 || end - curPtr < 1 + *curPtr) {
    LOG_E(NAS, "PDU Session Establishment Accept: Session-AMBR longer than the message\n");
    return -1;
  }
  psea_msg->sess_ambr.length = *curPtr++;
  curPtr += psea_msg->sess_ambr.length;

  /* Optional Presence IEs */
  while (curPtr < end) {
    const uint8_t psea_iei = *curPtr++;
    LOG_T(NAS, "PDU SESSION ESTABLISHMENT ACCEPT - Received IEI 0x%02x\n", psea_iei);
    // length of the value, after the length field if any
    int len = -1;
    switch (psea_iei) {
      case IEI_5GSM_CAUSE:
      case IEI_RQ_TIMER_VALUE: /* TS 24.008 10.5.7.3 */
        len = 1;
        break;

      case IEI_ALWAYSON_PDU: /* the value is in the octet of the IEI */
      case IEI_ALWAYSON_PDU | 0x01:
        len = 0;
        break;

      case IEI_PDU_ADDRESS:
      case IEI_SNSSAI:
      case IEI_DNN:
        if (curPtr < end)
          len = *curPtr++;
        break;

      case IEI_MAPPED_EPS:
      case IEI_EAP_MSG:
      case IEI_AUTH_QOS_DESC:
      case IEI_EXT_CONF_OPT:
        len = get_len_lv_e(curPtr, end - curPtr);
        curPtr += len < 0 ? 0 : sizeof(uint16_t);
        break;

      default:
        PRINT_ERROR("Unknown IEI %d\n", psea_iei);
        return curPtr - buffer; // its length is unknown: stop processing
    }
    if (len < 0 || len > end - curPtr) {
      LOG_E(NAS, "PDU Session Establishment Accept: IE 0x%02x longer than the message\n", psea_iei);
      return -1;
    }

    switch (psea_iei) {
      case IEI_PDU_ADDRESS: {
        pdu_address_t *pdu_addr = &psea_msg->pdu_addr_ie;
        if (len < 1)
          return -1;
        /* Octet 3 */
        // PDU type (3 bits)
        pdu_addr->pdu_type = *curPtr & 0x07;
        // SMF's IPv6 link local address (1 bit)
        uint8_t si6lla = (*curPtr >> 3) & 0x01;
        if (si6lla)
          LOG_E(NAS, "SMF's IPv6 link local address is not handled\n");

        /* Octet 4 to n */
        // PDU address information
        // 24.501 Sec 9.11.4.10: "If the PDU session type value indicates
        // IPv4v6, the PDU address information in octet 4 to octet 11
        // contains an interface identifier for the IPv6 link local address
        // and in octet 12 to octet 15 contains an IPv4 address."
        const int addr_len = pdu_addr->pdu_type == PDU_SESSION_TYPE_IPV4     ? IPv4_ADDRESS_LENGTH
                             : pdu_addr->pdu_type == PDU_SESSION_TYPE_IPV6   ? IPv6_INTERFACE_ID_LENGTH
                             : pdu_addr->pdu_type == PDU_SESSION_TYPE_IPV4V6 ? IPv4_ADDRESS_LENGTH + IPv6_INTERFACE_ID_LENGTH
                                                                             : 0;
        if (addr_len == 0) {
          LOG_E(NAS, "unknown/unhandled PDU session establishment accept PDU type %d\n", pdu_addr->pdu_type);
          break;
        }
        if (len < 1 + addr_len) {
          LOG_E(NAS, "PDU Session Establishment Accept: PDU address of %d octets for type %d\n", len, pdu_addr->pdu_type);
          return -1;
        }
        pdu_addr->pdu_length = len;
        uint8_t *addr = pdu_addr->pdu_addr_oct;
        memcpy(addr, curPtr + 1, addr_len);
        if (pdu_addr->pdu_type == PDU_SESSION_TYPE_IPV4)
          LOG_I(NAS, "Received PDU Session Establishment Accept, UE IPv4: %u.%u.%u.%u\n", addr[0], addr[1], addr[2], addr[3]);
        else if (pdu_addr->pdu_type == PDU_SESSION_TYPE_IPV6)
          LOG_I(NAS, "Received PDU Session Establishment Accept, UE IPv6: %u.%u.%u.%u.%u.%u.%u.%u\n",
                addr[0], addr[1], addr[2], addr[3], addr[4], addr[5], addr[6], addr[7]);
        else
          LOG_I(NAS, "Received PDU Session Establishment Accept, UE IPv4v6: %u.%u.%u.%u/%u.%u.%u.%u.%u.%u.%u.%u\n",
                addr[8], addr[9], addr[10], addr[11],
                addr[0], addr[1], addr[2], addr[3], addr[4], addr[5], addr[6], addr[7]);
        break;
      }

      case IEI_AUTH_QOS_DESC:
        psea_msg->qos_fd_ie.length = len;
        break;

      case IEI_EXT_CONF_OPT:
        psea_msg->ext_pp_ie.length = len;
        break;

      case IEI_DNN:
        psea_msg->dnn_ie.dnn_length = len;
        if (len > APN_MAX_LEN || len < APN_MIN_LEN)
          LOG_E(NAS, "PDU SESSION ESTABLISHMENT ACCEPT - DNN IE has invalid length\n");
        else
          LOG_T(NAS, "PDU SESSION ESTABLISHMENT ACCEPT - APN: %.*s\n", len, (char *)curPtr);
        return curPtr + len - buffer; // the IEs that follow are not decoded

      default: /* Omitted */
        break;
    }
    curPtr += len;
  }
  return curPtr - buffer;
}
