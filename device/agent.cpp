// SPDX-License-Identifier: GPL-3.0-only
// Ndless additional permission: ../THIRD_PARTY_NOTICES.md
#include <os.h>
#include <syscall.h>
#include <unistd.h>
#include "ni_status.h"
#include "display.h"
#include "resident.h"
#include "../shared/screen.h"

namespace {

struct Api {
    decltype(&TI_NN_Read) read;
    decltype(&TI_NN_Write) write;
    decltype(&TI_NN_StartService) startService;
    decltype(&TI_NN_StopService) stopService;
    decltype(&TCT_Local_Control_Interrupts) interrupts;
};

struct State {
    Api api;
    uint32_t osIndex;
    uint32_t ndlessRevision;
    uint32_t hardwareSubtype;
    uint32_t startedAt;
    volatile uint32_t sessionCount;
    uint32_t requestCount;
    uint32_t responseCount;
    nremote::Resident resident;
    nremote::Display display;
    uint16_t snapshots[2][NRP_PIXELS];
    uint8_t receiveFrame[NRP_FRAME_CAPACITY];
    uint8_t sendFrame[NRP_FRAME_CAPACITY];
    uint8_t message[NRP_MESSAGE_CAPACITY];
};

const uint32_t readTimeout = 10000;
const int irqMask = 0x80;
const char title[] = "nRemote II Agent";

uint32_t rtcSeconds()
{
    // The SDK's gettimeofday uses this same RTC seconds register.
    return *reinterpret_cast<volatile uint32_t *>(0x90090000);
}

bool resolveApi(Api &api)
{
    if (!_nl_hassyscall(e_TI_NN_Read)
        || !_nl_hassyscall(e_TI_NN_Write)
        || !_nl_hassyscall(e_TI_NN_StartService)
        || !_nl_hassyscall(e_TI_NN_StopService)
        || !_nl_hassyscall(e_TCT_Local_Control_Interrupts)
        || !_nl_hassyscall(e_show_dialog_box2_)
        || !_nl_hassyscall(e__show_msgbox_2b)
        || !_nl_hassyscall(e_ascii2utf16))
        return false;

    // A foreground Ndless program may already be using the global SWI slots.
    api.read = syscall<e_TI_NN_Read | __SYSCALLS_ISVAR, decltype(api.read)>();
    api.write = syscall<e_TI_NN_Write | __SYSCALLS_ISVAR, decltype(api.write)>();
    api.startService = syscall<e_TI_NN_StartService | __SYSCALLS_ISVAR,
                               decltype(api.startService)>();
    api.stopService = syscall<e_TI_NN_StopService | __SYSCALLS_ISVAR,
                              decltype(api.stopService)>();
    api.interrupts = syscall<e_TCT_Local_Control_Interrupts | __SYSCALLS_ISVAR,
                             decltype(api.interrupts)>();
    return true;
}

struct Session {
    State &state;
    nn_ch_t channel;
    uint16_t frameCapacity;
    uint32_t messageCapacity;
    uint32_t nextSequence;
    uint32_t nonce;
    bool hello;
    uint32_t snapshotId;
    uint32_t offset;
    unsigned current;
    bool havePrevious;
};

bool respond(Session &session, uint8_t type, uint32_t sequence,
             const uint8_t *payload, uint32_t size)
{
    State &state = session.state;
    uint32_t offset = 0;
    do {
        uint32_t part = size - offset;
        const uint32_t capacity = session.frameCapacity - NRP_HEADER_SIZE;
        if (part > capacity)
            part = capacity;
        size_t encodedSize = 0;
        if (nrp_encode(state.sendFrame, session.frameCapacity, type, sequence,
                       size, offset, payload ? payload + offset : nullptr,
                       part, &encodedSize) != NRP_OK)
            return false;
        const int16_t status = state.api.write(session.channel, state.sendFrame, encodedSize);
        if (!nremote::niSucceeded(status))
            return false;
        offset += part;
    } while (offset < size);
    ++state.responseCount;
    return true;
}

void protocolError(Session &session, uint32_t sequence, uint16_t code)
{
    if (sequence == 0)
        return;
    uint8_t payload[2];
    nrp_put_u16(payload, code);
    respond(session, NRP_ERROR, sequence, payload, sizeof(payload));
}

bool negotiate(Session &session, const nrp_reassembler &request)
{
    const uint8_t *message = session.state.message;
    if (request.type != NRP_HELLO || request.sequence != 1) {
        protocolError(session, request.sequence, NRP_ERROR_HANDSHAKE);
        return false;
    }
    if (request.total_size != NRP_HELLO_SIZE) {
        protocolError(session, request.sequence, NRP_ERROR_PAYLOAD);
        return false;
    }
    if (message[0] > NRP_VERSION || message[1] < NRP_VERSION) {
        protocolError(session, request.sequence, NRP_ERROR_VERSION);
        return false;
    }
    uint16_t frameCapacity = nrp_get_u16(message + 2);
    uint32_t messageCapacity = nrp_get_u32(message + 4);
    if (frameCapacity < NRP_HEADER_SIZE + NRP_HELLO_REPLY_SIZE
        || messageCapacity < NRP_HELLO_REPLY_SIZE) {
        protocolError(session, request.sequence, NRP_ERROR_PAYLOAD);
        return false;
    }
    if (frameCapacity > NRP_FRAME_CAPACITY)
        frameCapacity = NRP_FRAME_CAPACITY;
    if (messageCapacity > NRP_MESSAGE_CAPACITY)
        messageCapacity = NRP_MESSAGE_CAPACITY;
    session.frameCapacity = frameCapacity;
    session.messageCapacity = messageCapacity;

    uint8_t reply[NRP_HELLO_REPLY_SIZE];
    reply[0] = NRP_VERSION;
    reply[1] = 0;
    nrp_put_u16(reply + 2, frameCapacity);
    nrp_put_u32(reply + 4, messageCapacity);
    for (unsigned i = 0; i < 8; ++i)
        reply[8 + i] = message[8 + i];
    nrp_put_u32(reply + 16, NRP_AGENT_BUILD);
    nrp_put_u32(reply + 20, session.nonce);
    if (!respond(session, NRP_HELLO_REPLY, request.sequence, reply, sizeof(reply)))
        return false;
    session.hello = true;
    return true;
}

bool sendScreen(Session &session, const nrp_reassembler &request)
{
    State &state = session.state;
    const uint32_t id = session.offset ? session.snapshotId : request.sequence;
    const bool packed = request.total_size == NRP_SCREEN_HEADER + 1
                     && state.message[NRP_SCREEN_HEADER] == NRP_SCREEN_PACKED;
    if ((!packed && request.total_size != NRP_SCREEN_HEADER) || nrp_get_u32(state.message) != id
        || nrp_get_u32(state.message + 4) != session.offset) {
        protocolError(session, request.sequence, NRP_ERROR_SEQUENCE);
        return false;
    }
    uint16_t *pixels = state.snapshots[session.current];
    if (!session.offset) {
        auto &guest = state.resident.input.guest;
        // A foreground page flip can otherwise invalidate the sampled base
        // during rotation. Leave encoding and all NI transfers interruptible.
        const int mask = state.api.interrupts(irqMask);
        const bool application = guest.mode == nremote::Guest::Application;
        const bool presented = application && guest.presented;
        if (presented)
            memcpy(pixels, guest.pixels, sizeof(guest.pixels));
        const bool captured = presented || state.display.capture(pixels, application);
        state.api.interrupts(mask);
        if (!captured) {
            protocolError(session, request.sequence, NRP_ERROR_OPERATION);
            return false;
        }
        session.snapshotId = id;
    }
    const uint16_t *previous = session.havePrevious ? state.snapshots[session.current ^ 1] : nullptr;
    const auto encode = packed ? nrp_screen_encode_packed : nrp_screen_encode;
    const size_t size = encode(state.message, session.messageCapacity, id,
                               &session.offset, pixels, previous);
    if (!size || !respond(session, NRP_SCREEN_REPLY, request.sequence, state.message, size))
        return false;
    if (session.offset == NRP_PIXELS) {
        session.offset = 0;
        session.current ^= 1;
        session.havePrevious = true;
    }
    return true;
}

bool replyTo(Session &session, const nrp_reassembler &request)
{
    State &state = session.state;
    switch (request.type) {
    case NRP_DEVICE_INFO: {
        if (request.total_size != 0) {
            protocolError(session, request.sequence, NRP_ERROR_PAYLOAD);
            return false;
        }
        if (session.messageCapacity < NRP_DEVICE_INFO_SIZE) {
            protocolError(session, request.sequence, NRP_ERROR_OPERATION);
            return false;
        }
        uint8_t reply[NRP_DEVICE_INFO_SIZE];
        nrp_put_u32(reply, state.osIndex);
        nrp_put_u32(reply + 4, state.ndlessRevision);
        nrp_put_u32(reply + 8, state.hardwareSubtype);
        nrp_put_u32(reply + 12, state.requestCount);
        nrp_put_u32(reply + 16, state.responseCount);
        nrp_put_u32(reply + 20, rtcSeconds() - state.startedAt);
        nrp_put_u32(reply + 24, NRP_AGENT_BUILD);
        return respond(session, NRP_DEVICE_INFO_REPLY, request.sequence,
                       reply, sizeof(reply));
    }
    case NRP_SCREEN:
        return sendScreen(session, request);
    case NRP_INPUT: {
        auto &input = state.resident.input;
        if (!(request.total_size == 3 && input.apply(state.message[0], nrp_get_u16(state.message + 1)))
            && !(request.total_size == 5 && input.pointer(state.message[0], nrp_get_u16(state.message + 1),
                                                         nrp_get_u16(state.message + 3)))) {
            protocolError(session, request.sequence, NRP_ERROR_PAYLOAD);
            return false;
        }
        return respond(session, NRP_INPUT_ACK, request.sequence, nullptr, 0);
    }
    case NRP_LAUNCH: {
        auto &resident = state.resident;
        const int mask = state.api.interrupts(irqMask);
        const uint8_t status = resident.launch.request(state.message, request.total_size,
            resident.input.guest.mode == nremote::Guest::Application);
        if (request.total_size && status == NRP_LAUNCH_QUEUED) {
            // Dismiss the foreground wait dialog. Only its owner loads the document.
            resident.input.reset();
            resident.input.tapEscape();
        }
        state.api.interrupts(mask);
        return respond(session, NRP_LAUNCH_REPLY, request.sequence, &status, 1);
    }
    case NRP_PING:
        return respond(session, NRP_PONG, request.sequence,
                       state.message, request.total_size);
    case NRP_CLOSE: {
        if (request.total_size != 0) {
            protocolError(session, request.sequence, NRP_ERROR_PAYLOAD);
            return false;
        }
        if (!respond(session, NRP_CLOSE_ACK, request.sequence, nullptr, 0))
            return false;
        uint32_t received = 0;
        const int16_t status = static_cast<int16_t>(state.api.read(
            session.channel, readTimeout, state.receiveFrame, sizeof(state.receiveFrame),
            reinterpret_cast<uint32_t>(&received)));
        if (!nremote::niSucceeded(status) || received != NRP_HEADER_SIZE)
            return false;
        nrp_frame confirm;
        if (nrp_decode(&confirm, state.receiveFrame, received) != NRP_OK
            || confirm.type != NRP_CLOSE_CONFIRM || confirm.sequence != request.sequence
            || confirm.total_size != 0 || confirm.offset != 0 || confirm.payload_size != 0)
            return false;
        return false;
    }
    default:
        protocolError(session, request.sequence,
                      request.type == NRP_HELLO ? NRP_ERROR_HANDSHAKE
                                                : NRP_ERROR_OPERATION);
        return false;
    }
}

void runSession(Session &session)
{
    State &state = session.state;
    nrp_reassembler request;
    nrp_reassembler_init(&request, state.message, sizeof(state.message));
    for (;;) {
        uint32_t received = 0;
        // A foreground document read can block USB until the next input poll.
        const bool application = state.resident.input.guest.mode == nremote::Guest::Application;
        // TI_NN_Read's declaration is unsigned, but its status is signed 16-bit.
        const int16_t status = static_cast<int16_t>(state.api.read(
            session.channel, application ? 60000 : readTimeout, state.receiveFrame, sizeof(state.receiveFrame),
            reinterpret_cast<uint32_t>(&received)));
        if (!nremote::niSucceeded(status) || received == 0 || received > sizeof(state.receiveFrame))
            return;

        nrp_frame frame;
        const int decoded = nrp_decode(&frame, state.receiveFrame, received);
        if (decoded != NRP_OK) {
            if (received >= NRP_HEADER_SIZE
                && state.receiveFrame[0] == 'N' && state.receiveFrame[1] == 'R'
                && state.receiveFrame[2] == 'P' && state.receiveFrame[3] == 1)
                protocolError(session, nrp_get_u32(state.receiveFrame + 8),
                              decoded == NRP_UNSUPPORTED_VERSION
                                  ? NRP_ERROR_VERSION : NRP_ERROR_PAYLOAD);
            return;
        }
        if (frame.sequence != session.nextSequence) {
            protocolError(session, frame.sequence, NRP_ERROR_SEQUENCE);
            return;
        }
        if (!session.hello && (frame.type != NRP_HELLO || frame.offset != 0
                              || frame.total_size != NRP_HELLO_SIZE
                              || frame.payload_size != NRP_HELLO_SIZE)) {
            protocolError(session, frame.sequence, NRP_ERROR_HANDSHAKE);
            return;
        }
        if (received > session.frameCapacity
            || frame.total_size > session.messageCapacity
            || (frame.total_size != 0 && frame.payload_size == 0)) {
            protocolError(session, frame.sequence, NRP_ERROR_PAYLOAD);
            return;
        }
        const int assembled = nrp_reassemble(&request, &frame);
        if (assembled == NRP_INCOMPLETE)
            continue;
        if (assembled != NRP_OK) {
            protocolError(session, frame.sequence, NRP_ERROR_PAYLOAD);
            return;
        }
        ++state.requestCount;
        session.nextSequence = frame.sequence == UINT32_MAX ? 1 : frame.sequence + 1;
        if (session.hello ? !replyTo(session, request) : !negotiate(session, request))
            return;
        nrp_reassembler_reset(&request);
    }
}

void serviceCallback(nn_ch_t channel, void *context)
{
    State &state = *static_cast<State *>(context);
    int mask = state.api.interrupts(irqMask);
    ++state.resident.callbacks;
    const bool ownBuffers = state.resident.accepting && state.resident.callbacks == 1;
    state.api.interrupts(mask);

    if (ownBuffers) {
        ++state.sessionCount;
        Session session{state, channel, NRP_FRAME_CAPACITY, NRP_MESSAGE_CAPACITY, 1,
                        rtcSeconds() ^ (state.sessionCount * 0x9e3779b9u), false, 0, 0, 0, false};
        runSession(session);
        state.resident.input.reset();
    }

    mask = state.api.interrupts(irqMask);
    --state.resident.callbacks;
    state.api.interrupts(mask);
}

bool publish(nremote::Resident &resident)
{
    NUC_FILE *file = nuc_fopen(nremote::locatorPath, "wb");
    if (!file)
        return false;
    resident.identity = {nremote::residentTag, NRP_AGENT_BUILD, reinterpret_cast<uintptr_t>(&resident)};
    const bool written = nuc_fwrite(&resident.identity, sizeof(resident.identity), 1, file) == 1;
    return nuc_fclose(file) == 0 && written;
}

int manageAgent(const Api &api, nremote::Resident &resident)
{
    if (nl_isstartup())
        return 0;
    if (_nl_hassyscall(e__show_msgbox_3b) && _nl_hassyscall(e_TI_DM_newDialog2)) {
        const unsigned choice = show_msgbox_3b(title, "Enable program launch from a trusted PC or browse locally?",
                                               "Remote", "Stop", "Cancel");
        if (choice == 1)
            nremote::launch(resident);
        if (choice != 2)
            return 0;
    } else if (show_msgbox_2b(title, "Remote control is active. Program picker unavailable.",
                              "Keep running", "Stop") != 2) {
        return 0;
    }
    const int mask = api.interrupts(irqMask);
    if (resident.callbacks) {
        api.interrupts(mask);
        show_msgbox(title, "Session busy. Disconnect the PC and reopen this document.");
        return 1;
    }
    resident.accepting = false;
    api.interrupts(mask);
    if (!nremote::niSucceeded(api.stopService(NRP_SERVICE_ID))) {
        resident.accepting = true;
        show_msgbox(title, "Could not stop the USB service.");
        return 1;
    }
    resident.identity.tag = 0;
    remove(nremote::locatorPath);
    show_msgbox(title, "Remote control stopped. Resident memory is reclaimed on restart.");
    return 0;
}

} // namespace

int main()
{
    static State state{};
    if (!is_cx2 || !resolveApi(state.api))
        return 1;
    const int savedMask = state.api.interrupts(0);
    if (auto *running = nremote::findResident()) {
        if (running->identity.build != NRP_AGENT_BUILD) {
            if (!nl_isstartup())
                show_msgbox(title, "Open the running Agent version and choose Stop before switching versions.");
            state.api.interrupts(savedMask);
            return 1;
        }
        const int result = manageAgent(state.api, *running);
        state.api.interrupts(savedMask);
        return result;
    }
    state.osIndex = syscall<e_nl_osid, uint32_t>();
    state.ndlessRevision = nl_ndless_rev();
    state.hardwareSubtype = nl_hwsubtype();
    state.startedAt = rtcSeconds();
    if (!state.display.init() || !state.resident.input.init(state.osIndex) || !publish(state.resident)) {
        state.resident.identity.tag = 0;
        if (!nl_isstartup())
            show_msgbox(title, "Check CX II display, keyboard API and write access to the ndless folder.");
        state.api.interrupts(savedMask);
        return 1;
    }

    const int16_t status = state.api.startService(NRP_SERVICE_ID, &state, serviceCallback);
    if (!nremote::niSucceeded(status)) {
        state.resident.identity.tag = 0;
        remove(nremote::locatorPath);
        if (!nl_isstartup()) {
            char message[96];
            snprintf(message, sizeof(message), "Cannot register service 0x5014 (NI status %d).", status);
            show_msgbox(title, message);
        }
        state.api.interrupts(savedMask);
        return 1;
    }
    nl_set_resident();
    state.resident.accepting = true;
    if (!nl_isstartup() && show_msgbox_2b(title, "Remote control enabled. Allow this PC to launch trusted programs?",
                                         "Remote", "OS only") == 1)
        nremote::launch(state.resident);
    state.api.interrupts(savedMask);
    _exit(0);
}
