/* SPDX-License-Identifier: GPL-3.0-only */
/* Ndless additional permission: ../THIRD_PARTY_NOTICES.md */
#include "nrp.h"

#include <string.h>

uint16_t nrp_get_u16(const uint8_t *bytes)
{
    return (uint16_t)(((uint16_t)bytes[0] << 8) | bytes[1]);
}

uint32_t nrp_get_u32(const uint8_t *bytes)
{
    return ((uint32_t)bytes[0] << 24) | ((uint32_t)bytes[1] << 16)
         | ((uint32_t)bytes[2] << 8) | bytes[3];
}

void nrp_put_u16(uint8_t *bytes, uint16_t value)
{
    bytes[0] = (uint8_t)(value >> 8);
    bytes[1] = (uint8_t)value;
}

void nrp_put_u32(uint8_t *bytes, uint32_t value)
{
    bytes[0] = (uint8_t)(value >> 24);
    bytes[1] = (uint8_t)(value >> 16);
    bytes[2] = (uint8_t)(value >> 8);
    bytes[3] = (uint8_t)value;
}

static uint32_t crc_update(uint32_t crc, const uint8_t *bytes, size_t size)
{
    size_t i;
    for (i = 0; i < size; ++i) {
        unsigned bit;
        crc ^= bytes[i];
        for (bit = 0; bit < 8; ++bit)
            crc = (crc >> 1) ^ ((crc & 1u) ? UINT32_C(0xedb88320) : 0u);
    }
    return crc;
}

uint32_t nrp_crc32(const uint8_t *bytes, size_t size)
{
    return crc_update(UINT32_C(0xffffffff), bytes, size) ^ UINT32_C(0xffffffff);
}

static int fragment_valid(uint32_t sequence, uint32_t total_size, uint32_t offset,
                          const uint8_t *payload, size_t payload_size)
{
    if (sequence == 0 || (payload_size != 0 && payload == NULL))
        return NRP_INVALID;
    if (total_size > NRP_MESSAGE_CAPACITY || payload_size > NRP_PAYLOAD_CAPACITY)
        return NRP_NO_SPACE;
    if (offset > total_size || payload_size > total_size - offset)
        return NRP_INVALID;
    if (total_size != 0 && payload_size == 0)
        return NRP_INVALID;
    return NRP_OK;
}

int nrp_encode(uint8_t *destination, size_t capacity, uint8_t type,
               uint32_t sequence, uint32_t total_size, uint32_t offset,
               const uint8_t *payload, size_t payload_size, size_t *encoded_size)
{
    uint32_t crc;
    int result = fragment_valid(sequence, total_size, offset, payload, payload_size);
    if (result != NRP_OK)
        return result;
    if (destination == NULL || encoded_size == NULL)
        return NRP_INVALID;
    if (capacity < NRP_HEADER_SIZE || payload_size > capacity - NRP_HEADER_SIZE)
        return NRP_NO_SPACE;

    destination[0] = 0x4e;
    destination[1] = 0x52;
    destination[2] = 0x50;
    destination[3] = 0x01;
    destination[4] = NRP_VERSION;
    destination[5] = type;
    destination[6] = destination[7] = 0;
    nrp_put_u32(destination + 8, sequence);
    nrp_put_u32(destination + 12, total_size);
    nrp_put_u32(destination + 16, offset);
    nrp_put_u16(destination + 20, (uint16_t)payload_size);
    destination[22] = destination[23] = 0;
    if (payload_size != 0)
        memcpy(destination + NRP_HEADER_SIZE, payload, payload_size);
    crc = crc_update(UINT32_C(0xffffffff), destination, 24);
    crc = crc_update(crc, destination + NRP_HEADER_SIZE, payload_size);
    nrp_put_u32(destination + 24, crc ^ UINT32_C(0xffffffff));
    *encoded_size = NRP_HEADER_SIZE + payload_size;
    return NRP_OK;
}

int nrp_decode(struct nrp_frame *frame, const uint8_t *bytes, size_t size)
{
    struct nrp_frame decoded;
    uint32_t crc;
    int result;
    if (frame == NULL || bytes == NULL || size < NRP_HEADER_SIZE)
        return NRP_INVALID;
    if (size > NRP_FRAME_CAPACITY)
        return NRP_NO_SPACE;
    if (bytes[0] != 0x4e || bytes[1] != 0x52 || bytes[2] != 0x50 || bytes[3] != 0x01)
        return NRP_INVALID;
    if (bytes[4] != NRP_VERSION)
        return NRP_UNSUPPORTED_VERSION;
    if (bytes[6] != 0 || bytes[7] != 0 || bytes[22] != 0 || bytes[23] != 0)
        return NRP_INVALID;
    decoded.type = bytes[5];
    decoded.sequence = nrp_get_u32(bytes + 8);
    decoded.total_size = nrp_get_u32(bytes + 12);
    decoded.offset = nrp_get_u32(bytes + 16);
    decoded.payload_size = nrp_get_u16(bytes + 20);
    decoded.payload = bytes + NRP_HEADER_SIZE;
    if ((size_t)decoded.payload_size != size - NRP_HEADER_SIZE)
        return NRP_INVALID;
    result = fragment_valid(decoded.sequence, decoded.total_size, decoded.offset,
                            decoded.payload, decoded.payload_size);
    if (result != NRP_OK)
        return result;
    crc = crc_update(UINT32_C(0xffffffff), bytes, 24);
    crc = crc_update(crc, decoded.payload, decoded.payload_size);
    if ((crc ^ UINT32_C(0xffffffff)) != nrp_get_u32(bytes + 24))
        return NRP_BAD_CRC;
    *frame = decoded;
    return NRP_OK;
}

void nrp_reassembler_init(struct nrp_reassembler *state, uint8_t *buffer, size_t capacity)
{
    state->buffer = buffer;
    state->capacity = capacity;
    nrp_reassembler_reset(state);
}

void nrp_reassembler_reset(struct nrp_reassembler *state)
{
    state->sequence = 0;
    state->total_size = 0;
    state->received = 0;
    state->type = 0;
    state->active = 0;
}

int nrp_reassemble(struct nrp_reassembler *state, const struct nrp_frame *frame)
{
    int result;
    if (state == NULL || frame == NULL)
        return NRP_INVALID;
    result = fragment_valid(frame->sequence, frame->total_size, frame->offset,
                            frame->payload, frame->payload_size);
    if (result != NRP_OK)
        return result;
    if (frame->total_size > state->capacity)
        return NRP_NO_SPACE;
    if (frame->total_size != 0 && state->buffer == NULL)
        return NRP_INVALID;
    if (state->active) {
        if (frame->sequence != state->sequence || frame->type != state->type
            || frame->total_size != state->total_size || frame->offset != state->received)
            return NRP_OUT_OF_ORDER;
    } else if (frame->offset != 0) {
        return NRP_OUT_OF_ORDER;
    }

    if (frame->payload_size != 0)
        memcpy(state->buffer + frame->offset, frame->payload, frame->payload_size);
    state->sequence = frame->sequence;
    state->type = frame->type;
    state->total_size = frame->total_size;
    state->received = frame->offset + frame->payload_size;
    state->active = state->received != state->total_size;
    return state->active ? NRP_INCOMPLETE : NRP_OK;
}
