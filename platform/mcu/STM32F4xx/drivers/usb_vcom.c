/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <string.h>
#include <stdlib.h>
#include <stdbool.h>
#include <pthread.h>
#include "usbd_core.h"
#include "usb_defines.h"
#include "usbd_desc.h"
#include "usbd_cdc_core.h"
#include "usbd_usr.h"
#include "usbd_req.h"
#include "stm32f4xx.h"

#include "interfaces/delays.h"
#include "usb_vcom.h"
#include "hwconfig.h"

#ifdef CONFIG_USB_SOUND
#include "core/usb_sound.h"
#endif

#define TX_POLL_US      50      ///< Check for the end of a transfer this often
#define TX_SPIN_POLL    40      ///< Polls spent spinning: 2 ms, a response
#define TX_TIMEOUT_MS   500     ///< Then 1 ms sleeps before giving up
#define CDC_DTR         0x0001  ///< SET_CONTROL_LINE_STATE wValue: DTR

/* Common USB OTG handle, also defined as 'extern' in other modules */
USB_OTG_CORE_HANDLE USB_OTG_dev;

/* 'Service' variables: command buffer, ... */
extern uint8_t USBD_DeviceDesc [USB_SIZ_DEVICE_DESC];
uint8_t CmdBuff[CDC_CMD_PACKET_SZE];
static uint32_t cdcCmd = 0xFF;
static uint32_t cdcLen = 0;
static __IO uint32_t usbd_cdc_AltSet = 0;

/* Buffer for OUT endpoint, the one receiving data from host */
uint8_t outEnpBuffer[CDC_DATA_OUT_PACKET_SIZE];

/* Circular buffer for incoming data enqueuement: each packet coming from host
 * is stored here, eventually erasing oldest data.
 * Buffer is statically allocated.
 */
struct rb
{
    uint8_t data[RX_RING_BUF_SIZE];
    size_t readPtr;
    size_t writePtr;
}
rxRingBuf;

bool txDone;    /* Flag for end of data transmission. */

/*
 * A program on the PC has the port open: it sets DTR as it opens the port
 * and clears it as it closes it (USB CDC PSTN 1.2, 6.3.12
 * SetControlLineState). Without one, nothing reads the IN endpoint and a
 * write would only wait for its timeout. Set from the USB interrupt.
 */
static volatile bool hostOpen;
static pthread_mutex_t writeMutex = PTHREAD_MUTEX_INITIALIZER;

/* USB CDC device Configuration Descriptor */
uint8_t usbd_cdc_CfgDesc[USB_CDC_CONFIG_DESC_SIZ] =
{
    /*Configuration Descriptor*/
    0x09,   /* bLength: Configuration Descriptor size */
    USB_CONFIGURATION_DESCRIPTOR_TYPE,      /* bDescriptorType: Configuration */
    USB_CDC_CONFIG_DESC_SIZ,                /* wTotalLength:no of returned bytes */
    0x00,
    0x02,   /* bNumInterfaces: 2 interface */
    0x01,   /* bConfigurationValue: Configuration value */
    0x00,   /* iConfiguration: Index of string descriptor describing the configuration */
    0xC0,   /* bmAttributes: self powered */
    0x32,   /* MaxPower 0 mA */

    /*Interface Descriptor */
    0x09,   /* bLength: Interface Descriptor size */
    USB_INTERFACE_DESCRIPTOR_TYPE,  /* bDescriptorType: Interface */
    /* Interface descriptor type */
    0x00,   /* bInterfaceNumber: Number of Interface */
    0x00,   /* bAlternateSetting: Alternate setting */
    0x01,   /* bNumEndpoints: One endpoints used */
    0x02,   /* bInterfaceClass: Communication Interface Class */
    0x02,   /* bInterfaceSubClass: Abstract Control Model */
    0x01,   /* bInterfaceProtocol: Common AT commands */
    USBD_IDX_INTERFACE_STR,   /* iInterface: the host link */

    /*Header Functional Descriptor*/
    0x05,   /* bLength: Endpoint Descriptor size */
    0x24,   /* bDescriptorType: CS_INTERFACE */
    0x00,   /* bDescriptorSubtype: Header Func Desc */
    0x10,   /* bcdCDC: spec release number */
    0x01,

    /*Call Management Functional Descriptor*/
    0x05,   /* bFunctionLength */
    0x24,   /* bDescriptorType: CS_INTERFACE */
    0x01,   /* bDescriptorSubtype: Call Management Func Desc */
    0x00,   /* bmCapabilities: D0+D1 */
    0x01,   /* bDataInterface: 1 */

    /*ACM Functional Descriptor*/
    0x04,   /* bFunctionLength */
    0x24,   /* bDescriptorType: CS_INTERFACE */
    0x02,   /* bDescriptorSubtype: Abstract Control Management desc */
    0x02,   /* bmCapabilities */

    /*Union Functional Descriptor*/
    0x05,   /* bFunctionLength */
    0x24,   /* bDescriptorType: CS_INTERFACE */
    0x06,   /* bDescriptorSubtype: Union func desc */
    0x00,   /* bMasterInterface: Communication class interface */
    0x01,   /* bSlaveInterface0: Data Class Interface */

    /*Endpoint 2 Descriptor*/
    0x07,                           /* bLength: Endpoint Descriptor size */
    USB_ENDPOINT_DESCRIPTOR_TYPE,   /* bDescriptorType: Endpoint */
    CDC_CMD_EP,                     /* bEndpointAddress */
    0x03,                           /* bmAttributes: Interrupt */
    LOBYTE(CDC_CMD_PACKET_SZE),     /* wMaxPacketSize: */
    HIBYTE(CDC_CMD_PACKET_SZE),
    0x10,                           /* bInterval: */

    /*Data class interface descriptor*/
    0x09,   /* bLength: Endpoint Descriptor size */
    USB_INTERFACE_DESCRIPTOR_TYPE,  /* bDescriptorType: */
    0x01,   /* bInterfaceNumber: Number of Interface */
    0x00,   /* bAlternateSetting: Alternate setting */
    0x02,   /* bNumEndpoints: Two endpoints used */
    0x0A,   /* bInterfaceClass: CDC */
    0x00,   /* bInterfaceSubClass: */
    0x00,   /* bInterfaceProtocol: */
    0x00,   /* iInterface: */

    /*Endpoint OUT Descriptor*/
    0x07,   /* bLength: Endpoint Descriptor size */
    USB_ENDPOINT_DESCRIPTOR_TYPE,      /* bDescriptorType: Endpoint */
    CDC_OUT_EP,                        /* bEndpointAddress */
    0x02,                              /* bmAttributes: Bulk */
    LOBYTE(CDC_DATA_MAX_PACKET_SIZE),  /* wMaxPacketSize: */
    HIBYTE(CDC_DATA_MAX_PACKET_SIZE),
    0x00,                              /* bInterval: ignore for Bulk transfer */

    /*Endpoint IN Descriptor*/
    0x07,   /* bLength: Endpoint Descriptor size */
    USB_ENDPOINT_DESCRIPTOR_TYPE,      /* bDescriptorType: Endpoint */
    CDC_IN_EP,                         /* bEndpointAddress */
    0x02,                              /* bmAttributes: Bulk */
    LOBYTE(CDC_DATA_MAX_PACKET_SIZE),  /* wMaxPacketSize: */
    HIBYTE(CDC_DATA_MAX_PACKET_SIZE),
    0x00                               /* bInterval: ignore for Bulk transfer */
};

/* The following structures groups all needed parameters to be configured for
 * the ComPort. These parameters can modified on the fly by the host through
 * CDC class command class requests.
 */
typedef struct
{
  uint32_t bitrate;
  uint8_t  format;
  uint8_t  paritytype;
  uint8_t  datatype;
    uint8_t changed;
}LINE_CODING;

/* USB virtual com settings: 115200 baud, 8n1 */
LINE_CODING linecoding =
{
    115200, /* baud rate */
    0x00,   /* stop bits-1 */
    0x00,   /* parity - none */
    0x08,   /* nb. of bits 8 */
    1       /* Changed flag */
};

/* Interfaces of the serial port: control 0, data 1 */
#define CDC_ITF_COUNT 1     /* Alternate settings of the data interface */

#ifdef CONFIG_USB_SOUND
/*
 * USB sound card next to the serial port: USB Audio Class 1.0, one mono
 * 48 kHz recording stream (core/usb_sound.h). Interface 2 is the audio
 * control, interface 3 the stream, alternate setting 1 when the PC records.
 * Descriptor layout from the USB Device Class Definition for Audio Devices
 * 1.0 (audio10.pdf, sections 4.3 to 4.6) and for Audio Data Formats 1.0
 * (frmts10.pdf, section 2.2.5): https://www.usb.org/document-library/
 * audio-device-class-spec-basic-audio-devices-v10-and-adopters-agreement
 */
#define AUDIO_IN_EP          0x83
#define AUDIO_ITF_CONTROL    2
#define AUDIO_ITF_STREAM     3
#define AUDIO_ITF_PLAY       4
#define AUDIO_OUT_EP         0x03
#define AUDIO_PACKET_BYTES   (USB_SOUND_PACKET_MAX * 2)
#define AUDIO_TERMINAL_RADIO 0x0710 /* Radio receiver, termt10.pdf 2.4 */
#define AUDIO_TERMINAL_MIC   0x0201 /* Microphone, termt10.pdf 2.2 */
#define AUDIO_TERMINAL_TX    0x0711 /* Radio transmitter, termt10.pdf 2.4 */
/* Header with two streaming interfaces, and two pairs of terminals */
#define AUDIO_AC_LENGTH      (10 + 12 + 9 + 12 + 9)

/*
 * A sample rate as USB audio writes it, three bytes little-endian.
 */
static void putRate(uint8_t *p, const uint32_t hz)
{
    p[0] = (uint8_t)(hz);
    p[1] = (uint8_t)(hz >> 8);
    p[2] = (uint8_t)(hz >> 16);
}

/* Interface association of the serial port, for Windows (IAD ECN) */
static const uint8_t cdcAssociation[] =
{
    0x08, 0x0B, 0x00, 0x02, /* Interfaces 0 and 1 */
    0x02, 0x02, 0x01, 0x00, /* CDC, ACM, AT commands */
};

/* Everything of the sound card, after the serial port's interfaces */
static uint8_t audioDesc[] =
{
    /* Interface association: interfaces 2 to 4, audio */
    0x08, 0x0B, AUDIO_ITF_CONTROL, 0x03, 0x01, 0x00, 0x00, 0x00,

    /* Audio control interface, no endpoints */
    0x09, USB_INTERFACE_DESCRIPTOR_TYPE, AUDIO_ITF_CONTROL, 0x00, 0x00,
    0x01, 0x01, 0x00, 0x00,
    /* Class header: ADC 1.00, two streaming interfaces */
    0x0A, 0x24, 0x01, 0x00, 0x01, LOBYTE(AUDIO_AC_LENGTH),
    HIBYTE(AUDIO_AC_LENGTH), 0x02, AUDIO_ITF_STREAM, AUDIO_ITF_PLAY,
    /* Input terminal 1, mono; its type is filled in at enumeration */
    0x0C, 0x24, 0x02, 0x01, LOBYTE(AUDIO_TERMINAL_RADIO),
    HIBYTE(AUDIO_TERMINAL_RADIO), 0x00, 0x01, 0x00, 0x00, 0x00, 0x00,
    /* Output terminal 2: USB streaming, from terminal 1 */
    0x09, 0x24, 0x03, 0x02, 0x01, 0x01, 0x00, 0x01, 0x00,
    /* Input terminal 3: USB streaming, mono, the PC's playback */
    0x0C, 0x24, 0x02, 0x03, 0x01, 0x01, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00,
    /* Output terminal 4: the transmitter, from terminal 3 */
    0x09, 0x24, 0x03, 0x04, LOBYTE(AUDIO_TERMINAL_TX),
    HIBYTE(AUDIO_TERMINAL_TX), 0x00, 0x03, 0x00,

    /* Streaming interface, alternate 0: no bandwidth */
    0x09, USB_INTERFACE_DESCRIPTOR_TYPE, AUDIO_ITF_STREAM, 0x00, 0x00,
    0x01, 0x02, 0x00, 0x00,
    /* Alternate 1: one isochronous endpoint */
    0x09, USB_INTERFACE_DESCRIPTOR_TYPE, AUDIO_ITF_STREAM, 0x01, 0x01,
    0x01, 0x02, 0x00, 0x00,
    /* General: linked to terminal 2, 1 frame of delay, PCM */
    0x07, 0x24, 0x01, 0x02, 0x01, 0x01, 0x00,
    /* Type I format: mono, 2 bytes, 16 bits, one rate, filled in at
       enumeration */
    0x0B, 0x24, 0x02, 0x01, 0x01, 0x02, 0x10, 0x01, 0x00, 0x00, 0x00,
    /* Isochronous IN endpoint, asynchronous, every frame */
    0x09, USB_ENDPOINT_DESCRIPTOR_TYPE, AUDIO_IN_EP, 0x05,
    LOBYTE(AUDIO_PACKET_BYTES), HIBYTE(AUDIO_PACKET_BYTES), 0x01, 0x00, 0x00,
    /* Class endpoint: no controls */
    0x07, 0x25, 0x01, 0x00, 0x00, 0x00, 0x00,

    /* Playback interface, alternate 0: no bandwidth */
    0x09, USB_INTERFACE_DESCRIPTOR_TYPE, AUDIO_ITF_PLAY, 0x00, 0x00,
    0x01, 0x02, 0x00, 0x00,
    /* Alternate 1: one isochronous endpoint */
    0x09, USB_INTERFACE_DESCRIPTOR_TYPE, AUDIO_ITF_PLAY, 0x01, 0x01,
    0x01, 0x02, 0x00, 0x00,
    /* General: linked to terminal 3, 1 frame of delay, PCM */
    0x07, 0x24, 0x01, 0x03, 0x01, 0x01, 0x00,
    /* Type I format: mono, 2 bytes, 16 bits, one rate, filled in at
       enumeration */
    0x0B, 0x24, 0x02, 0x01, 0x01, 0x02, 0x10, 0x01, 0x00, 0x00, 0x00,
    /* Isochronous OUT endpoint, adaptive: the ring takes up the drift */
    0x09, USB_ENDPOINT_DESCRIPTOR_TYPE, AUDIO_OUT_EP, 0x09,
    LOBYTE(AUDIO_PACKET_BYTES), HIBYTE(AUDIO_PACKET_BYTES), 0x01, 0x00, 0x00,
    /* Class endpoint: no controls */
    0x07, 0x25, 0x01, 0x00, 0x00, 0x00, 0x00,
};

#define AUDIO_TERMINAL_TYPE_OFS (8 + 9 + 10 + 4)
/* tSamFreq of the recording stream: the control interface, the streaming
   interface's two alternates and general descriptor, then 8 bytes into
   the format (USB Audio Formats 1.0, 2.2.5) */
#define AUDIO_IN_RATE_OFS (8 + 9 + AUDIO_AC_LENGTH + 9 + 9 + 7 + 8)
/* tSamFreq of the playback stream: past the recording stream's rate, its
   endpoints, then the playback interface the same way */
#define AUDIO_OUT_RATE_OFS (AUDIO_IN_RATE_OFS + 3 + 9 + 7 + 9 + 9 + 7 + 8)
#define COMPOSITE_CFG_SIZE (USB_CDC_CONFIG_DESC_SIZ + sizeof(cdcAssociation) \
                            + sizeof(audioDesc))

#define RECONNECT_MS 100   /* Detach seen by the PC, USB 2.0 7.1.7.3 */

static uint8_t compositeCfgDesc[COMPOSITE_CFG_SIZE];
static int16_t audioPacket[USB_SOUND_PACKET_MAX];
static uint8_t audioAlt;        /* Alternate setting of the stream */
static uint8_t playAlt;         /* Alternate setting of the playback */
static int16_t playPacket[USB_SOUND_PACKET_MAX];
static uint8_t audioCtl[4];     /* Data of audio class requests */
static bool audioArmed;         /* A packet waits for its frame */
static bool composite;          /* The sound card is in the configuration */
static bool shownMic;           /* Its terminal is the microphone */
static uint32_t shownInHz;      /* Rate of its recording stream */
static uint32_t shownOutHz;     /* Rate of its playback stream */

static bool audioRequest(void *pdev, USB_SETUP_REQ *req);
static void audioSend(void *pdev);
static void playArm(void *pdev);
#endif

/* USB CDC callbacks */
static uint8_t  usbd_cdc_Init        (void  *pdev, uint8_t cfgidx);
static uint8_t  usbd_cdc_DeInit      (void  *pdev, uint8_t cfgidx);
static uint8_t  usbd_cdc_Setup       (void  *pdev, USB_SETUP_REQ *req);
static uint8_t  usbd_cdc_EP0_RxReady (void *pdev);
static uint8_t  usbd_cdc_DataIn      (void *pdev, uint8_t epnum);
static uint8_t  usbd_cdc_DataOut     (void *pdev, uint8_t epnum);
static uint8_t  usbd_cdc_SOF         (void *pdev);
static uint8_t  usbd_cdc_IsoINIncomplete  (void *pdev);
static uint8_t  usbd_cdc_IsoOUTIncomplete (void *pdev);
static uint8_t  *USBD_cdc_GetCfgDesc (uint8_t speed, uint16_t *length);

USBD_Class_cb_TypeDef USBD_CDC_cb =
{
  usbd_cdc_Init,
  usbd_cdc_DeInit,
  usbd_cdc_Setup,
  NULL,                 /* EP0_TxSent, */
  usbd_cdc_EP0_RxReady,
  usbd_cdc_DataIn,
  usbd_cdc_DataOut,
  usbd_cdc_SOF,
  usbd_cdc_IsoINIncomplete,
  usbd_cdc_IsoOUTIncomplete,
  USBD_cdc_GetCfgDesc
};

/* 'Service' function for CDC callbacks */
static uint16_t VCP_Ctrl (uint32_t Cmd, uint8_t* Buf, uint32_t Len);

/******************************************************************************
 *                                                                            *
 *              Implementation of USB vcom functions                          *
 *                                                                            *
 ******************************************************************************/

int vcom_init()
{
    rxRingBuf.readPtr = 0;
    rxRingBuf.writePtr = 0;

    USBD_Init(&USB_OTG_dev, USB_OTG_FS_CORE_ID, &USR_desc, &USBD_CDC_cb,
              &USR_cb);

    return 0;
}

ssize_t vcom_writeBlock(const void* buf, size_t len)
{
    ssize_t ret = len;

    // While the port shows files (usb_mtp.cpp) endpoint 1 is MTP's
    if (USB_OTG_dev.dev.class_cb != &USBD_CDC_cb)
        return ret;

    // Nobody to read it: dropped, as a serial line drops it
    if (!hostOpen)
        return ret;

    // One transfer at a time: printf and the host link share the port
    pthread_mutex_lock(&writeMutex);

    txDone = false;
    DCD_EP_Tx (&USB_OTG_dev, CDC_IN_EP, (uint8_t*) buf, len);

    // A host link response of 512 bytes takes about 0.5 ms on a full speed
    // bus: polling every millisecond would halve the backup speed. So spin
    // a little, then sleep, so a PC that does not read leaves the CPU to
    // the other threads
    uint16_t polls = 0;
    uint16_t slept = 0;

    while(!txDone)
    {
        if(polls < TX_SPIN_POLL)
        {
            delayUs(TX_POLL_US);
            polls++;
        }
        else if(slept < TX_TIMEOUT_MS)
        {
            sleepFor(0, 1);
            slept++;
        }
        else
        {
            DCD_EP_Flush(&USB_OTG_dev, CDC_IN_EP);
            ret = -1;
            break;
        }
    }

    pthread_mutex_unlock(&writeMutex);
    return ret;
}

ssize_t vcom_readBlock(void* buf, size_t len)
{
    uint8_t *b = ((uint8_t *) buf);
    size_t i;
    for(i = 0; i < len; i++)
    {
        /* Terminate if all data available has been popped out */
        if(rxRingBuf.readPtr == rxRingBuf.writePtr) break;
        b[i] = rxRingBuf.data[rxRingBuf.readPtr];
        rxRingBuf.readPtr = (rxRingBuf.readPtr + 1)%RX_RING_BUF_SIZE;
    }

    return i;
}

/******************************************************************************
 *                                                                            *
 *              Implementation of USB CDC callbacks                           *
 *                                                                            *
 ******************************************************************************/

static uint8_t  usbd_cdc_Init (void  *pdev, uint8_t cfgidx)
{
    (void) cfgidx;
    uint8_t *pbuf;

    /* Open EP IN */
    DCD_EP_Open(pdev, CDC_IN_EP, CDC_DATA_IN_PACKET_SIZE, USB_OTG_EP_BULK);

    /* Open EP OUT */
    DCD_EP_Open(pdev, CDC_OUT_EP, CDC_DATA_OUT_PACKET_SIZE, USB_OTG_EP_BULK);

    /* Open Command IN EP */
    DCD_EP_Open(pdev, CDC_CMD_EP, CDC_CMD_PACKET_SZE, USB_OTG_EP_INT);

    // A new configuration: the PC opens the port again before it reads
    hostOpen = false;

    #ifdef CONFIG_USB_SOUND
    audioAlt = 0;
    playAlt = 0;
    audioArmed = false;
    usbSound_setStreaming(false);
    usbSound_setPlaying(false);
    if (composite)
    {
        DCD_EP_Open(pdev, AUDIO_IN_EP, AUDIO_PACKET_BYTES, USB_OTG_EP_ISOC);
        DCD_EP_Open(pdev, AUDIO_OUT_EP, AUDIO_PACKET_BYTES, USB_OTG_EP_ISOC);
    }
    #endif

    pbuf = (uint8_t *)USBD_DeviceDesc;
    vcom_deviceClass(pbuf);

    /* Prepare Out endpoint to receive next packet */
    DCD_EP_PrepareRx(pdev, CDC_OUT_EP, outEnpBuffer, CDC_DATA_OUT_PACKET_SIZE);

    return USBD_OK;
}

static uint8_t  usbd_cdc_DeInit (void  *pdev, uint8_t cfgidx)
{
    (void) cfgidx;

    /* Open EP IN */
    DCD_EP_Close(pdev, CDC_IN_EP);

    /* Open EP OUT */
    DCD_EP_Close(pdev, CDC_OUT_EP);

    /* Open Command IN EP */
    DCD_EP_Close(pdev,CDC_CMD_EP);

    #ifdef CONFIG_USB_SOUND
    usbSound_setStreaming(false);
    usbSound_setPlaying(false);
    audioAlt = 0;
    playAlt = 0;
    if (composite)
    {
        DCD_EP_Close(pdev, AUDIO_IN_EP);
        DCD_EP_Close(pdev, AUDIO_OUT_EP);
    }
    #endif

    return USBD_OK;
}

static uint8_t  usbd_cdc_Setup (void  *pdev, USB_SETUP_REQ *req)
{
  uint16_t len=USB_CDC_DESC_SIZ;
  uint8_t  *pbuf=usbd_cdc_CfgDesc + 9;

    #ifdef CONFIG_USB_SOUND
    if (audioRequest(pdev, req))
        return USBD_OK;
    #endif

    switch (req->bmRequest & USB_REQ_TYPE_MASK)
    {
        /* CDC Class Requests -------------------------------*/
        case USB_REQ_TYPE_CLASS :
            /* Check if the request is a data setup packet */
            if (req->wLength)
            {
                /* Check if the request is Device-to-Host */
                if (req->bmRequest & 0x80)
                {
                    /* Get the data to be sent to Host from interface layer */
                    VCP_Ctrl(req->bRequest, CmdBuff, req->wLength);

                    /* Send the data to the host */
                    USBD_CtlSendData (pdev, CmdBuff, req->wLength);
                }
                else /* Host-to-Device requeset */
                {
                    /* Set the value of the current command to be processed */
                    cdcCmd = req->bRequest;
                    cdcLen = req->wLength;

                    /* Prepare the reception of the buffer over EP0
                       Next step: the received data will be managed in
                       usbd_cdc_EP0_TxSent() function.
                    */
                    USBD_CtlPrepareRx (pdev, CmdBuff, req->wLength);
                }
            }
            else /* No Data request */
            {
                if (req->bRequest == SET_CONTROL_LINE_STATE)
                    hostOpen = (req->wValue & CDC_DTR) != 0;

                /* Transfer the command to the interface layer */
                VCP_Ctrl(req->bRequest, NULL, 0);
            }

            return USBD_OK;

        default:
            USBD_CtlError (pdev, req);
            return USBD_FAIL;

        case USB_REQ_TYPE_STANDARD:
            switch (req->bRequest)
            {
                case USB_REQ_GET_DESCRIPTOR:
                    if( (req->wValue >> 8) == CDC_DESCRIPTOR_TYPE)
                    {
                        pbuf = usbd_cdc_CfgDesc + 9 + (9 * CDC_ITF_COUNT);
                        len = MIN(USB_CDC_DESC_SIZ , req->wLength);
                    }

                    USBD_CtlSendData (pdev, pbuf, len);
                    break;

                case USB_REQ_GET_INTERFACE:
                    USBD_CtlSendData (pdev, (uint8_t *)&usbd_cdc_AltSet, 1);
                    break;

                case USB_REQ_SET_INTERFACE :
                    if ((uint8_t)(req->wValue) < CDC_ITF_COUNT)
                    {
                        usbd_cdc_AltSet = (uint8_t)(req->wValue);
                    }
                    else
                    {
                        /* Call the error management function
                         * (command will be nacked)
                         */
                        USBD_CtlError (pdev, req);
                    }
                    break;
            }
    }
    return USBD_OK;
}

static uint8_t  usbd_cdc_EP0_RxReady (void  *pdev)
{
    (void) pdev;

    if (cdcCmd != NO_CMD)
    {
        VCP_Ctrl(cdcCmd, CmdBuff, cdcLen);
        cdcCmd = NO_CMD;
    }

    return USBD_OK;
}

static uint8_t  usbd_cdc_DataIn (void *pdev, uint8_t epnum)
{
    (void) pdev;

    #ifdef CONFIG_USB_SOUND
    if (epnum == (AUDIO_IN_EP & 0x7F))
    {
        // Sent in its frame: queue the next one for the next frame
        audioArmed = false;
        audioSend(pdev);
        return USBD_OK;
    }
    #else
    (void) epnum;
    #endif

    txDone = true;

    return USBD_OK;
}

static uint8_t  usbd_cdc_DataOut (void *pdev, uint8_t epnum)
{
    /* Get size of received data */
    size_t len = ((USB_OTG_CORE_HANDLE*)pdev)->dev.out_ep[epnum].xfer_count;

    #ifdef CONFIG_USB_SOUND
    if (epnum == AUDIO_OUT_EP)
    {
        usbSound_received(playPacket, len / sizeof(playPacket[0]));
        playArm(pdev);
        return USBD_OK;
    }
    #endif

    /* Transfer data to RX ring buffer */
    for(size_t i = 0; i < len; i++)
    {
        rxRingBuf.data[rxRingBuf.writePtr] = outEnpBuffer[i];
        if((rxRingBuf.writePtr + 1) == rxRingBuf.readPtr)
        {
            // Buffer full, pop one byte from tail.
            rxRingBuf.readPtr = (rxRingBuf.readPtr + 1)%RX_RING_BUF_SIZE;
        }
        rxRingBuf.writePtr = (rxRingBuf.writePtr + 1)%RX_RING_BUF_SIZE;
    }

    /* Prepare Out endpoint to receive next packet */
    DCD_EP_PrepareRx(pdev, CDC_OUT_EP, outEnpBuffer, CDC_DATA_OUT_PACKET_SIZE);

  return USBD_OK;
}

static uint8_t  usbd_cdc_SOF (void *pdev)
{
    #ifdef CONFIG_USB_SOUND
    usbSound_frame();

    // Starts the stream, and restarts it after a missed frame
    if (!audioArmed)
        audioSend(pdev);
    #else
    (void) pdev;
    #endif
    return USBD_OK;
}

static uint8_t  usbd_cdc_IsoINIncomplete (void *pdev)
{
    #ifdef CONFIG_USB_SOUND
    // The packet missed its frame: drop it, the next SOF sends a new one
    if (composite)
        DCD_EP_Flush(pdev, AUDIO_IN_EP);
    audioArmed = false;
    #else
    (void) pdev;
    #endif
    return USBD_OK;
}

static uint8_t  usbd_cdc_IsoOUTIncomplete (void *pdev)
{
    #ifdef CONFIG_USB_SOUND
    // The packet of this frame was lost: wait for the next one
    if (composite && (playAlt == 1))
        playArm(pdev);
    #else
    (void) pdev;
    #endif
    return USBD_OK;
}

static uint8_t  *USBD_cdc_GetCfgDesc (uint8_t speed, uint16_t *length)
{
    (void) speed;

    #ifdef CONFIG_USB_SOUND
    // Read at enumeration: the setting decides, the next plug-in shows it
    composite = usbSound_enabled();
    shownMic = usbSound_mic();
    if (composite)
    {
        const uint16_t type = shownMic ? AUDIO_TERMINAL_MIC :
                                         AUDIO_TERMINAL_RADIO;
        uint8_t *p = compositeCfgDesc;

        audioDesc[AUDIO_TERMINAL_TYPE_OFS] = LOBYTE(type);
        audioDesc[AUDIO_TERMINAL_TYPE_OFS + 1] = HIBYTE(type);

        // The rates the audio runs at, so neither side resamples
        shownInHz = usbSound_inHz();
        shownOutHz = usbSound_outHz();
        putRate(&audioDesc[AUDIO_IN_RATE_OFS], shownInHz);
        putRate(&audioDesc[AUDIO_OUT_RATE_OFS], shownOutHz);
        usbSound_setUsbRates(shownInHz, shownOutHz);

        memcpy(p, usbd_cdc_CfgDesc, 9);
        p[2] = LOBYTE(COMPOSITE_CFG_SIZE);
        p[3] = HIBYTE(COMPOSITE_CFG_SIZE);
        p[4] = 5;   /* Interfaces: serial 0 and 1, sound 2 to 4 */
        p += 9;
        memcpy(p, cdcAssociation, sizeof(cdcAssociation));
        p += sizeof(cdcAssociation);
        memcpy(p, usbd_cdc_CfgDesc + 9, USB_CDC_CONFIG_DESC_SIZ - 9);
        p += USB_CDC_CONFIG_DESC_SIZ - 9;
        memcpy(p, audioDesc, sizeof(audioDesc));

        *length = COMPOSITE_CFG_SIZE;
        return compositeCfgDesc;
    }
    #endif

    *length = sizeof (usbd_cdc_CfgDesc);
    return usbd_cdc_CfgDesc;
}

void vcom_deviceClass(uint8_t *desc)
{
    if (USB_OTG_dev.dev.class_cb != &USBD_CDC_cb)
        return;

    #ifdef CONFIG_USB_SOUND
    if (usbSound_enabled())
    {
        desc[4] = 0xEF; /* Miscellaneous: interface associations */
        desc[5] = 0x02;
        desc[6] = 0x01;
        return;
    }
    #endif

    desc[4] = DEVICE_CLASS_CDC;
    desc[5] = DEVICE_SUBCLASS_CDC;
    desc[6] = 0x00;
}

#ifdef CONFIG_USB_SOUND
/*
 * Requests to the sound card's interfaces or its endpoint. Returns false
 * for the serial port's.
 */
static bool audioRequest(void *pdev, USB_SETUP_REQ *req)
{
    const uint8_t recipient = req->bmRequest & 0x1F;
    const uint8_t index = LOBYTE(req->wIndex);
    const bool toInterface = (recipient == USB_REQ_RECIPIENT_INTERFACE)
                          && (index >= AUDIO_ITF_CONTROL);
    const bool toEndpoint = (recipient == USB_REQ_RECIPIENT_ENDPOINT)
                         && ((index == AUDIO_IN_EP) || (index == AUDIO_OUT_EP));

    if (!composite || (!toInterface && !toEndpoint))
        return false;

    if ((req->bmRequest & USB_REQ_TYPE_MASK) == USB_REQ_TYPE_CLASS)
    {
        // No controls: SET_CUR of the rate is taken and ignored, a GET
        // reads the one rate
        const uint16_t len = MIN(req->wLength, sizeof(audioCtl));
        if (req->wLength == 0)
            return true;
        if (req->bmRequest & 0x80)
        {
            const bool play = (index == AUDIO_OUT_EP)
                           || (toInterface && (index == AUDIO_ITF_PLAY));
            putRate(audioCtl, play ? shownOutHz : shownInHz);
            audioCtl[3] = 0;
            USBD_CtlSendData(pdev, audioCtl, len);
        }
        else
        {
            USBD_CtlPrepareRx(pdev, audioCtl, len);
        }
        return true;
    }

    switch (req->bRequest)
    {
        case USB_REQ_GET_INTERFACE:
            USBD_CtlSendData(pdev, (index == AUDIO_ITF_PLAY) ? &playAlt :
                                                               &audioAlt, 1);
            break;

        case USB_REQ_SET_INTERFACE:
            if ((index == AUDIO_ITF_STREAM) && (req->wValue <= 1))
            {
                audioAlt = (uint8_t) req->wValue;
                usbSound_setStreaming(audioAlt == 1);
                if (audioAlt == 0)
                {
                    DCD_EP_Flush(pdev, AUDIO_IN_EP);
                    audioArmed = false;
                }
            }
            else if ((index == AUDIO_ITF_PLAY) && (req->wValue <= 1))
            {
                playAlt = (uint8_t) req->wValue;
                usbSound_setPlaying(playAlt == 1);
                if (playAlt == 1)
                    playArm(pdev);
            }
            else if ((index != AUDIO_ITF_CONTROL) || (req->wValue != 0))
            {
                USBD_CtlError(pdev, req);
            }
            break;

        default:
            break;
    }

    return true;
}

void usbSound_refresh(void)
{
    USB_OTG_CORE_HANDLE *dev = &USB_OTG_dev;

    // Only the serial port's configuration has the sound card; one the PC
    // has not taken yet is read with the current setting anyway
    if ((dev->dev.class_cb != &USBD_CDC_cb) ||
        (dev->dev.device_status != USB_OTG_CONFIGURED))
        return;

    const bool enabled = usbSound_enabled();
    const bool same = (usbSound_mic() == shownMic)
                   && (usbSound_inHz() == shownInHz)
                   && (usbSound_outHz() == shownOutHz);
    if ((enabled == composite) && ((!enabled) || same))
        return;

    // Not in the middle of a serial port packet, and long enough for the
    // PC to see the device go
    pthread_mutex_lock(&writeMutex);
    DCD_DevDisconnect(dev);
    delayMs(RECONNECT_MS);
    dev->dev.device_status = USB_OTG_DEFAULT;
    DCD_DevConnect(dev);
    pthread_mutex_unlock(&writeMutex);
}

/*
 * Wait for the PC's next playback packet, in the next frame: the core
 * takes an isochronous OUT packet only in a frame of the parity it was
 * armed for (RM0090, OTG_FS "Isochronous OUT transactions").
 */
static void playArm(void *pdev)
{
    USB_OTG_CORE_HANDLE *dev = pdev;
    USB_OTG_DSTS_TypeDef dsts;

    dsts.d32 = USB_OTG_READ_REG32(&dev->regs.DREGS->DSTS);
    dev->dev.out_ep[AUDIO_OUT_EP].even_odd_frame = (dsts.b.soffn & 0x1) ? 0 : 1;
    DCD_EP_PrepareRx(pdev, AUDIO_OUT_EP, (uint8_t *) playPacket,
                     AUDIO_PACKET_BYTES);
}

/*
 * Queue the next packet of the stream, for the next frame.
 */
static void audioSend(void *pdev)
{
    if (!composite || (audioAlt != 1))
        return;

    const size_t n = usbSound_packet(audioPacket);
    DCD_EP_Tx(pdev, AUDIO_IN_EP, (uint8_t *) audioPacket, n * 2);
    audioArmed = true;
}
#endif

static uint16_t VCP_Ctrl (uint32_t Cmd, uint8_t* Buf, uint32_t Len)
{
    (void) Len;

    /* NOTE:commands not  needed for this driver:
     *  SEND_ENCAPSULATED_COMMAND
     *  GET_ENCAPSULATED_RESPONSE
     *  SET_COMM_FEATURE
     *  GET_COMM_FEATURE
     *  CLEAR_COMM_FEATURE
     *  SET_LINE_CODING
     *  GET_LINE_CODING
     *  SET_CONTROL_LINE_STATE
     *  SEND_BREAK
     */

    if(Cmd == SET_LINE_CODING)
    {
        linecoding.bitrate = (uint32_t)(Buf[0] | (Buf[1] << 8)
                                     | (Buf[2] << 16) | (Buf[3] << 24));
        linecoding.format = Buf[4];
        linecoding.paritytype = Buf[5];
        linecoding.datatype = Buf[6];
        linecoding.changed = 1;
    }
    else if(Cmd == GET_LINE_CODING)
    {
        Buf[0] = (uint8_t)(linecoding.bitrate);
        Buf[1] = (uint8_t)(linecoding.bitrate >> 8);
        Buf[2] = (uint8_t)(linecoding.bitrate >> 16);
        Buf[3] = (uint8_t)(linecoding.bitrate >> 24);
        Buf[4] = linecoding.format;
        Buf[5] = linecoding.paritytype;
        Buf[6] = linecoding.datatype;
    }

    return USBD_OK;
}
