/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef RTX_H
#define RTX_H

#include "core/datatypes.h"
#include "protocols/data/sms_history.h"
#include <stdint.h>
#include "core/cps.h"
#include "interfaces/platform.h"
#include "core/aprs_stations.h"
#include <pthread.h>
#ifdef CONFIG_BAND_SCOPE
#include "core/scope.h"
#endif

#ifdef __cplusplus
extern "C" {
#endif

struct aprsBeaconStatus; // core/aprs_beacon.h, which includes this file

enum sms_tx_request
{
    SMS_TX_REQUEST_NONE = 0,
    SMS_TX_REQUEST_RTTY,
    SMS_TX_REQUEST_POCSAG,
    SMS_TX_REQUEST_APRS,
    SMS_TX_REQUEST_CW,
    SMS_TX_REQUEST_DMR,
    SMS_TX_REQUEST_HELL,
    SMS_TX_REQUEST_DTMF,
    SMS_TX_REQUEST_M17,
    SMS_TX_REQUEST_DMR_POSITION, ///< GPS position, DMR LRRP report.
    SMS_TX_REQUEST_DMR_CALL_ALERT, ///< DMR call alert to the contact.
    SMS_TX_REQUEST_DMR_RADIO_CHECK, ///< DMR radio check of the contact.
    SMS_TX_REQUEST_DMR_EMERGENCY,  ///< DMR: send or end the emergency.
    SMS_TX_REQUEST_M17_MESH,     ///< Mesh message over M17, core/mesh.h.
    SMS_TX_REQUEST_SSTV,         ///< Picture of sstvImage_queue() over SSTV.
    SMS_TX_REQUEST_DMR_WAKE,     ///< DMR: wake the repeater up, if quiet.
    SMS_TX_REQUEST_SELCALL,      ///< 5-tone ID of the station called.
    SMS_TX_REQUEST_CANCEL,       ///< None: forget one that was not begun with.
};

typedef struct
{
    uint8_t opMode;         /**< Operating mode (FM, DMR, ...) */

    uint8_t bandwidth  : 2, /**< Channel bandwidth             */
            txDisable  : 1, /**< Disable TX operation          */
            scan       : 1, /**< Scan enabled                  */
            opStatus   : 2, /**< Operating status (OFF, ...)   */
            rxActivity : 1, /**< The OpMode hears its mode     */
            uiTxDisable : 1; /**< Not on a main screen, or locked    */
    uint8_t sqlHyst    : 2, /**< Squelch hysteresis, dB - 1    */
            fmTxMcu    : 1, /**< FM TX audio through the MCU   */
            ledsOff    : 1, /**< Blackout: keep the LEDs dark  */
            rxSave     : 1, /**< Sleep while it is quiet       */
            txRepliesOnly : 1, /**< Standby: send only answers */
            pttLocked  : 1, /**< Not the user's channel: no PTT,
                              *   nothing sent but smsTxRequest */
            _padding2  : 1; /**< Padding to 8 bits             */
#ifdef CONFIG_NOISE_SQUELCH
    uint8_t sqlMode    : 2, /**< enum sqlMode                  */
            noiseSql   : 5, /**< Noise squelch level           */
            _padding3  : 1; /**< Padding to 8 bits             */
#endif

    uint8_t pttInMenus : 1, /**< uiTxDisable is not for the PTT   */
            ownInMenus : 1, /**< ... nor for what needs no PTT    */
            txOwnOnly  : 1, /**< Standby: all but the PTT may send */
            aprsAway   : 1, /**< The rtx thread is on the APRS frequency,
                              *   for a beacon: never in a configuration */
            txHeld     : 1, /**< Just powered on: the PTT key only */
            rxAllAway  : 1, /**< Setting rx_all: a mode found is received,
                              *   not that of the channel. Nothing is sent */
            aprs4800   : 1, /**< APRS mode sends baseband, not tones */
            _padding4  : 1; /**< Padding to 8 bits             */
    uint8_t rxAllHome;      /**< Setting rx_all in use: the mode of the
                              *   channel, enum opmode; or 0. Set by the rtx
                              *   thread only */

    freq_t rxFrequency;     /**< RX frequency, in Hz           */
    freq_t txFrequency;     /**< TX frequency, in Hz           */

    uint32_t txPower;       /**< TX power, in mW               */
    uint16_t rxSaveMs;      /**< Sleep between two looks, ms   */
    uint8_t txPowerLevel;   /**< Master RF power level         */
    uint16_t txPowerCustom; /**< Custom 12-bit APC DAC setting  */
    int8_t   txLowTrim;     /**< APC added below 50 mW         */
    uint8_t  sqlLevel;      /**< Squelch opening level         */
#ifdef CONFIG_RSSI_CAL
    int8_t   sqlDbm;        /**< Squelch opening level, dBm    */
    int8_t   rssiOffsetVhf; /**< RSSI correction, VHF, dB      */
    int8_t   rssiOffsetUhf; /**< RSSI correction, UHF, dB      */
#endif

    uint16_t rxToneEn   : 1,  /**< RX CTC/DCS tone enable          */
             rxToneType : 2,  /**< RX tone type, enum toneType     */
             rxTone     : 13; /**< RX CTCSS tone (0.1 Hz) or DCS code */

    uint16_t txToneEn   : 1,  /**< TX CTC/DCS tone enable          */
             txToneType : 2,  /**< TX tone type, enum toneType     */
             txTone     : 13; /**< TX CTCSS tone (0.1 Hz) or DCS code */

    bool     toneEn;
#ifdef CONFIG_TONE_TAIL
    uint16_t toneTailMs     : 15, /**< FM TX tone tail in ms, 0: none  */
             toneTailNoCode : 1;  /**< DCS tail without turn-off code */
    uint8_t  toneTailTurn;        /**< Degrees a CTCSS tail is turned by */
#endif
#ifdef CONFIG_ROGER_BEEP
    uint8_t  rogerBeep;     /**< FM roger beep, enum rogerBeep  */
#endif
#ifdef CONFIG_TONE_SEARCH
    uint8_t  toneSearchKind; /**< enum toneSearchKind            */
#endif
#ifdef CONFIG_SELCALL
    char     selcallId[5];  /**< FM 5-tone ID, digits, no NUL   */
    uint8_t  selcallStd  : 2, /**< enum selcallStd              */
             selcallWhen : 2, /**< enum selcallWhen             */
             selcallRx   : 1, /**< Show the ID of callers       */
             fmDataId    : 2, /**< enum fmDataId                */
             _reservedSc : 1;
    char     mdcId[4];      /**< Own MDC1200 ID, digits, no NUL */
    uint8_t  mdcTx    : 2,  /**< enum mdcTxWhen                */
             mdcDelay : 2,  /**< enum mdcDelay                 */
             _reservedMd : 4;
    char     fmRxId[12];      /**< ID of the caller, "" for none */
#endif
#ifdef CONFIG_FM_ADMIT
    uint8_t  fmTxRefused : 1, /**< FM: PTT held on a busy channel */
             _reservedFa : 7;
#endif
#ifdef CONFIG_FM_MIC_GAIN
    int8_t   fmMicGain;     /**< FM microphone gain, dB        */
#endif
#ifdef CONFIG_FREQ_TRIM
    int8_t   freqTrim;      /**< Oscillator trim, 0.1 ppm      */
#endif
#ifdef CONFIG_TX_FREQ_SHIFT
    int16_t  dmrTxShift;    /**< DMR TX shift, Hz              */
    int16_t  pocsagTxShift; /**< POCSAG TX shift, Hz           */
#endif
    bool     cwCarrierKeying;            /**< CW PA keyed, set by CW mode */
    bool     pulsePaHold;                /**< OOK/CW: PA on, key APC only */

    uint8_t smsTxRequest;                /**< rtx_requestSmsTx() request  */
    uint8_t smsTxTag;                    /**< Message to follow, 0: none  */
    uint8_t smsDeliveryTag;              /**< Message followed last       */
    uint8_t smsDelivery;                 /**< What became of it, enum sms_delivery */
    uint32_t smsTxGeneration;            /**< Increments when one-shot TX ends */
    uint32_t smsRxGeneration;            /**< Increments on each received SMS */
    uint32_t smsRxSource;                /**< Sender ID or RIC when known     */
    uint32_t smsRxDestination;           /**< Received RTTY ID or RIC         */
    uint8_t smsRxTransport;              /**< enum sms_transport              */
    char smsRxText[SMS_HISTORY_TEXT_SIZE];/**< Most recently received SMS      */
    char smsRxSourceCall[10];            /**< APRS message source callsign     */
    char smsRxDestinationCall[10];       /**< APRS message addressee           */
#ifdef CONFIG_APRS
    struct aprs_station aprsHeard;       /**< Last APRS station heard          */
    uint32_t aprsHeardGeneration;        /**< Increments on each station heard */
#endif

    uint8_t  can      : 4,  /**< M17 Channel Access Number     */
             canRxEn  : 1,  /**< M17 Check CAN on RX           */
             _unused  : 3;

    char     source_address[10];       /**< Own callsign, M17, D-STAR  */
    char     destination_address[10];  /**< Called one, M17, D-STAR    */
    bool     invertRxPhase;            /**< M17 RX phase inversion     */
    bool     lsfOk;                    /**  M17 LSF is valid           */
    char     M17_dst[10];              /**  M17 LSF destination        */
    char     M17_src[10];              /**  M17 LSF source             */
    char     M17_link[10];             /**  M17 LSF traffic originator */
    char     M17_refl[10];             /**  M17 LSF reflector module   */
    char     M17_meta_text[53];        /**< M17 Meta Text              */
#ifdef CONFIG_DMR
    uint32_t dmrOwnId;                 /**< DMR own ID                 */
    uint32_t dmrDstId;                 /**< DMR TX talkgroup or ID     */
    uint32_t dmrRxSrc;                 /**< DMR received source ID     */
    uint32_t dmrRxDst;                 /**< DMR received destination   */
    const uint32_t *dmrRxGroup;        /**< DMR RX group talkgroups    */
    uint8_t  dmrRxGroupSize;           /**< DMR RX group entries       */
    uint8_t  dmrTgFilter  : 2,         /**< DMR received call filter   */
             dmrCcAny     : 1,         /**< DMR receive any CC         */
             dmrRxCc      : 4,         /**< DMR received colour code   */
             dmrRxPrivate : 1;          /**< Received call is private   */
    uint8_t  dmrMicGain   : 7,         /**< DMR mic gain, 3 dB steps   */
             dmrAnySlot   : 1;         /**< DMR receive either timeslot */
    uint8_t  dmrColorCode : 4,         /**< DMR colour code            */
             dmrTimeslot  : 2,         /**< DMR timeslot, 1 or 2       */
             dmrPrivate   : 1,         /**< DMR TX is a private call   */
             dmrRxActive  : 1;         /**< DMR call being received    */
    uint8_t  dmrAliasTx   : 1,         /**< DMR send the talker alias  */
             dmrCheckReply : 1,        /**< DMR answer a radio check   */
             dmrAlertAck  : 1,         /**< DMR acknowledge a call alert */
             dmrEmergencyMode : 2,     /**< enum dmrEmergency          */
             dmrCcFinder  : 1,         /**< DMR colour code finder     */
             dmrRxEmergency : 1,       /**< Received call is emergency */
             dmrEmergencyOn : 1;       /**< Our emergency is on        */
    uint8_t  dmrSeenCc    : 4,         /**< Colour code of the signal  */
             dmrSeenCcValid : 1,       /**< ... heard just now         */
             dmrDataAck   : 1,         /**< DMR answer confirmed data  */
             dmrUdpCompress : 2,       /**< enum dmrUdpCompress        */
             dmrRxPosition : 1;        /**< The talker's is below      */
    int32_t  dmrRxLatitude;            /**< 1e-6 degrees               */
    int32_t  dmrRxLongitude;           /**< 1e-6 degrees               */
    uint32_t dmrCallId;                /**< Whom PTT calls now         */
    uint8_t  dmrCallPrivate : 1,       /**< ... as a private call      */
             dmrCallKind : 2,          /**< enum dmrTargetKind         */
             dmrQuick    : 1,          /**< dmrDstId was typed in      */
             dmrTones    : 2,          /**< enum dmrTones              */
             dmrAdmit    : 2;          /**< enum dmrAdmit              */
    uint8_t  dmrReply    : 5,          /**< enum dmrReplyTime          */
             dmrPreamble : 3;          /**< dmrSignal_preambles()      */
    char     dmrRxAlias[32];           /**< Talker alias of the call   */
#endif
#ifdef CONFIG_YSF
    char     ysfRxSrc[11];             /**< YSF received source        */
    char     ysfRxDst[11];             /**< YSF received destination   */
    char     ysfRxVia[11];             /**< Repeater or VoIP station   */
    uint8_t  ysfRxDgId : 7,            /**< YSF received DG-ID         */
             ysfRxActive : 1;          /**< YSF call being received    */
#endif
#ifdef CONFIG_NXDN
    uint16_t nxdnOwnId;                /**< NXDN unit ID, 0: none      */
    uint16_t nxdnDstId;                /**< NXDN unit or group to call */
    uint16_t nxdnRxSrc;                /**< NXDN received source       */
    uint16_t nxdnRxDst;                /**< NXDN received destination  */
    uint8_t  nxdnRan     : 6,          /**< RAN sent                   */
             nxdnRate    : 1,          /**< 1: 9600 bit/s              */
             nxdnPrivate : 1;          /**< nxdnDstId is a unit        */
    uint8_t  nxdnRanWanted : 6,        /**< RAN received, 0: any       */
             nxdnRxActive : 1,         /**< NXDN call being received   */
             nxdnRxEmergency : 1;      /**< It is an emergency call    */
    uint8_t  nxdnRxRan   : 6,          /**< Its RAN                    */
             nxdnRxCipher : 2;         /**< Its NXDN::Cipher           */
    uint8_t  nxdnRxType  : 3,          /**< Its NXDN::CallType         */
             nxdnRxFullRate : 1,       /**< Its voice is not decoded   */
             _nxdnUnused : 4;
#endif
#ifdef CONFIG_DSTAR
    char     dstarRxMy[9];             /**< D-STAR caller, "": unknown */
    char     dstarRxSuffix[5];         /**< Text after its callsign    */
    char     dstarRxUr[9];             /**< Called station             */
    char     dstarRxVia[9];            /**< Repeater, "": none         */
    char     dstarRxText[21];          /**< Message sent along         */
    uint8_t  dstarRxActive : 1,        /**< Call being received        */
             dstarRxUrgent : 1,        /**< It is an urgent one        */
             dstarRxData   : 1,        /**< It carries data, no voice  */
             _dstarUnused  : 5;
#endif
#ifdef CONFIG_P25
    uint32_t p25RxSrc;                 /**< P25 caller, 0: unknown     */
    uint32_t p25RxDst;                 /**< Talkgroup or radio called  */
    uint16_t p25RxNac;                 /**< Network access code        */
    uint8_t  p25RxAlgorithm;           /**< Encryption, 0x80: none, 0:
                                            unknown                    */
    uint8_t  p25RxActive     : 1,      /**< Call being received        */
             p25RxIndividual : 1,      /**< To one radio, not a group  */
             p25RxEmergency  : 1,      /**< Emergency call             */
             _p25Unused      : 5;
#endif
#ifdef CONFIG_RTTY
    char rttyRxText[53];             /**< Received RTTY text             */
    uint8_t rttySmsSent;             /**< Counts the RTTY SMS sent       */
#endif
#ifdef CONFIG_POCSAG
    char pocsagRxText[41];            /**< Received POCSAG page          */
#endif
#ifdef CONFIG_CW
    char cwRxText[53];                /**< Decoded CW text               */
#endif
#ifdef CONFIG_BAND_SCOPE
    const struct scopeSweep *scopeSweep; /**< Last full sweep, rtx owned  */
    uint8_t  scopeStep   : 3,          /**< Bin step index, core/scope.h */
             scopeBins   : 2,          /**< Bin count index              */
             scopeListen : 1,          /**< Listen on rxFrequency        */
             scopeWrap   : 1,          /**< Wrap to the other band       */
             scopeKeep   : 1;          /**< Keep 1st RSSI after retune   */
    uint8_t  scopeSettle : 2,          /**< Settle index, core/scope.h   */
             _scopeUnused: 6;
#endif
#ifdef CONFIG_DEVIATION_SETTINGS
    uint16_t m17DeviationHz;          /**< M17 outer deviation, Hz       */
    uint16_t ysfDeviationHz;          /**< YSF outer deviation, Hz       */
    uint16_t dmrDeviationHz;          /**< DMR outer deviation, Hz       */
#endif
#ifdef CONFIG_CHIP_MODEM
    uint8_t  chipPath     : 1,        /**< M17/YSF through the modem     */
             chipRxInvVhf : 1,        /**< Invert modem RX on VHF        */
             chipRxInvUhf : 1,        /**< Invert modem RX on UHF        */
             chipTxInvert : 1,        /**< Invert symbols to the modem   */
             chipRxGain   : 3,        /**< Modem RX gain, 1 - 7          */
             _chipUnused  : 1;
    uint8_t  chipIdle     : 2,        /**< Idle symbols, enum chipIdle   */
             chipDibits   : 2,        /**< Symbol bits, enum chipDibits  */
             chipTimeout  : 2,        /**< Stall time, enum chipTimeout  */
             _chipUnused2 : 2;
#endif
#ifdef CONFIG_M17_BERT
    uint8_t  m17BertMode;             /**< enum m17BertMode              */
    uint8_t  m17BertGen;              /**< Changed: clear the counters   */
#endif
#ifdef CONFIG_M17_DEST
    char     m17Command[10];          /**< Destination of a command      */
    uint8_t  m17CommandGen;           /**< Changed: a new command        */
    uint8_t  m17CommandNow    : 1,    /**< Send it at once, enum m17CmdSend */
             m17CommandLength : 2,    /**< enum m17CmdLength             */
             _m17Unused       : 5;
#endif
#ifdef CONFIG_M17_BUSY_WAIT
    uint8_t  m17BusyWait;             /**< enum m17BusyWait              */
#endif
#ifdef CONFIG_M17_FAST
    uint8_t  m17Speed    : 3,         /**< enum m17Speed, of IP packets  */
             m17Preamble : 2,         /**< enum m17Preamble, of packets  */
             _m17FastUnused : 3;
#endif
}
rtxStatus_t;

/*
 * What keeps the radio from transmitting depends on what starts it. The PTT of
 * the key, the headset, the PC and the VOX is one thing: rtx_txDisabled().
 * All else the radio sends by itself or for somebody, a message, a beacon, an
 * answer: rtx_ownTxDisabled(). See docs/specs/tx-everywhere.md. Nothing gets
 * past txDisable.
 */

/**
 * Whether the PTT may not transmit.
 *
 * @param status: current RTX status.
 * @return true when a transmission by PTT is disabled.
 */
static inline bool rtx_txDisabled(const rtxStatus_t *status)
{
    return (status->txDisable != 0) || (status->txRepliesOnly != 0)
        || (status->txOwnOnly != 0) || (status->rxAllAway != 0)
        || ((status->uiTxDisable != 0) && (status->pttInMenus == 0));
}

/**
 * Whether the VOX may not transmit. It is the PTT of somebody who speaks, but
 * also of any noise: held after power-on, core/safe_start.h.
 *
 * @param status: current RTX status.
 * @return true when a transmission by VOX is disabled.
 */
static inline bool rtx_voxDisabled(const rtxStatus_t *status)
{
    return (status->txHeld != 0) || rtx_txDisabled(status);
}

/**
 * Whether speech begun with the PTT has to end now, in the modes where a menu
 * opened meanwhile does not end it.
 *
 * @param status: current RTX status.
 * @return true when it has to end.
 */
static inline bool rtx_overDisabled(const rtxStatus_t *status)
{
    return (status->txDisable != 0) || (status->txRepliesOnly != 0)
        || (status->txOwnOnly != 0);
}

/**
 * Whether a TX inhibit blocks the answer to something received, for example
 * an acknowledgement. Standby may allow these alone.
 *
 * @param status: current RTX status.
 * @param ownScreen: true for what the screens that block the PTT send.
 * @return true when the answer is not to be sent.
 */
static inline bool rtx_replyDisabled(const rtxStatus_t *status,
                                     const bool ownScreen)
{
    return (status->txDisable != 0) || (status->txHeld != 0)
        || (status->rxAllAway != 0)
        || ((status->uiTxDisable != 0) && (status->ownInMenus == 0)
            && (ownScreen == false));
}

/**
 * Whether a TX inhibit blocks what no PTT started, answers aside.
 *
 * @param status: current RTX status.
 * @param ownScreen: as for rtx_replyDisabled().
 * @return true when it is not to be sent.
 */
static inline bool rtx_ownTxDisabled(const rtxStatus_t *status,
                                     const bool ownScreen)
{
    return (status->txRepliesOnly != 0) || rtx_replyDisabled(status, ownScreen);
}

/**
 * Whether a TX inhibit blocks a confirmed recording send, or else the PTT.
 *
 * @param status: current RTX status.
 * @param fileSend: true while an accepted recording is being sent.
 * @return true when a hard inhibit is active or a UI inhibit blocks TX.
 */
static inline bool rtx_txDisabledForFileSend(const rtxStatus_t *status,
                                             const bool fileSend)
{
    return fileSend ? rtx_ownTxDisabled(status, true) : rtx_txDisabled(status);
}

/**
 * M17 bit error rate test, the rtxStatus m17BertMode.
 */
enum m17BertMode
{
    M17_BERT_OFF = 0, ///< Normal operation.
    M17_BERT_RX,      ///< Receive BERT frames too, count their errors.
    M17_BERT_TX,      ///< As M17_BERT_RX, and the PTT sends BERT frames.
};

/**
 * What the M17 mode received, for the UI and the host link.
 */
struct rtxM17Status
{
    uint32_t bertBits;       ///< BERT bits checked.
    uint32_t bertErrors;     ///< BERT bits wrong, after the FEC.
    uint32_t bertCorrected;  ///< BERT bits corrected by the FEC.
    uint32_t bertFrames;     ///< BERT frames received.
    char     lastHeard[10];  ///< Source of the last valid LSF, "" if none.
    uint8_t  bertLocked : 1, ///< BERT checker locked on the pattern.
             _unused    : 7;
};

/**
 * \enum bandwidth Enumeration type defining the current rtx bandwidth.
 */
enum bandwidth
{
    BW_12_5 = 0,    /**< 12.5kHz bandwidth */
    BW_25   = 1     /**< 25kHz bandwidth   */
};

/**
 * \enum opmode Enumeration type defining the current rtx operating mode.
 */
enum opmode
{
    OPMODE_NONE = 0,        /**< No opMode selected */
    OPMODE_FM   = 1,        /**< Analog FM          */
    OPMODE_DMR  = 2,        /**< DMR                */
    OPMODE_M17  = 3,        /**< M17                */
    OPMODE_RTTY = 4,        /**< RTTY AFSK          */
    OPMODE_POCSAG = 5,      /**< POCSAG             */
    OPMODE_OOK = 6,         /**< OOK remote         */
    OPMODE_APRS = 7,        /**< APRS / AX.25       */
    OPMODE_CW = 8,          /**< Morse keyed carrier */
    OPMODE_SSTV = 9,        /**< Martin M1 slow-scan television */
    OPMODE_DMR2 = 10,       /**< DMR with Codec2 3200 voice */
    OPMODE_YSF = 11,        /**< System Fusion V/D mode 2 (DN) */
    OPMODE_SCOPE = 12,      /**< Band scope sweep, receive only */
    OPMODE_SONDE = 13,      /**< Weather balloons, receive only */
    OPMODE_NXDN = 14,       /**< NXDN voice, 4800 or 9600 bit/s */
    OPMODE_DSTAR = 15,      /**< D-STAR digital voice */
    OPMODE_P25 = 16,        /**< P25 phase 1, who calls: receive only */
    OPMODE_DETECT = 17,     /**< Searches for a mode, setting rx_all: never
                              *   that of a channel */
};

/**
 * \enum opstatus Enumeration type defining the current rtx operating status.
 */
enum opstatus
{
    OFF = 0,        /**< OFF          */
    RX  = 1,        /**< Receiving    */
    TX  = 2         /**< Transmitting */
};


/**
 * Initialise rtx stage.
 * @param m: pointer to the mutex protecting the shared configuration data
 * structure.
 */
void rtx_init(pthread_mutex_t *m);

/**
 * Shut down rtx stage
 */
void rtx_terminate();

/**
 * Post a new RTX configuration on the internal message queue. Data structure
 * \b must be protected by the same mutex whose pointer has been passed as a
 * parameter to rtx_init(). This driver only copies its content into the internal
 * data structure, eventual garbage collection has to be performed by caller.
 * It reads the structure again after a beacon on another frequency: it has to
 * stay valid until the next call.
 * @param cfg: pointer to a structure containing the new RTX configuration.
 */
void rtx_configure(const rtxStatus_t *cfg);

/**
 * Post a one-shot messenger transmission. It is kept until the rtx thread
 * has taken it, whatever configurations are posted meanwhile, and taken
 * after any configuration posted before it. A request not yet taken is
 * replaced by a newer one.
 *
 * @param request: enum sms_tx_request, not SMS_TX_REQUEST_NONE.
 */
void rtx_requestSmsTx(const uint8_t request);

/**
 * Obtain a copy of the RTX driver's internal status data structure.
 * @return copy of the RTX driver's internal status data structure.
 */
rtxStatus_t rtx_getCurrentStatus();

/**
 * Check whether the radio is transmitting, without copying the whole status.
 * @return true if the RTX is in TX state.
 */
bool rtx_isTransmitting();

/**
 * @return the RX frequency in use, in Hz, without copying the whole status.
 */
freq_t rtx_getRxFrequency();

/**
 * @return the TX frequency in use, in Hz, without copying the whole status.
 */
freq_t rtx_getTxFrequency();

/**
 * @return the operating mode in use, enum opmode, without copying the whole
 * status.
 */
uint8_t rtx_getOpmode();

/**
 * Time since the radio entered TX, without copying the whole status.
 * Thread-safe in the same way as rtx_isTransmitting().
 * @return ms since the TX began, 0 when not transmitting.
 */
uint32_t rtx_txTimeMs();

/**
 * Power of the configuration in use, without copying the whole status.
 * @return TX power, in mW.
 */
uint32_t rtx_txPower();

/**
 * Ask the FM mode to start a CTCSS and DCS tone search, or to end one,
 * found or not. Applied by the rtx thread at its next FM update, in RX. Only on
 * targets with CONFIG_TONE_SEARCH.
 *
 * @param run: true to start from the first tone, false to end it.
 */
void rtx_toneSearch(const bool run);

/**
 * State of the tone search. Only on targets with CONFIG_TONE_SEARCH.
 *
 * @param index: filled with the probe index, probed or found; read it with
 * toneSearch_probe() of core/tone_search.h.
 * @return the enum toneSearchState of core/tone_search.h.
 */
uint8_t rtx_toneSearchState(uint16_t *index);

/**
 * Get what the M17 mode received: the BERT counters and the last station
 * heard. Read without a lock while the rtx thread may update them: a value
 * may be one frame old against another.
 *
 * @param status: filled, zero without the M17 mode.
 */
void rtx_getM17Status(struct rtxM17Status *status);

/**
 * When and why the next APRS beacon goes out, and what holds it. Read without a
 * lock, as rtx_getM17Status(). Only on targets with CONFIG_APRS_AUTO.
 *
 * @param status: filled.
 */
void rtx_getBeaconStatus(struct aprsBeaconStatus *status);

/**
 * Whether the radio left its channel for a moment to send an APRS beacon.
 *
 * @return true until it is back.
 */
bool rtx_beaconAway();

/**
 * With the setting rx_all the radio may be in another mode than the channel.
 * Bring it back to that one for at least a second, as a recording is to be
 * sent. Waits for it, 0.2 s at most. Not from the rtx thread.
 */
void rtx_goHome();

/**
 * High-level code is in charge of calling this function periodically, since it
 * contains all the RTX management functionalities.
 */
void rtx_task();

/**
 * Get current RSSI in dBm, corrected by the RSSI offset of the band of the
 * RX frequency when the target has CONFIG_RSSI_CAL.
 * @return RSSI value in dBm.
 */
rssi_t rtx_getRssi();

/**
 * Get current RSSI in dBm as the radio reports it, filtered, without the
 * correction of rtx_getRssi(): the value to compare with a signal generator
 * when the offsets are measured.
 * @return RSSI value in dBm.
 */
rssi_t rtx_getRawRssi();

/**
 * Squelch opening level of an rtx configuration, in dBm: the dBm setting on
 * targets with CONFIG_RSSI_CAL, otherwise the 0-15 level mapped onto
 * RSSI_SQL_MIN..RSSI_SQL_MAX.
 *
 * @param status: the rtx configuration.
 * @return the squelch opening level in dBm.
 */
rssi_t rtx_squelchDbm(const rtxStatus_t *status);

/**
 * Next state of the RF squelch at the current RSSI, with the configured
 * opening level and hysteresis (rssi_sqlUpdate()).
 *
 * @param status: rtx configuration.
 * @param open: current state, true if open.
 * @return the new state, true if open.
 */
bool rtx_squelchUpdate(const rtxStatus_t *status, const bool open);

/**
 * Get current status of the RX squelch. This function is thread-safe and can
 * be called also from threads other than the one running the RTX task.
 * @return true if RX squelch is open.
 */
bool rtx_rxSquelchOpen();

/**
 * Check whether the receiver hears its mode on the tuned frequency: FM
 * squelch open (tone squelch with an RX tone), a DMR call, an M17 or YSF
 * sync. Cleared on every reconfiguration and outside RX; used by the scan.
 * Thread-safe in the same way as rtx_rxSquelchOpen().
 *
 * @return true while the OpMode hears its mode.
 */
bool rtx_rxActivity();

/**
 * Whether nobody transmits on the channel, as far as the receiver tells: the
 * level is under the squelch, nothing is received and this radio does not
 * transmit. For what transmits by itself; look more than once.
 *
 * @return true if the channel is quiet.
 */
bool rtx_channelQuiet();

/**
 * Turn an LED on, unless the blackout setting keeps the LEDs dark
 * (rtxStatus_t ledsOff). OpModes call this instead of platform_ledOn(), so
 * the setting is honoured in one place.
 *
 * @param led: the LED to turn on.
 */
void rtx_ledOn(const led_t led);

/**
 * Turn an LED off. The counterpart of rtx_ledOn().
 *
 * @param led: the LED to turn off.
 */
void rtx_ledOff(const led_t led);

#ifdef CONFIG_SCRIPT
/**
 * Blink the LEDs for a script. The OpMode's LEDs come back at the end;
 * blackout keeps them dark. From any thread.
 *
 * @param ms: how long, 0 to end it.
 */
void rtx_ledBlink(const uint32_t ms);

/**
 * End the transmission running, whatever started it: the OpMode is left
 * and entered again. It does not keep a later one from starting. From any
 * thread, done at the next step of the rtx thread.
 */
void rtx_stopTx();
#endif

/**
 * Check whether an operating mode runs on the DMR air interface: DMR, and
 * DMR2, which carries Codec2 instead of AMBE+2 in the same voice frames. The
 * radio and the UI handle both the same way.
 *
 * @param mode: operating mode, enum opmode.
 * @return true for OPMODE_DMR and OPMODE_DMR2.
 */
bool rtx_isDmrMode(const uint8_t mode);

/**
 * Whether a mode carries IP packets between radios: DMR data, and M17
 * packets with CONFIG_M17_IP.
 *
 * @param mode: mode to check, enum opmode.
 * @return true if it does.
 */
bool rtx_carriesIp(const uint8_t mode);

#ifdef CONFIG_BAND_SCOPE
/**
 * Copy the last full sweep of the band scope, without copying the whole
 * status. Safe from any thread: the scope does not free its buffers during
 * the copy. The rtx thread fills the next sweep in a second buffer and swaps
 * the two when it is complete, so a copy that took a whole sweep time could
 * mix two sweeps; nothing worse.
 *
 * @param sweep: destination.
 * @return 0, or -ENOENT before the first sweep and outside OPMODE_SCOPE.
 */
int rtx_getScopeSweep(struct scopeSweep *sweep);
#endif

#ifdef __cplusplus
}
#endif

#endif /* RTX_H */
