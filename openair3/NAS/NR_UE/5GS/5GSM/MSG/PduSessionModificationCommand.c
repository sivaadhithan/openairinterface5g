/*
 * SPDX-License-Identifier: LicenseRef-CSSL-1.0
 */

#include <netinet/in.h>
#include <arpa/inet.h>
#include "PduSessionModificationCommand.h"
#include "fgsm_lib.h"
#include "common/utils/LOG/log.h"
#include "common/utils/utils.h"
#include "fgs_nas_utils.h"

/**
 * @brief PDU session modification command (8.3.9 of 3GPP TS 24.501)
 *        network to UE
 */
int decode_pdu_session_modification_command(pdu_session_modification_command_msg_t *psmc_msg,
                                            uint8_t *buffer,
                                            uint32_t msg_length)
{
  uint8_t *curPtr = buffer;
  uint8_t *end = buffer + msg_length;

  /* All IEs are optional in PDU Session Modification Command */
  while (curPtr < end) {
    uint8_t psmc_iei = *curPtr++;
    LOG_T(NAS, "PDU SESSION MODIFICATION COMMAND - Received IEI 0x%02x\n", psmc_iei);
    // length of the value, after the length field if any
    int len = 0;
    switch (psmc_iei) {
      case IEI_MOD_5GSM_CAUSE:
      case IEI_MOD_RQ_TIMER_VALUE:
        len = 1;
        break;
      case IEI_MOD_SESSION_AMBR: // one octet of length, six of contents
        len = curPtr < end && *curPtr == 6 ? 7 : -1;
        break;
      case IEI_MOD_AUTH_QOS_RULES:
      case IEI_MOD_MAPPED_EPS:
      case IEI_MOD_AUTH_QOS_DESC:
      case IEI_MOD_EXT_CONF_OPT:
        len = get_len_lv_e(curPtr, end - curPtr);
        curPtr += len < 0 ? 0 : sizeof(uint16_t);
        break;
      default:
        break;
    }
    if (len < 0 || len > end - curPtr) {
      LOG_E(NAS, "PDU Session Modification Command: IE 0x%02x longer than the message\n", psmc_iei);
      return -1;
    }

    switch (psmc_iei) {
      case IEI_MOD_5GSM_CAUSE:
        psmc_msg->cause = *curPtr++;
        psmc_msg->cause_present = true;
        LOG_I(NAS, "Received PDU Session Modification Command, 5GSM cause: 0x%02x\n", psmc_msg->cause);
        break;

      case IEI_MOD_SESSION_AMBR:
        psmc_msg->sess_ambr.length = *curPtr++;
        psmc_msg->sess_ambr.unit_dl = *curPtr++;
        GET_SHORT(curPtr, psmc_msg->sess_ambr.sess_dl);
        curPtr += sizeof(psmc_msg->sess_ambr.sess_dl);
        psmc_msg->sess_ambr.unit_ul = *curPtr++;
        GET_SHORT(curPtr, psmc_msg->sess_ambr.sess_ul);
        curPtr += sizeof(psmc_msg->sess_ambr.sess_ul);
        psmc_msg->sess_ambr_present = true;
        LOG_I(NAS,
              "Received PDU Session Modification Command, Session-AMBR: DL unit=%d rate=%d, UL unit=%d rate=%d\n",
              psmc_msg->sess_ambr.unit_dl,
              psmc_msg->sess_ambr.sess_dl,
              psmc_msg->sess_ambr.unit_ul,
              psmc_msg->sess_ambr.sess_ul);
        break;

      case IEI_MOD_RQ_TIMER_VALUE:
        curPtr++; /* TS 24.008 10.5.7.3 - skip for now */
        break;

      case IEI_MOD_ALWAYSON_PDU:
      case IEI_MOD_ALWAYSON_PDU | 0x01: /* APSI flag (bit 1) set */
        break;

      case IEI_MOD_AUTH_QOS_RULES: {
        auth_qos_rule_t *qos_rules = &psmc_msg->qos_rules;
        qos_rules->length = len;
        uint8_t *rules_end = curPtr + len;

        /* Decode rule IEs as long as the total length of all IEs is not reached */
        int rule_idx = 0;

        while (curPtr < rules_end && rule_idx < MAX_NUM_QOS_RULES) {
          const int rule_len = decode_qos_rule(curPtr, rules_end - curPtr, &qos_rules->rule[rule_idx]);
          if (rule_len < 0)
            return -1;
          curPtr += rule_len;

          LOG_I(NAS,
                "Received PDU Session Modification Command, QoS Rule %d: op=%d qfi=%d dqr=%d nb_pf=%d (decoded %d filters)\n",
                qos_rules->rule[rule_idx].id,
                qos_rules->rule[rule_idx].oc,
                qos_rules->rule[rule_idx].qfi,
                qos_rules->rule[rule_idx].dqr,
                qos_rules->rule[rule_idx].nb_pf,
                qos_rules->rule[rule_idx].num_packet_filters);
          rule_idx++;
        }
        curPtr = rules_end;
        psmc_msg->qos_rules.num_rules = rule_idx;
        psmc_msg->qos_rules_present = true;
        break;
      }

      case IEI_MOD_MAPPED_EPS:
        curPtr += len;
        break;

      case IEI_MOD_AUTH_QOS_DESC:
        psmc_msg->qos_fd_ie.length = len;
        psmc_msg->qos_fd_present = true;
        curPtr += len;
        break;

      case IEI_MOD_EXT_CONF_OPT:
        psmc_msg->ext_pp_ie.length = len;
        psmc_msg->ext_pp_present = true;
        curPtr += len;
        break;

      default:
        LOG_W(NAS, "PDU SESSION MODIFICATION COMMAND - Unknown IEI 0x%02x\n", psmc_iei);
        return -1;
    }
  }

  return curPtr - buffer;
}
