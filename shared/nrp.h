/* SPDX-License-Identifier: GPL-3.0-only */
/* Ndless additional permission: ../THIRD_PARTY_NOTICES.md */
#ifndef NREMOTE_NRP_H
#define NREMOTE_NRP_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define NRP_VERSION 1u
#define NRP_HEADER_SIZE 28u
#define NRP_FRAME_CAPACITY 240u
#define NRP_PAYLOAD_CAPACITY (NRP_FRAME_CAPACITY - NRP_HEADER_SIZE)
#define NRP_MESSAGE_CAPACITY 4096u
#define NRP_SERVICE_ID 0x5014u
#define NRP_AGENT_BUILD 0x00040008u
#define NRP_LAUNCH_BUILD 0x00040006u
#define NRP_PACKED_SCREEN_BUILD 0x00040003u
#define NRP_POINTER_BUILD 0x00040002u
#define NRP_REMOTE_BUILD 0x00040000u
#define NRP_HELLO_SIZE 16u
#define NRP_HELLO_REPLY_SIZE 24u
#define NRP_DEVICE_INFO_SIZE 28u

enum nrp_type {
    NRP_HELLO = 1,
    NRP_HELLO_REPLY = 2,
    NRP_DEVICE_INFO = 3,
    NRP_DEVICE_INFO_REPLY = 4,
    NRP_PING = 5,
    NRP_PONG = 6,
    NRP_CLOSE = 7,
    NRP_CLOSE_ACK = 8,
    NRP_CLOSE_CONFIRM = 9,
    NRP_SCREEN = 10,
    NRP_SCREEN_REPLY = 11,
    NRP_INPUT = 12,
    NRP_INPUT_ACK = 13,
    NRP_LAUNCH = 14,
    NRP_LAUNCH_REPLY = 15,
    NRP_ERROR = 255
};

enum nrp_launch_status {
    NRP_LAUNCH_CLOSED,
    NRP_LAUNCH_READY,
    NRP_LAUNCH_QUEUED,
    NRP_LAUNCH_RUNNING,
    NRP_LAUNCH_BUSY,
    NRP_LAUNCH_INVALID
};

enum nrp_result {
    NRP_OK = 0,
    NRP_INCOMPLETE = 1,
    NRP_INVALID = -1,
    NRP_UNSUPPORTED_VERSION = -2,
    NRP_BAD_CRC = -3,
    NRP_NO_SPACE = -4,
    NRP_OUT_OF_ORDER = -5
};

enum nrp_error {
    NRP_ERROR_VERSION = 1,
    NRP_ERROR_PAYLOAD = 2,
    NRP_ERROR_HANDSHAKE = 3,
    NRP_ERROR_BUSY = 4,
    NRP_ERROR_OPERATION = 5,
    NRP_ERROR_SEQUENCE = 6
};

/* Integers on the wire are big-endian. CRC-32/ISO-HDLC covers bytes 0..23
 * followed by the payload; bytes 24..27 store the CRC. */
struct nrp_frame {
    uint8_t type;
    uint32_t sequence;
    uint32_t total_size;
    uint32_t offset;
    const uint8_t *payload;
    uint16_t payload_size;
};

struct nrp_reassembler {
    uint8_t *buffer;
    size_t capacity;
    uint32_t sequence;
    uint32_t total_size;
    uint32_t received;
    uint8_t type;
    uint8_t active;
};

static inline int nrp_supports_pointer(uint32_t build, uint32_t os_id)
{
    return build >= NRP_POINTER_BUILD && os_id >= 47 && os_id <= 49;
}

uint16_t nrp_get_u16(const uint8_t *bytes);
uint32_t nrp_get_u32(const uint8_t *bytes);
void nrp_put_u16(uint8_t *bytes, uint16_t value);
void nrp_put_u32(uint8_t *bytes, uint32_t value);
uint32_t nrp_crc32(const uint8_t *bytes, size_t size);

int nrp_encode(uint8_t *destination, size_t capacity, uint8_t type,
               uint32_t sequence, uint32_t total_size, uint32_t offset,
               const uint8_t *payload, size_t payload_size, size_t *encoded_size);
int nrp_decode(struct nrp_frame *frame, const uint8_t *bytes, size_t size);
void nrp_reassembler_init(struct nrp_reassembler *state, uint8_t *buffer, size_t capacity);
void nrp_reassembler_reset(struct nrp_reassembler *state);
/* Each message occupies consecutive fragments on the ordered transport.
 * NRP_OK leaves its complete payload and metadata available in state. */
int nrp_reassemble(struct nrp_reassembler *state, const struct nrp_frame *frame);

#ifdef __cplusplus
}
#endif
#endif
