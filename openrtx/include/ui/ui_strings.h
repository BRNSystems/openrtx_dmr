/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef UI_STRINGS_H
#define UI_STRINGS_H

#define NUM_LANGUAGES 2

/*
 * NOTE: This string table's order must not be altered as voice prompts will be
 * indexed in the same order as these strings.
 * Also, menus may be printed using string table offsets.
 */
typedef struct
{
    const char* languageName;
    const char* off;
    const char* on;
    const char* banks;
    const char* channels;
    const char* contacts;
    const char* gps;
    const char* settings;
    const char* backupAndRestore;
    const char* info;
    const char* about;
    const char* display;
    const char* timeAndDate;
    const char* fm;
    const char* m17;
    const char* dmr;
    const char* defaultSettings;
    const char* brightness;
    const char* contrast;
    const char* timer;
    const char* gpsEnabled;
    const char* gpsSetTime;
    const char* UTCTimeZone;
    const char* voice;
    const char* level;
    const char* phonetic;
    const char* beep;
    const char* backup;
    const char* restore;
    const char* batteryVoltage;
    const char* batteryCharge;
    const char* RSSI;
    const char* model;
    const char* band;
    const char* VHF;
    const char* UHF;
    const char* LCDType;
    const char* Niccolo;
    const char* Silvano;
    const char* Federico;
    const char* Fred;
    const char* Joseph;
    const char* allChannels;
    const char* menu;
    const char* gpsOff;
    const char* noFix;
    const char* fixLost;
    const char* error;
    const char* flashBackup;
    const char* connectToRTXTool;
    const char* toBackupFlashAnd;
    const char* pressPTTToStart;
    const char* flashRestore;
    const char* toRestoreFlashAnd;
    const char* openRTX;
    const char* gpsSettings;
    const char* m17settings;
    const char* callsign;
    const char* resetToDefaults;
    const char* toReset;
    const char* pressEnterTwice;
    const char* macroMenu;
    const char* forEmergencyUse;
    const char* pressAnyButton;
    const char* accessibility;
    const char* usedHeap;
    const char* broadcast;
    const char* radioSettings;
    const char* offset;
    const char* macroLatching;
    const char* noGps;
    const char* batteryIcon;
    const char* CTCSSTone;
    const char* CTCSSEn;
    const char* Encode;
    const char* Decode;
    const char* Both;
    const char* None;
    const char* direction;
    const char* step;
    const char* radio;
    const char* CAN;
    const char* canRxCheck;
    const char* metaText;
    const char* sstvSpeaker;
    const char* logFlushRx;
    const char* logPeriod;
    const char* logLevel;
    const char* logBuffer;
    const char* usbFiles;
    const char* usbFilesEnd;
    const char* usbFilesConnect;
    const char* usbFilesNoFs;
    const char* shiftRegion;
    const char* autoShift;
    const char* txStatus;
    const char* txTimer;
    const char* eventLog;
    const char* m17CmdSend;
    const char* m17CmdLength;
    const char* m17BusyWait;
    const char* sstvSave;
    const char* sstvKeep;
    const char* sstvPictures;
    const char* sstvFull;
    const char* sstvNoPictures;
    const char* screenshotKey;
    const char* keyF1Short;
    const char* keyF1Long;
    const char* bootloader;
    const char* bootloaderNote;
    const char* pressEnterAgain;
    const char* noHelp;
    const char* keyMap;
    const char* choices;
    const char* txTimerEnd;
    const char* totAlert;
    const char* pttToggle;
    const char* fileRx;
    const char* msgMessages;
    const char* msgNew;
    const char* msgInbox;
    const char* msgPicture;
    const char* msgClearInbox;
    const char* msgRecipient;
    const char* msgMessage;
    const char* msgQuickText;
    const char* msgSendNow;
    const char* msgSend;
    const char* msgNotSet;
    const char* msgNoMessages;
    const char* msgFrom;
    const char* msgTo;
    const char* msgReply;
    const char* msgAddContact;
    const char* msgEdit;
    const char* msgDelete;
    const char* msgNewContact;
    const char* msgName;
    const char* msgMode;
    const char* msgAddress;
    const char* msgSave;
    const char* msgTypeAddress;
    const char* msgNoQuickTexts;
    const char* msgNotSent;
    const char* msgCleared;
    const char* msgSaved;
    const char* msgListFull;
    const char* msgTestCard;
    const char* msgScreen;
    const char* msgMeshRelay;
    const char* msgMeshAck;
    const char* msgMeshHops;
    const char* msgSendPosition;
    const char* msgAprsAddressee;
    const char* msgM17Callsign;
    const char* msgDmrId;
    const char* msgRic;
    const char* msgStationId;
    const char* msgRecipientId;
    const char* msgModePocsag;
    const char* msgModeRtty;
    const char* msgModeAprs;
    const char* msgModeMesh;
    const char* msgModeDmrStandard;
    const char* msgModeDmrEtsi;
    const char* msgModeDmrHytera;
    const char* msgModeDmrDefined;
    const char* msgModeCw;
    const char* msgModeHell;
    const char* msgModeDtmf;
    const char* msgPictureNone;
    const char* msgTextPtt;
    const char* msgPttCompose;
    const char* msgPttSendLast;
    const char* msgEmpty;
    const char* msgCheckRecipient;
    const char* msgRxOnly;
    const char* msgNeedsDmr;
    const char* msgBadDtmf;
    const char* msgNameNeeded;
    const char* msgCheckAddress;
    const char* msgDeleted;
    const char* listNoChannels;
    const char* listNoContacts;
    const char* listPressOneToAdd;
    const char* sstvTxMode;
    const char* sstvMartinM1;
    const char* sstvRobot36;
    const char* sstvRobot72;
    const char* usbNet;
    const char* sstvScottieS1;
    const char* sstvScottieS2;
    const char* sstvMartinM2;
    const char* usbSyncWriting;
    const char* usbSyncReading;
    const char* usbSyncWaiting;
}
stringsTable_t;

extern const stringsTable_t languages[];
extern const stringsTable_t* currentLanguage;

/**
 * Search for a given string into the string table and, if found, return its
 * offset with respect to the beginning.
 *
 * @param text: string to be searched.
 * @return text position inside the string table or -1 if the string is not
 * present.
 */
int GetEnglishStringTableOffset(const char* text);

#endif
