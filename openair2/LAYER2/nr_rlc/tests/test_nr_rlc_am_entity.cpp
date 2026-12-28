/*
 * SPDX-License-Identifier: LicenseRef-CSSL-1.0
 */

#include "gtest/gtest.h"
extern "C" {
#include "common/platform_types.h"
#include "openair2/LAYER2/nr_rlc/nr_rlc_entity_am.h"
#include "openair2/LAYER2/nr_rlc/nr_rlc_entity.h"
#include "common/utils/LOG/log.h"
#include "common/config/config_load_configmodule.h"
extern configmodule_interface_t *uniqCfg;
}
#include <iostream>

int sdu_delivered_count = 0;
int sdu_acked_count = 0;
void deliver_sdu(void *deliver_sdu_data, nr_rlc_entity_t *entity, char *buf, int size)
{
  UNUSED(deliver_sdu_data);
  UNUSED(entity);
  sdu_delivered_count++;
  char payload[300];
  ASSERT_LE(size, sizeof(payload));
  snprintf(payload, size, "%s", buf);
  std::cout << "Delivered sdu: " << payload << std::endl;
}

void sdu_successful_delivery(void *sdu_successful_delivery_data, nr_rlc_entity_t *entity, int sdu_id)
{
  UNUSED(sdu_successful_delivery_data);
  UNUSED(entity);
  sdu_acked_count++;
  std::cout << "SDU " << sdu_id << " acked" << std::endl;
}

void max_retx_reached(void *max_retx_reached_data, nr_rlc_entity_t *entity)
{
  UNUSED(max_retx_reached_data);
  UNUSED(entity);
}

TEST(nr_rlc_am_entity, test_init)
{
  nr_rlc_entity_t *entity = new_nr_rlc_entity_am(100,
                                                 100,
                                                 deliver_sdu,
                                                 NULL,
                                                 sdu_successful_delivery,
                                                 NULL,
                                                 max_retx_reached,
                                                 NULL,
                                                 45,
                                                 35,
                                                 0,
                                                 -1,
                                                 -1,
                                                 8,
                                                 12,
                                                 12);
  char buf[30];
  EXPECT_EQ(entity->generate_pdu(entity, buf, sizeof(buf)), 0) << "No PDCP SDU provided to RLC, expected no RLC PDUS";

  entity->delete_entity(entity);
}

TEST(nr_rlc_am_entity, test_segmentation_reassembly)
{
  nr_rlc_entity_t *tx_entity = new_nr_rlc_entity_am(100,
                                                    100,
                                                    deliver_sdu,
                                                    NULL,
                                                    sdu_successful_delivery,
                                                    NULL,
                                                    max_retx_reached,
                                                    NULL,
                                                    45,
                                                    35,
                                                    0,
                                                    -1,
                                                    -1,
                                                    8,
                                                    12,
                                                    12);

  nr_rlc_entity_t *rx_entity = new_nr_rlc_entity_am(100,
                                                    100,
                                                    deliver_sdu,
                                                    NULL,
                                                    sdu_successful_delivery,
                                                    NULL,
                                                    max_retx_reached,
                                                    NULL,
                                                    45,
                                                    35,
                                                    0,
                                                    -1,
                                                    -1,
                                                    8,
                                                    12,
                                                    12);
  char buf[30] = {0};
  snprintf(buf, sizeof(buf), "%s", "Message");
  EXPECT_EQ(tx_entity->generate_pdu(tx_entity, buf, sizeof(buf)), 0) << "No PDCP SDU provided to RLC, expected no RLC PDUS";

  // Higher layer IF -> deliver PDCP SDU
  tx_entity->recv_sdu(tx_entity, buf, sizeof(buf), 0);
  sdu_delivered_count = 0;
  for (auto i = 0; i < 10; i++) {
    if (sdu_delivered_count == 1) {
      break;
    }
    int size = tx_entity->generate_pdu(tx_entity, buf, 10);
    EXPECT_GT(size, 0);
    rx_entity->recv_pdu(rx_entity, buf, size);
  }
  EXPECT_EQ(sdu_delivered_count, 1);
  sdu_acked_count = 0;
  int size = rx_entity->generate_pdu(rx_entity, buf, 30);
  tx_entity->recv_pdu(tx_entity, buf, size);
  EXPECT_EQ(sdu_acked_count, 1);

  tx_entity->delete_entity(tx_entity);
  rx_entity->delete_entity(rx_entity);
}

TEST(nr_rlc_am_entity, test_ack_out_of_order)
{
  nr_rlc_entity_t *tx_entity = new_nr_rlc_entity_am(100,
                                                    100,
                                                    deliver_sdu,
                                                    NULL,
                                                    sdu_successful_delivery,
                                                    NULL,
                                                    max_retx_reached,
                                                    NULL,
                                                    5,
                                                    35,
                                                    0,
                                                    4,
                                                    -1,
                                                    8,
                                                    12,
                                                    12);

  nr_rlc_entity_t *rx_entity = new_nr_rlc_entity_am(100,
                                                    100,
                                                    deliver_sdu,
                                                    NULL,
                                                    sdu_successful_delivery,
                                                    NULL,
                                                    max_retx_reached,
                                                    NULL,
                                                    5,
                                                    35,
                                                    0,
                                                    4,
                                                    -1,
                                                    8,
                                                    12,
                                                    12);

  char buf[30] = {0};
  EXPECT_EQ(tx_entity->generate_pdu(tx_entity, buf, sizeof(buf)), 0) << "No PDCP SDU provided to RLC, expected no RLC PDUS";
  // Higher layer IF -> deliver PDCP SDU
  // Generate 4 PDCP SDUS
  snprintf(buf, sizeof(buf), "%s", "Message 1");
  tx_entity->recv_sdu(tx_entity, buf, sizeof(buf), 0);
  snprintf(buf, sizeof(buf), "%s", "Message 2");
  tx_entity->recv_sdu(tx_entity, buf, sizeof(buf), 1);
  snprintf(buf, sizeof(buf), "%s", "Message 3");
  tx_entity->recv_sdu(tx_entity, buf, sizeof(buf), 2);

  sdu_delivered_count = 0;
  sdu_acked_count = 0;
  char pdu_buf[40];
  uint64_t time = 0;
  for (auto i = 0; i < 3; i++) {
    int size = tx_entity->generate_pdu(tx_entity, pdu_buf, sizeof(pdu_buf));
    EXPECT_GT(size, 0);
    // Do not deliver PDU 2 to RX entity
    if (i != 1) {
      rx_entity->recv_pdu(rx_entity, pdu_buf, size);
    }
    tx_entity->set_time(tx_entity, time);
    rx_entity->set_time(rx_entity, time);
    EXPECT_EQ(((nr_rlc_entity_am_t *)tx_entity)->t_current, time);
    EXPECT_EQ(((nr_rlc_entity_am_t *)rx_entity)->t_current, time);
    time++;
  }
  EXPECT_EQ(sdu_delivered_count, 2) << "Expected 2 out of 3 SDUs delivered";

  int size = rx_entity->generate_pdu(rx_entity, pdu_buf, sizeof(pdu_buf));
  EXPECT_GT(size, 0);
  tx_entity->recv_pdu(tx_entity, pdu_buf, size);

  // Triggers t-poll-retransmit and retransmission of the lost PDU
  for (auto i = 0; i < 5; i++) {
    tx_entity->set_time(tx_entity, time);
    rx_entity->set_time(rx_entity, time);
    EXPECT_EQ(((nr_rlc_entity_am_t *)tx_entity)->t_current, time);
    EXPECT_EQ(((nr_rlc_entity_am_t *)rx_entity)->t_current, time);
    size = tx_entity->generate_pdu(tx_entity, pdu_buf, sizeof(pdu_buf));
    if (size != 0)
      rx_entity->recv_pdu(rx_entity, pdu_buf, size);
    size = rx_entity->generate_pdu(rx_entity, pdu_buf, sizeof(pdu_buf));
    if (size != 0)
      tx_entity->recv_pdu(tx_entity, pdu_buf, size);
    time++;
  }
  EXPECT_EQ(sdu_acked_count, 3);
  EXPECT_EQ(sdu_delivered_count, 3);

  tx_entity->delete_entity(tx_entity);
  rx_entity->delete_entity(rx_entity);
}

TEST(nr_rlc_am_entity, test_receiver_reassembly_timer)
{
  // Disable periodic polling and keep an SDU queued to isolate receiver-timer feedback.
  auto create_entity = []() {
    return new_nr_rlc_entity_am(100,
                                100,
                                deliver_sdu,
                                NULL,
                                sdu_successful_delivery,
                                NULL,
                                max_retx_reached,
                                NULL,
                                45,
                                35,
                                0,
                                -1,
                                -1,
                                8,
                                12,
                                12);
  };
  nr_rlc_entity_t *tx_entity = create_entity();
  nr_rlc_entity_t *rx_entity = create_entity();
  tx_entity->set_time(tx_entity, 1);
  rx_entity->set_time(rx_entity, 1);
  sdu_delivered_count = 0;
  sdu_acked_count = 0;

  char message[] = "Message";
  for (int i = 0; i < 4; i++)
    tx_entity->recv_sdu(tx_entity, message, sizeof(message), i);

  char pdu_buf[40];
  for (int i = 0; i < 3; i++) {
    int size = tx_entity->generate_pdu(tx_entity, pdu_buf, sizeof(pdu_buf));
    EXPECT_GT(size, 0);
    if (size > 0 && i != 1)
      rx_entity->recv_pdu(rx_entity, pdu_buf, size);
  }
  EXPECT_EQ(sdu_delivered_count, 2);
  EXPECT_EQ(rx_entity->generate_pdu(rx_entity, pdu_buf, sizeof(pdu_buf)), 0);

  rx_entity->set_time(rx_entity, 35);
  EXPECT_EQ(rx_entity->generate_pdu(rx_entity, pdu_buf, sizeof(pdu_buf)), 0);
  rx_entity->set_time(rx_entity, 40);
  int size = rx_entity->generate_pdu(rx_entity, pdu_buf, sizeof(pdu_buf));
  EXPECT_GT(size, 0);
  if (size > 0) {
    tx_entity->recv_pdu(tx_entity, pdu_buf, size);
    size = tx_entity->generate_pdu(tx_entity, pdu_buf, sizeof(pdu_buf));
    EXPECT_GT(size, 0);
    if (size > 0)
      rx_entity->recv_pdu(rx_entity, pdu_buf, size);
  }
  EXPECT_EQ(tx_entity->stats.txpdu_retx_pkts, 1u);
  EXPECT_EQ(sdu_delivered_count, 3);

  tx_entity->delete_entity(tx_entity);
  rx_entity->delete_entity(rx_entity);
}

TEST(nr_rlc_am_entity, test_status_size_cache)
{
  nr_rlc_entity_t *entity = new_nr_rlc_entity_am(100,
                                                 100,
                                                 deliver_sdu,
                                                 NULL,
                                                 sdu_successful_delivery,
                                                 NULL,
                                                 max_retx_reached,
                                                 NULL,
                                                 5,
                                                 35,
                                                 10,
                                                 -1,
                                                 -1,
                                                 8,
                                                 12,
                                                 12);
  // Complete SDUs with 12-bit SNs. SN 1 requests STATUS while SN 0 is missing.
  char polled_sn1[] = {static_cast<char>(0xc0), 1, 'B', '\0'};
  char sn0[] = {static_cast<char>(0x80), 0, 'A', '\0'};
  char status[16];

  entity->set_time(entity, 1);
  entity->recv_pdu(entity, polled_sn1, sizeof(polled_sn1));
  EXPECT_EQ(entity->buffer_status(entity, sizeof(status)).status_size, 3);

  // Reassembly expiry makes the missing SN reportable.
  entity->set_time(entity, 37);
  EXPECT_EQ(entity->buffer_status(entity, sizeof(status)).status_size, 5);
  EXPECT_EQ(entity->buffer_status(entity, sizeof(status)).status_size, 5);
  EXPECT_EQ(entity->buffer_status(entity, 4).status_size, 3);
  EXPECT_EQ(entity->buffer_status(entity, 2).status_size, 0);
  EXPECT_EQ(entity->buffer_status(entity, sizeof(status)).status_size, 5);

  // Filling the gap invalidates the cached NACK size.
  entity->recv_pdu(entity, sn0, sizeof(sn0));
  EXPECT_EQ(entity->buffer_status(entity, sizeof(status)).status_size, 3);
  EXPECT_EQ(entity->generate_pdu(entity, status, sizeof(status)), 3);

  entity->recv_pdu(entity, polled_sn1, sizeof(polled_sn1));
  EXPECT_EQ(entity->buffer_status(entity, sizeof(status)).status_size, 0);
  entity->set_time(entity, 48);
  EXPECT_EQ(entity->buffer_status(entity, sizeof(status)).status_size, 3);

  entity->reestablishment(entity);
  EXPECT_EQ(entity->buffer_status(entity, sizeof(status)).status_size, 0);
  entity->delete_entity(entity);
}

static nr_rlc_entity_t *new_am(int rx_sn_length, int tx_sn_length)
{
  return new_nr_rlc_entity_am(100000,
                              100000,
                              deliver_sdu,
                              NULL,
                              sdu_successful_delivery,
                              NULL,
                              max_retx_reached,
                              NULL,
                              45,
                              35,
                              0,
                              1, // poll in each PDU
                              -1,
                              8,
                              rx_sn_length,
                              tx_sn_length);
}

// num_sdus from tx to rx in segments, one PDU out of 5 is lost once; rx also has data, sent with the STATUS PDUs
static void exchange(nr_rlc_entity_t *tx, nr_rlc_entity_t *rx, int num_sdus)
{
  sdu_delivered_count = 0;
  sdu_acked_count = 0;
  uint64_t now = 1;
  char sdu[50] = "SDU";
  char pdu[100];
  for (int i = 0; i < 20 * num_sdus && sdu_acked_count < 2 * num_sdus; i++) {
    tx->set_time(tx, now);
    rx->set_time(rx, now);
    now += 10;
    if (i < num_sdus) {
      tx->recv_sdu(tx, sdu, sizeof(sdu), i);
      rx->recv_sdu(rx, sdu, sizeof(sdu), i);
    }
    int size = tx->generate_pdu(tx, pdu, 40);
    if (size > 0 && i % 5 != 3)
      rx->recv_pdu(rx, pdu, size);
    size = rx->generate_pdu(rx, pdu, sizeof(pdu));
    if (size > 0)
      tx->recv_pdu(tx, pdu, size);
  }
  EXPECT_EQ(sdu_delivered_count, 2 * num_sdus);
  EXPECT_EQ(sdu_acked_count, 2 * num_sdus);
}

// sn-FieldLength is configured separately in DL and UL
TEST(nr_rlc_am_entity, test_sn_length_per_direction)
{
  nr_rlc_entity_t *ue = new_am(18, 12);
  nr_rlc_entity_t *gnb = new_am(12, 18);
  // more than the SNs of 12 bits
  exchange(gnb, ue, 5000);
  exchange(ue, gnb, 5000);
  // the lengths are exchanged: the entities start again from SN 0
  nr_rlc_entity_am_reconfigure(ue, 45, 35, 0, 1, -1, 8, 12, 18);
  nr_rlc_entity_am_reconfigure(gnb, 45, 35, 0, 1, -1, 8, 18, 12);
  exchange(gnb, ue, 5000);
  // no SN length in the reconfiguration: no change
  nr_rlc_entity_am_reconfigure(ue, 45, 35, 0, 1, -1, 8, 0, 0);
  exchange(ue, gnb, 100);
  ue->delete_entity(ue);
  gnb->delete_entity(gnb);
}

// the size of the NACKs is the one of the SNs received
TEST(nr_rlc_am_entity, test_status_size_18_bits)
{
  nr_rlc_entity_t *entity = new_am(18, 12);
  // complete SDU with SN 1 and poll
  char polled_sn1[] = {static_cast<char>(0xc0), 0, 1, 'B', '\0'};
  entity->set_time(entity, 1);
  entity->recv_pdu(entity, polled_sn1, sizeof(polled_sn1));
  entity->set_time(entity, 37);
  EXPECT_EQ(entity->buffer_status(entity, 16).status_size, 6);
  entity->delete_entity(entity);
}

TEST(nr_rlc_um_entity, test_sn_length_per_direction)
{
  nr_rlc_entity_t *a = new_nr_rlc_entity_um(1000, 1000, deliver_sdu, NULL, 35, 6, 12);
  nr_rlc_entity_t *b = new_nr_rlc_entity_um(1000, 1000, deliver_sdu, NULL, 35, 12, 6);
  sdu_delivered_count = 0;
  char sdu[50] = "SDU";
  char pdu[100];
  for (int i = 0; i < 200; i++) {
    a->recv_sdu(a, sdu, sizeof(sdu), i);
    b->recv_sdu(b, sdu, sizeof(sdu), i);
    for (int size; (size = a->generate_pdu(a, pdu, 30)) > 0;)
      b->recv_pdu(b, pdu, size);
    for (int size; (size = b->generate_pdu(b, pdu, 30)) > 0;)
      a->recv_pdu(a, pdu, size);
  }
  EXPECT_EQ(sdu_delivered_count, 400);
  a->delete_entity(a);
  b->delete_entity(b);
}

TEST(nr_rlc_um_entity, test_unidirectional)
{
  nr_rlc_entity_t *tx = new_nr_rlc_entity_um(1000, 1000, deliver_sdu, NULL, 35, 0, 12);
  nr_rlc_entity_t *rx = new_nr_rlc_entity_um(1000, 1000, deliver_sdu, NULL, 35, 12, 0);
  sdu_delivered_count = 0;
  char sdu[50] = "SDU";
  char pdu[100];
  tx->recv_sdu(tx, sdu, sizeof(sdu), 0);
  for (int size; (size = tx->generate_pdu(tx, pdu, 30)) > 0;) {
    rx->recv_pdu(rx, pdu, size);
    tx->recv_pdu(tx, pdu, size); // dropped
  }
  rx->recv_sdu(rx, sdu, sizeof(sdu), 0); // dropped
  EXPECT_EQ(rx->buffer_status(rx, 100).tx_size, 0);
  EXPECT_EQ(sdu_delivered_count, 1);
  tx->delete_entity(tx);
  rx->delete_entity(rx);
}

int main(int argc, char **argv)
{
  logInit();
  uniqCfg = load_configmodule(argc, argv, CONFIG_ENABLECMDLINEONLY);
  g_log->log_component[RLC].level = OAILOG_TRACE;
  testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
