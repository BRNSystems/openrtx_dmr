/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef OPMODE_M17_H
#define OPMODE_M17_H

#include "protocols/M17/FrameDecoder.hpp"
#include "protocols/M17/FrameEncoder.hpp"
#include "protocols/M17/Demodulator.hpp"
#include "protocols/M17/Modulator.hpp"
#include "protocols/M17/MetaText.hpp"
#include "protocols/M17/FastCodec.hpp"
#include "protocols/M17/FastShaper.hpp"
#include "protocols/M17/PacketArq.hpp"
#include "protocols/M17/Bundle.hpp"
#include "protocols/M17/SpeedControl.hpp"
#include "protocols/M17/SmsPacket.hpp"
#include "protocols/M17/Bert.hpp"
#include "core/audio_path.h"
#include "core/mesh.h"
#include "OpMode.hpp"
#include "protocols/data/dmr_data.h"
#include "protocols/data/net_pack.h"
#include <array>
#include <memory>

/**
 * Specialisation of the OpMode class for the management of M17 operating mode.
 */
class OpMode_M17 : public OpMode
{
public:

    /**
     * Constructor.
     */
    OpMode_M17();

    /**
     * Destructor.
     */
    ~OpMode_M17();

    /**
     * Enable the operating mode.
     *
     * Application must ensure this function is being called when entering the
     * new operating mode and always before the first call of "update".
     */
    virtual void enable() override;

    /**
     * Disable the operating mode. This function stops the DMA transfers
     * between the baseband, microphone and speakers. It also ensures that
     * the radio, the audio amplifier and the microphone are in OFF state.
     *
     * Application must ensure this function is being called when exiting the
     * current operating mode.
     */
    virtual void disable() override;

    /**
     * Update the internal FSM.
     * Application code has to call this function periodically, to ensure proper
     * functionality.
     *
     * @param status: pointer to the rtxStatus_t structure containing the current
     * RTX status. Internal FSM may change the current value of the opStatus flag.
     * @param newCfg: flag used inform the internal FSM that a new RTX configuration
     * has been applied.
     */
    virtual void update(rtxStatus_t *const status, const bool newCfg) override;

    /**
     * Get the mode identifier corresponding to the OpMode class.
     *
     * @return the corresponding flag from the opmode enum.
     */
    virtual opmode getID() override
    {
        return OPMODE_M17;
    }

    /**
     * Check if RX squelch is open.
     *
     * @return true if RX squelch is open.
     */
    virtual bool rxSquelchOpen() override
    {
        return dataValid;
    }

    /**
     * Get the BERT counters and the last station heard.
     *
     * @param m17: filled.
     */
    void getStatus(struct rtxM17Status *m17) const;

private:

    /**
     * Follow the settings of the radio's modem: change between it and the
     * MCU baseband outside TX, by disabling and enabling the mode again,
     * and set its phase inversions and receive gain.
     *
     * @param status: current RTX status.
     */
    void chipSettings(const rtxStatus_t *const status);

    /**
     * Make room for Codec2, which needs over 50 KB with its thread: free
     * what speech has no use for. Its counterpart is speechEnd().
     *
     * @param tx: speech to send, else to play.
     */
    void speechBegin(const bool tx);

    /**
     * Get back what speechBegin() freed, once the codec is stopped. Does
     * nothing without a speechBegin() before.
     */
    void speechEnd();

    /**
     * Function handling the OFF operating state.
     *
     * @param status: pointer to the rtxStatus_t structure containing the
     * current RTX status.
     */
    void offState(rtxStatus_t *const status);

    /**
     * Function handling the RX operating state.
     *
     * @param status: pointer to the rtxStatus_t structure containing the
     * current RTX status.
     */
    void rxState(rtxStatus_t *const status);

    /**
     * Function handling the TX operating state.
     *
     * @param status: pointer to the rtxStatus_t structure containing the
     * current RTX status.
     */
    void txState(rtxStatus_t *const status);

    /**
     * Give the mesh layer the settings in force and the status to work on.
     *
     * @param status: current RTX status.
     */
    void meshUpdate(rtxStatus_t *const status);

    /**
     * Pass a received text to the mesh layer.
     *
     * @return true if the text was a wrapped mesh frame, handled here.
     */
    bool meshReceive(const char *text);

    /**
     * Get ready to send the packet of a game that waits.
     *
     * @param status: current RTX status.
     * @return true if there is one.
     */
    bool startGame(rtxStatus_t *const status);

    /**
     * Drop what was about to be sent when the radio tuned away by itself
     * (pttLocked): a mesh frame, or an IP packet.
     *
     * @param status: current RTX status.
     */
    void dropPending(rtxStatus_t *const status);

    /**
     * Send the messenger's text as a mesh message.
     *
     * @param status: current RTX status.
     * @return true if the frame is ready to send.
     */
    bool meshSendMessage(rtxStatus_t *const status);

    /// struct mesh_ops, context is the OpMode.
    static int meshOpSend(void *context, const uint8_t *data, size_t length);
    static uint32_t meshOpRandom(void *context);
    static bool meshOpTxAllowed(void *context);
    static void meshOpDeliver(void *context, const struct mesh_frame *frame);

    /**
     * Whether a TX inhibit blocks the packet being sent, or about to be.
     *
     * @param status: current RTX status.
     * @return true if it is not to be sent, or to end now.
     */
    bool packetBlocked(const rtxStatus_t *const status) const;

    /**
     * Prepare the transmission of the messenger's text message.
     *
     * @param status: current RTX status.
     * @return true if the message is ready to send.
     */
    bool startSms(rtxStatus_t *const status);

    /**
     * TX state of a text message, in Packet Mode: one frame per call, the
     * link setup frame, the packet frames, then the end of transmission.
     *
     * @param status: current RTX status.
     */
    void packetTxState(rtxStatus_t *const status);

    /**
     * Get the number of the next packet frame to send.
     *
     * @param index: filled.
     * @param size: bytes of the packet in a frame.
     * @return false after the last one.
     */
    bool nextFrame(size_t &index, const size_t size);

    /**
     * Take a received packet frame.
     *
     * @param type: of the link setup frame.
     * @return true if packet holds a whole packet now.
     */
    bool packetFrameReceived(const M17::streamType_t type);

    /**
     * Get ready to send the packet built, as startSms() did it.
     *
     * @param destination: callsign.
     */
    void startPacket(const char *destination);

    /**
     * End the transmission of a packet, and tell whose it was.
     *
     * @param status: current RTX status.
     * @param result: 0 or a negative errno value.
     */
    void endPacket(rtxStatus_t *const status, const int result);

    /**
     * A whole packet was received: a text message, or an IP packet.
     *
     * @param status: current RTX status.
     * @param src: callsign of the sender.
     * @param dst: callsign it was sent to.
     */
    void packetReceived(rtxStatus_t *const status, const char *src,
                        const char *dst);

    /**
     * Take the next IP packet to send, docs/specs/ip-over-m17.md, and build
     * its M17 packet. One that may not be sent is refused.
     *
     * @param status: current RTX status.
     * @return true if there is one.
     */
    bool takeNet(const rtxStatus_t *const status);

    /**
     * Send another IP packet of the PC in the same transmission, if there is
     * one and the transmission is not too long yet.
     *
     * @return true if packet holds it.
     */
    bool nextNet();

    /**
     * Tell the one who gave the IP packet what became of it, if there is one.
     *
     * @param result: 0 or a negative errno value.
     */
    void netDone(const int result);

    /**
     * Publish a text message just received.
     *
     * @param status: current RTX status.
     * @param src: callsign of the sender.
     * @param dst: callsign it was sent to.
     */
    void smsReceived(rtxStatus_t *const status, const char *src,
                     const char *dst);

    /**
     * Follow the BERT mode and the clearing of its counters.
     *
     * @param status: current RTX status.
     */
    void bertSettings(const rtxStatus_t *const status);

    /**
     * TX state of a BERT transmission: the BERT preamble, then one BERT
     * frame per call while the PTT is pressed, then the end of
     * transmission.
     *
     * @param status: current RTX status.
     */
    void bertTxState(rtxStatus_t *const status);

    /**
     * Take a new reflector command: to send at once, or as the destination
     * of the next transmission. The first command seen after enable() is
     * not new.
     *
     * @param status: current RTX status.
     */
    void commandSettings(const rtxStatus_t *const status);

    /**
     * TX state of a command sent at once: one frame per call, the LSF, the
     * stream frames, silent, then the end of transmission.
     *
     * @param status: current RTX status.
     */
    void commandTxState(rtxStatus_t *const status);

    /**
     * Whether a text message must wait for the channel: it is busy, by an
     * M17 lock or the RSSI over the squelch, and the longest wait set has
     * not passed since the message was requested.
     *
     * @param status: current RTX status.
     * @param lock: the demodulator is locked.
     * @return true to wait.
     */
    bool waitForChannel(const rtxStatus_t *const status, const bool lock);

    /**
     * Compare two callsigns in plain text form.
     * The comparison does not take into account the country prefixes (strips
     * the '/' and whatever is in front from all callsigns). It does take into
     * account the dash and whatever is after it. In case the incoming callsign
     * is "ALL" the function returns true.
     *
     * \param localCs plain text callsign from the user
     * \param incomingCs plain text destination callsign
     * \return true if local an incoming callsigns match.
     */
    bool compareCallsigns(const std::string& localCs, const std::string& incomingCs);

    /**
     * Who gave the IP packet being sent.
     */
    enum class NetSource : uint8_t {
        NONE,   ///< Nobody: none is sent
        HOST,   ///< A PC, through the host link
        BRIDGE, ///< A PC, through USB Network
        FILE,   ///< The file transfer
        TOOLS,  ///< The network tools
    };

    // GPS update interval in superframes. Each superframe is 6 LICH frames
    // (~240 ms), so 25 superframes ≈ 6 seconds.
    static constexpr uint16_t GPS_UPDATE_TICKS = 25;

    bool startRx;                      ///< Flag for RX management.
    bool startTx;                      ///< Flag for TX management.
    bool txFromFile;                   ///< TX sends a recording, no mic.
    bool locked;                       ///< Demodulator locked on data stream.
    bool dataValid;                    ///< Demodulated data is valid
    bool extendedCall;                 ///< Extended callsign data received
    bool invertTxPhase;                ///< TX signal phase inversion setting.
    bool invertRxPhase;                ///< RX signal phase inversion setting.
    #ifdef CONFIG_CHIP_MODEM
    bool chipPath;                     ///< Through the radio's modem.
    #endif
    pathId rxAudioPath;                ///< Audio path ID for RX
    pathId txAudioPath;                ///< Audio path ID for TX
    M17::Modulator    modulator;    ///< M17 modulator.
    M17::Demodulator  demodulator;  ///< M17 demodulator.
    M17::FrameDecoder decoder;      ///< M17 frame decoder
    M17::FrameEncoder encoder;      ///< M17 frame encoder
    uint16_t gpsTimer;                 ///< GPS data transmission interval timer
    M17::MetaText metaText;            ///< M17 metatext accumulator
    M17::SmsPacket sms;                ///< Text messages
    std::unique_ptr<M17::Packet> packet; ///< Sent or received, while enabled
    M17::Callsign packetDest;          ///< Of the packet sent; empty: all
    size_t packetFrame;                ///< Next packet frame to send
    bool packetTx;                     ///< Sending a packet
    bool ownScreenTx;                  ///< ... of a screen that blocks the PTT

    /**
     * Speech whose codec has the memory, see speechBegin().
     */
    enum class Speech : uint8_t {
        NONE,
        RX,
        TX,
    };
    Speech speech;
    #ifdef CONFIG_M17_IP
    std::unique_ptr<struct dmrDataPacket> net; ///< IP packet, while enabled
    NetSource netSource;               ///< Whose IP packet is sent
    bool netReady;                     ///< packet holds one to send

    /**
     * What a transmission of confirmed frames sends.
     */
    enum class ArqTx : uint8_t {
        NONE,   ///< It is not one
        DATA,   ///< Frames of a packet
        ANSWER, ///< Our answer to one received
    };

    /**
     * Confirmed packets, docs/specs/ip-over-m17.md.
     */
    struct ArqLink {
        M17::ArqSender sender;
        M17::ArqReceiver receiver;
        M17::LongPacket sent;     ///< Packet of the sender
        M17::LongPacket received; ///< Packet of the receiver
        M17::PacketChunk chunk; ///< Frame received
        std::array<uint8_t, NET_PACK_MAX> packed; ///< Shorter IP packet
        M17::ArqInfo answer;    ///< Answer to send
        long long answerAt;     ///< When it goes out
        long long unpackAt;     ///< When the next of a bundle is handed over
        size_t unpackPos;       ///< Its place in the packet received
        M17::SpeedControl control; ///< Speeds of the setting Auto
        uint32_t dst;           ///< DMR ID the packet sent is for
        uint8_t speed;          ///< enum m17Speed of the packet sent
        uint8_t total;          ///< Its frames
        bool receiving;         ///< The transmission heard is confirmed
        bool unpacking;         ///< The packet received is a bundle
    };

    /**
     * A link setup frame of a packet transmission was received: see whether
     * its frames are confirmed, or whether it is an answer.
     *
     * @param lsf: the frame.
     */
    void arqSetup(M17::LinkSetupFrame &lsf);

    /**
     * Take a frame of a confirmed packet.
     *
     * @param type: of the link setup frame.
     * @return true if it completes the packet, then copied to packet.
     */
    bool arqFrame(const M17::streamType_t type);

    /**
     * Take the answer to a confirmed packet to one of our IDs.
     *
     * @return true if arq->answer is to be sent.
     */
    bool takeAnswer();

    /**
     * Send answers and lost frames when it is time, and end packets.
     *
     * @param status: current RTX status.
     * @param lock: a transmission is being received.
     * @return true if there is something to send now.
     */
    bool arqPoll(const rtxStatus_t *const status, const bool lock);

    /**
     * Build the M17 packet of the IP packet in net, a shorter one if the
     * setting UDP compress allows.
     *
     * @return false if it is too long.
     */
    bool buildNet();

    /**
     * Choose the speed of the packet about to be sent.
     *
     * @param setting: enum m17Speed.
     * @return the speed.
     */
    uint8_t netSpeed(const uint8_t setting);

    /**
     * Handle the end of a confirmed packet. With the setting Auto one that
     * failed is sent again at a slower speed.
     *
     * @param setting: enum m17Speed.
     * @param result: 0 or a negative errno value.
     */
    void arqEnded(const uint8_t setting, const int result);

    /**
     * Put the packet to be confirmed in place, with more of the PC for the
     * same radio.
     */
    void arqFill();

    /**
     * Hand the next packet of a bundle received over.
     */
    void arqUnpack();

    /**
     * Hand a received IP packet over to those who want it.
     *
     * @param protocol: kind of M17 packet it came as.
     * @param data: data of that packet.
     * @param len: its length.
     */
    void netReceived(const M17::PacketProtocol protocol, const uint8_t *data,
                     const size_t len);

    /**
     * Begin a transmission of the kind in arqTx.
     *
     * @param speed: enum m17Speed of its frames.
     * @param automatic: chosen by netSpeed(), with the setting Auto.
     * @return the block for its link setup frame.
     */
    const M17::ArqInfo &arqStart(const uint8_t speed,
                                 const bool automatic);

    std::unique_ptr<ArqLink> arq;      ///< While enabled
    ArqTx arqTx;                       ///< Kind of the transmission
    bool arqAgain;                     ///< A failed packet is sent slower
    #endif
    #ifdef CONFIG_M17_FAST
    /**
     * What fast packet frames need, docs/specs/m17-fast.md.
     */
    struct FastLink {
        M17::FastCodec codec;
        M17::FastShaper shaper;
        M17::PacketChunk chunk;
        std::array<int8_t, M17::FastFormat::MAX_SYMBOLS> levels;
        std::array<float, M17::FastFormat::MAX_SYMBOLS> symbols;
        std::array<int16_t, M17::FastShaper::FRAME_SAMPLES> baseband;
    };

    /**
     * @param type: of a link setup frame.
     * @return the format of its fast packet frames, nullptr if not fast.
     */
    static const M17::FastFormat *fastFormat(const M17::streamType_t type);

    /**
     * Choose the format of the packet about to be sent, and get ready for it.
     *
     * @param speed: enum m17Speed wanted.
     */
    void startFast(const uint8_t speed);

    /**
     * Take a received fast packet frame out of the baseband.
     *
     * @param format: its format.
     * @param chunk: filled with what it carries.
     * @param corrected: filled with the bits corrected, in thousandths.
     * @return false if there was no frame.
     */
    bool fastFrame(const M17::FastFormat &format, M17::PacketChunk &chunk,
                   uint32_t &corrected);

    std::unique_ptr<FastLink> fast;    ///< While enabled
    const M17::FastFormat *fastTx;     ///< Of the packet sent; nullptr: M17
    size_t framesSent;                 ///< Packet frames of this transmission
    #endif
    std::unique_ptr<struct mesh> mesh; ///< Mesh messages, while enabled
    rtxStatus_t *meshStatus;           ///< Status the mesh callbacks work on
    char meshTxText[MESH_WRAP_SIZE];   ///< Wrapped mesh frame to send
    bool meshTxPending;                ///< meshTxText is the next message
    bool meshOwn;                      ///< It is a text of the user
    char lastHeard[10];                ///< Source of the last valid LSF
    #ifdef CONFIG_M17_BERT
    M17::Bert bert;                    ///< BERT pattern and counters
    uint8_t bertMode;                  ///< enum m17BertMode followed
    uint8_t bertGen;                   ///< m17BertGen followed
    bool bertTx;                       ///< Sending BERT frames
    #endif
    #ifdef CONFIG_M17_DEST
    char nextDest[10];                 ///< For the next PTT, "": none
    char commandDest[10];              ///< Of the command sent at once
    int16_t commandGen;                ///< m17CommandGen followed, -1: none
    uint8_t commandFrames;             ///< Stream frames left to send
    bool commandPending;               ///< A command to send at once
    bool commandTx;                    ///< Sending it
    #endif
    #ifdef CONFIG_M17_BUSY_WAIT
    long long waitStart;               ///< Message waiting since, 0: not
    #endif
};

#endif /* OPMODE_M17_H */
