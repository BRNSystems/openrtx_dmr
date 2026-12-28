/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "interfaces/platform.h"
#include "interfaces/keyboard.h"
#include "interfaces/delays.h"
#include "core/voicePromptUtils.h"
#include "ui/ui_strings.h"
#include "core/voicePrompts.h"
#include "core/audio_codec.h"
#include "core/audio_path.h"
#ifdef CONFIG_VOICE_WORDS
#include "core/voice_words.h"
#endif
#include <strings.h> // For strncasecmp
#include <ctype.h>
#include "core/state.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "core/beeps.h"
#include <errno.h>

static const uint32_t VOICE_PROMPTS_DATA_MAGIC = 0x5056;   //'VP'
static const uint32_t VOICE_PROMPTS_DATA_VERSION = 0x1000; // v1000 OpenRTX

#define VOICE_PROMPTS_TOC_SIZE 350
#define VOICE_PROMPTS_TOC_BYTES (VOICE_PROMPTS_TOC_SIZE * sizeof(uint32_t))
#define CODEC2_HEADER_SIZE 7
#define VP_SEQUENCE_BUF_SIZE 128
#define BEEP_SEQ_BUF_SIZE 256

// Queue entry that is no prompt: the clip of the word being read aloud
#define PROMPT_WORD 0xFFFFU
#define SENTENCE_PAUSE 6 ///< PROMPT_SILENCE clips (40 ms) after a sentence.
#define PHRASE_PAUSE 3   ///< The same between the parts of one.

typedef struct {
    uint32_t magic;
    uint32_t version;
} vpHeader_t;

typedef struct {
    const char *userWord;
    const enum voicePrompt vp;
} userDictEntry_t;

typedef struct {
    uint16_t buffer[VP_SEQUENCE_BUF_SIZE]; // Buffer of individual prompt indices.
    uint16_t pos;                          // Index into above buffer.
    uint16_t length;                       // Number of entries in above buffer.
    uint32_t c2DataStart;
    uint32_t c2DataIndex;                  // Index into current codec2 data
    uint32_t c2DataLength; // Length of codec2 data for current prompt.
} vpSequence_t;

typedef struct {
    uint16_t freq;
    uint16_t duration;
} beepData_t;

static const userDictEntry_t userDictionary[] = {
    { "hotspot", PROMPT_CUSTOM1 },   // Hotspot
    { "clearnode", PROMPT_CUSTOM2 }, // ClearNode
    { "sharinode", PROMPT_CUSTOM3 }, // ShariNode
    { "microhub", PROMPT_CUSTOM4 },  // MicroHub
    { "openspot", PROMPT_CUSTOM5 },  // Openspot
    { "repeater", PROMPT_CUSTOM6 },  // repeater
    { "blindhams", PROMPT_CUSTOM7 }, // BlindHams
    { "allstar", PROMPT_CUSTOM8 },   // Allstar
    { "parrot", PROMPT_CUSTOM9 },    // Parrot
    { "channel", PROMPT_CHANNEL },   // Channel
    { 0, 0 }
};

static vpSequence_t vpCurrentSequence = {
    .pos = 0,
    .length = 0,
    .c2DataStart = 0,
    .c2DataIndex = 0,
    .c2DataLength = 0,
};

#ifdef VP_USE_FILESYSTEM
static uint32_t tableOfContents[VOICE_PROMPTS_TOC_SIZE];
#endif
static bool vpDataLoaded = false;
static bool voicePromptActive = false;

static beepData_t beepSeriesBuffer[BEEP_SEQ_BUF_SIZE];
static uint16_t currentBeepDuration = 0;
static uint8_t beepSeriesIndex = 0;
static bool delayBeepUntilTick = false;

#ifdef CONFIG_VOICE_WORDS
static struct {
    const char *start;         ///< Text being read, NULL: none.
    const char *next;          ///< What was not read yet.
    struct voiceWordClip clip; ///< Clip of PROMPT_WORD.
} reader;
#endif

static pathId vpAudioPath;
static long long vpStartTime;

#ifdef VP_USE_FILESYSTEM
static FILE *vpFile = NULL;
#else
extern unsigned char _vpdata_start;
extern unsigned char _vpdata_end;
unsigned char *vpData = &_vpdata_start;
#endif

/**
 * \internal
 * Load voice prompts header.
 *
 * @param header: pointer toa vpHeader_t data structure.
 */
static void loadVpHeader(vpHeader_t *header)
{
#ifdef VP_USE_FILESYSTEM
    fseek(vpFile, 0L, SEEK_SET);
    fread(header, sizeof(vpHeader_t), 1, vpFile);
#else
    memcpy(header, vpData, sizeof(vpHeader_t));
#endif
}

/**
 * \internal
 * Load or locate voice prompts' table of contents.
 */
static void loadVpToC()
{
#ifdef VP_USE_FILESYSTEM
    fread(tableOfContents, VOICE_PROMPTS_TOC_BYTES, 1, vpFile);
    size_t vpDataOffset = ftell(vpFile);

    if (vpDataOffset == (sizeof(vpHeader_t) + VOICE_PROMPTS_TOC_BYTES))
        vpDataLoaded = true;
#else
    // The linked image lives in flash for the lifetime of the firmware.
    const uintptr_t start = (uintptr_t)vpData;
    const uintptr_t end = (uintptr_t)&_vpdata_end;
    const size_t minSize = sizeof(vpHeader_t) + VOICE_PROMPTS_TOC_BYTES
                         + CODEC2_HEADER_SIZE;
    vpDataLoaded = (start <= end) && ((end - start) >= minSize);
#endif
}

static uint32_t promptOffset(const size_t index)
{
#ifdef VP_USE_FILESYSTEM
    return tableOfContents[index];
#else
    uint32_t offset;
    // The incbin image is not guaranteed to be word-aligned.
    memcpy(&offset, vpData + sizeof(vpHeader_t) + index * sizeof(offset),
           sizeof(offset));
    return offset;
#endif
}

/**
 * \internal
 * Load Codec2 data for a voice prompt.
 *
 * @param offset: offset relative to the start of the voice prompt data.
 * @param length: data length in bytes.
 */
static void fetchCodec2Data(uint8_t *data, const size_t offset)
{
    if (vpDataLoaded == false)
        return;

#ifdef VP_USE_FILESYSTEM
    if (vpFile == NULL)
        return;

    size_t start = sizeof(vpHeader_t) + VOICE_PROMPTS_TOC_BYTES
                 + CODEC2_HEADER_SIZE;

    fseek(vpFile, start + offset, SEEK_SET);
    fread(data, 8, 1, vpFile);
#else
    uint8_t *dataPtr = vpData + sizeof(vpHeader_t) + VOICE_PROMPTS_TOC_BYTES
                     + CODEC2_HEADER_SIZE;

    const size_t available = (uintptr_t)&_vpdata_end - (uintptr_t)dataPtr;
    if ((offset > available) || ((available - offset) < 8)) {
        memset(data, 0x00, 8);
        return;
    }

    memcpy(data, dataPtr + offset, 8);
#endif
}

/**
 * \internal
 * Check validity of voice prompt header.
 *
 * @param header: voice prompt header to be checked.
 * @return true if header is valid
 */
static inline bool checkVpHeader(const vpHeader_t *header)
{
    return ((header->magic == VOICE_PROMPTS_DATA_MAGIC)
            && (header->version == VOICE_PROMPTS_DATA_VERSION));
}

/**
 * \internal
 * Perform a string lookup inside user dictionary.
 *
 * @param ptr: string to be searched.
 * @param advanceBy: final offset with respect of dictionary beginning.
 * @return index of user dictionary's voice prompt.
 */
static uint16_t userDictLookup(const char *ptr, int *advanceBy)
{
    if ((ptr == NULL) || (*ptr == '\0'))
        return 0;

    for (uint32_t index = 0; userDictionary[index].userWord != 0; index++) {
        int len = strlen(userDictionary[index].userWord);
        if (strncasecmp(userDictionary[index].userWord, ptr, len) == 0) {
            *advanceBy = len;
            return userDictionary[index].vp;
        }
    }

    return 0;
}

/**
 * \internal
 *
 */
static bool GetSymbolVPIfItShouldBeAnnounced(char symbol, enum vpFlags flags,
                                             enum voicePrompt *vp)
{
    *vp = PROMPT_SILENCE;

    const char indexedSymbols[] =
        "%.+-*#!,@:?()~/[]<>=$'`&|_^{}"; // Must match order of symbols in
                                         // enum voicePrompt enum.
    const char commonSymbols[] = "%.+-*#";

    bool announceCommonSymbols = (flags & vpAnnounceCommonSymbols) ? true :
                                                                     false;
    bool announceLessCommonSymbols = (flags & vpAnnounceLessCommonSymbols) ?
                                         true :
                                         false;

    char *symbolPtr = strchr(indexedSymbols, symbol);

    if (symbolPtr == NULL) { // we don't have a prompt for this character.
        return (flags & vpAnnounceASCIIValueForUnknownChars) ? true : false;
    }

    bool commonSymbol = strchr(commonSymbols, symbol) != NULL;

    *vp = PROMPT_PERCENT + (symbolPtr - indexedSymbols);

    return ((commonSymbol && announceCommonSymbols)
            || (!commonSymbol && announceLessCommonSymbols));
}

/**
 * \internal
 * Function managing set up of audio path towards the speaker.
 */
static inline void enableSpkOutput()
{
    // Set up a new audio path only if there is no other one already open to
    // avoid overwriting the path ID with a -1, locking everything.
    if (audioPath_getStatus(vpAudioPath) == PATH_CLOSED) {
        vpAudioPath = audioPath_request(SOURCE_MCU, SINK_SPK, PRIO_PROMPT);
    }
}

/**
 * \internal
 * Function managing release of audio path towards the speaker.
 */
static inline void disableSpkOutput()
{
    // Avoid chomping away a still in-progress beep or voice prompt.
    if ((currentBeepDuration != 0) || (voicePromptActive == true))
        return;

    audioPath_release(vpAudioPath);
}

/**
 * \internal
 * Stop an ongoing beep, if present, and clear all the beep management
 * variables.
 */
static void beep_flush()
{
    if (currentBeepDuration > 0)
        platform_beepStop();

    memset(beepSeriesBuffer, 0, sizeof(beepSeriesBuffer));
    currentBeepDuration = 0;
    beepSeriesIndex = 0;
    disableSpkOutput();
}

/**
 * \internal
 * Function managing beep update.
 */
static bool beep_tick()
{
    if (currentBeepDuration > 0) {
        if (delayBeepUntilTick) {
            platform_beepStart(beepSeriesBuffer[beepSeriesIndex].freq);
            delayBeepUntilTick = false;
        }

        currentBeepDuration--;
        if (currentBeepDuration == 0) {
            platform_beepStop();

            // see if there are any more in the series to play.
            if ((beepSeriesBuffer[beepSeriesIndex + 1].freq != 0)
                && (beepSeriesBuffer[beepSeriesIndex + 1].duration != 0)) {
                beepSeriesIndex++;
                currentBeepDuration =
                    beepSeriesBuffer[beepSeriesIndex].duration;
                platform_beepStart(beepSeriesBuffer[beepSeriesIndex].freq);
            } else {
                // Clear all variables for beep management
                beep_flush();
            }
        }

        return true;
    }

    return false;
}

#ifdef CONFIG_VOICE_WORDS
static void readerStop(void)
{
    if (reader.start == NULL)
        return;

    reader.start = NULL;
    voiceWords_close();
}

/*
 * ASCII only, whatever the locale.
 */
static bool isLetter(const char c)
{
    return ((c >= 'a') && (c <= 'z')) || ((c >= 'A') && (c <= 'Z'));
}

static bool isDigit(const char c)
{
    return (c >= '0') && (c <= '9');
}

static bool isWordChar(const char c)
{
    return isLetter(c) || isDigit(c);
}

/*
 * Letters and digits, and an apostrophe between two of them.
 */
static size_t wordLength(const char *text)
{
    size_t len = 0;

    while (isWordChar(text[len])
           || ((len > 0) && (text[len] == '\'') && isWordChar(text[len + 1])))
        len++;

    return len;
}

/*
 * Unlike vp_queuePrompt() this does not stop the playback in progress.
 */
static void appendPrompt(const uint16_t prompt)
{
    if (vpCurrentSequence.length < VP_SEQUENCE_BUF_SIZE)
        vpCurrentSequence.buffer[vpCurrentSequence.length++] = prompt;
}

static void appendWord(const char *word, const size_t len)
{
    if (voiceWords_find(word, len, &reader.clip) == 0) {
        appendPrompt(PROMPT_WORD);
        return;
    }

    for (size_t i = 0; i < len; i++) {
        if (isDigit(word[i]))
            appendPrompt(PROMPT_0 + (word[i] - '0'));
        else if (isLetter(word[i]))
            appendPrompt(PROMPT_A + ((word[i] | 0x20) - 'a'));
    }
}

/*
 * What stands between the words: a symbol that is a key or belongs to a
 * number is spoken, punctuation is a pause.
 */
static void appendSymbol(const char *symbol)
{
    const char before = (symbol > reader.start) ? symbol[-1] : ' ';
    const bool number = isDigit(symbol[1]);
    size_t pause = 0;

    switch (*symbol) {
        case '*':
            appendPrompt(PROMPT_STAR);
            break;
        case '#':
            appendPrompt(PROMPT_HASH);
            break;
        case '%':
            appendPrompt(PROMPT_PERCENT);
            break;
        case '+':
            appendPrompt(PROMPT_PLUS);
            break;
        case '-':
            if (number && !isWordChar(before))
                appendPrompt(PROMPT_MINUS);
            else
                pause = PHRASE_PAUSE;
            break;
        case '.':
            if (number && isDigit(before))
                appendPrompt(PROMPT_POINT);
            else
                pause = SENTENCE_PAUSE;
            break;
        case ':':
        case '\n':
            pause = SENTENCE_PAUSE;
            break;
        case ' ':
            break;
        default:
            pause = PHRASE_PAUSE;
            break;
    }

    for (size_t i = 0; i < pause; i++)
        appendPrompt(PROMPT_SILENCE);
}

/*
 * Put the next word or symbol of the text being read in the empty queue.
 *
 * @return false when nothing is being read, or its end is reached.
 */
static bool readerFill(void)
{
    if (reader.start == NULL)
        return false;

    vpCurrentSequence.pos = 0;
    vpCurrentSequence.length = 0;

    while ((vpCurrentSequence.length == 0) && (*reader.next != '\0')) {
        const size_t len = wordLength(reader.next);

        if (len > 0) {
            appendWord(reader.next, len);
            reader.next += len;
        } else {
            appendSymbol(reader.next);
            reader.next++;
        }
    }

    if (vpCurrentSequence.length > 0)
        return true;

    readerStop();
    return false;
}

int vp_readText(const char *text)
{
    if ((state.settings.vpLevel < vpLow) || !vpDataLoaded)
        return -EPERM;

    if (voicePromptActive)
        vp_flush();

    readerStop();
    const int ret = voiceWords_open();
    if (ret == 0) {
        reader.start = text;
        reader.next = text;
        if (vpCurrentSequence.length == 0)
            appendPrompt(PROMPT_SILENCE);
    }

    vp_play();
    return ret;
}
#endif

/*
 * Locate the data of a queue entry; its length stays 0 if there is none.
 */
static void loadClip(const uint16_t prompt)
{
    vpCurrentSequence.c2DataIndex = 0;

#ifdef CONFIG_VOICE_WORDS
    if (prompt == PROMPT_WORD) {
        vpCurrentSequence.c2DataStart = reader.clip.offset;
        vpCurrentSequence.c2DataLength = reader.clip.length;
        return;
    }
#endif

    if (vpDataLoaded && (prompt < (VOICE_PROMPTS_TOC_SIZE - 1))) {
        const uint32_t start = promptOffset(prompt);
        const uint32_t end = promptOffset(prompt + 1);
        vpCurrentSequence.c2DataStart = start;
        if (end >= start)
            vpCurrentSequence.c2DataLength = (end - start) / 8 * 8;
    }
}

static void loadFrame(uint8_t *frame)
{
    const size_t offset = vpCurrentSequence.c2DataStart
                        + vpCurrentSequence.c2DataIndex;

#ifdef CONFIG_VOICE_WORDS
    if (vpCurrentSequence.buffer[vpCurrentSequence.pos] == PROMPT_WORD) {
        if (voiceWords_read(offset, frame, 8) < 0)
            memset(frame, 0x00, 8);
        return;
    }
#endif

    fetchCodec2Data(frame, offset);
}

/*
 * Go on with the text being read when the queue is played.
 */
static bool nextInQueue(void)
{
    if (vpCurrentSequence.pos < vpCurrentSequence.length)
        return true;

#ifdef CONFIG_VOICE_WORDS
    return readerFill();
#else
    return false;
#endif
}

void vp_init()
{
#ifdef VP_USE_FILESYSTEM
    if (vpFile == NULL)
        vpFile = fopen("voiceprompts.vpc", "r");

    if (vpFile == NULL)
        return;
#else
    const uintptr_t start = (uintptr_t)vpData;
    const uintptr_t end = (uintptr_t)&_vpdata_end;
    if ((start > end) || ((end - start) < sizeof(vpHeader_t)))
        return;
#endif

    // Read header
    vpHeader_t header = { 0 };
    loadVpHeader(&header);

    if (checkVpHeader(&header) == true) {
        loadVpToC();
    }

    if (vpDataLoaded) {
        // If the hash key is down, set vpLevel to high, if beep or less.
        if ((kbd_getKeys() & KEY_HASH) && (state.settings.vpLevel <= vpBeep))
            state.settings.vpLevel = vpHigh;
    } else {
        // ensure we at least have beeps in the event no voice prompts are
        // loaded.
        if (state.settings.vpLevel > vpBeep)
            state.settings.vpLevel = vpBeep;
    }

    // Initialize codec2 module
    codec_init();
}

void vp_terminate()
{
    vp_flush();

    vpStartTime = 0;
    vpCurrentSequence.length = 0;
    codec_terminate();

#ifdef VP_USE_FILESYSTEM
    if (vpFile != NULL)
        fclose(vpFile);
    vpFile = NULL;
#endif
    vpDataLoaded = false;
}

void vp_stop()
{
    voicePromptActive = false;
    codec_stop(vpAudioPath);
    disableSpkOutput();

    // Clear voice prompt sequence data
    vpCurrentSequence.pos = 0;
    vpCurrentSequence.c2DataIndex = 0;
    vpCurrentSequence.c2DataLength = 0;

#ifdef CONFIG_VOICE_WORDS
    // The queue holds a word of the text at most: nothing to replay
    if (reader.start != NULL) {
        readerStop();
        vpCurrentSequence.length = 0;
    }
#endif

    // If any beep is playing, immediately stop it.
    beep_flush();
}

void vp_flush()
{
    // Stop the prompt and reset the codec data length
    vp_stop();
    vpCurrentSequence.length = 0;
}

void vp_queuePrompt(const uint16_t prompt)
{
    if (state.settings.vpLevel < vpLow)
        return;

    if (voicePromptActive)
        vp_flush();

    if (vpCurrentSequence.length < VP_SEQUENCE_BUF_SIZE) {
        vpCurrentSequence.buffer[vpCurrentSequence.length] = prompt;
        vpCurrentSequence.length++;
    }
}

void vp_queueString(const char *string, enum vpFlags flags)
{
    if (state.settings.vpLevel < vpLow)
        return;

    if (voicePromptActive)
        vp_flush();

    if (state.settings.vpPhoneticSpell)
        flags |= vpAnnouncePhoneticRendering;

    while (*string != '\0') {
        int advanceBy = 0;
        enum voicePrompt vp = userDictLookup(string, &advanceBy);

        if (vp != 0) {
            vp_queuePrompt(vp);
            string += advanceBy;
            continue;
        } else if ((*string >= '0') && (*string <= '9')) {
            vp_queuePrompt(*string - '0' + PROMPT_0);
        } else if ((*string >= 'A') && (*string <= 'Z')) {
            if (flags & vpAnnounceCaps)
                vp_queuePrompt(PROMPT_CAP);
            if (flags & vpAnnouncePhoneticRendering)
                vp_queuePrompt((*string - 'A') + PROMPT_A_PHONETIC);
            else
                vp_queuePrompt(*string - 'A' + PROMPT_A);
        } else if ((*string >= 'a') && (*string <= 'z')) {
            if (flags & vpAnnouncePhoneticRendering)
                vp_queuePrompt((*string - 'a') + PROMPT_A_PHONETIC);
            else
                vp_queuePrompt(*string - 'a' + PROMPT_A);
        } else if ((*string == ' ') && (flags & vpAnnounceSpace)) {
            vp_queuePrompt(PROMPT_SPACE);
        } else if (GetSymbolVPIfItShouldBeAnnounced(*string, flags, &vp)) {
            if (vp != PROMPT_SILENCE)
                vp_queuePrompt(vp);
            else {
                // announce ASCII
                int32_t val = *string;
                vp_queuePrompt(PROMPT_CHARACTER);
                vp_queueInteger(val);
            }
        } else {
            // otherwise just add silence
            vp_queuePrompt(PROMPT_SILENCE);
        }

        string++;
    }

    if (flags & vpqAddSeparatingSilence)
        vp_queuePrompt(PROMPT_SILENCE);
}

void vp_queueInteger(const int value)
{
    if (state.settings.vpLevel < vpLow)
        return;

    char buf[12] = { 0 }; // min: -2147483648, max: 2147483647
    if (value < 0)
        vp_queuePrompt(PROMPT_MINUS);

    sniprintf(buf, 12, "%d", value);
    vp_queueString(buf, 0);
}

void vp_queueStringTableEntry(const char *const *stringTableStringPtr)
{
    /*
     * This function looks up a voice prompt corresponding to a string table
     * entry. These are stored in the voice data after the voice prompts with no
     * corresponding string table entry, hence the offset calculation:
     * NUM_VOICE_PROMPTS + (stringTableStringPtr - currentLanguage->languageName)
     */

    if (state.settings.vpLevel < vpLow)
        return;

    if (stringTableStringPtr == NULL)
        return;

    uint16_t pos = NUM_VOICE_PROMPTS
                 + (stringTableStringPtr - &currentLanguage->languageName);

    vp_queuePrompt(pos);
}

void vp_play()
{
    if ((state.settings.vpLevel < vpLow) || !vpDataLoaded)
        return;

    if (voicePromptActive)
        return;

    if (vpCurrentSequence.length <= 0)
        return;

    // TODO: remove this once switching to hardware-based I2C driver for AT1846S
    // management.
    vpStartTime = getTick();
}

void vp_tick()
{
    if (platform_getPttStatus()
        && (voicePromptActive || (currentBeepDuration > 0))) {
        vp_stop();
        return;
    }

    if (beep_tick())
        return;

    // Temporary fix for the following bug: on MD-UV3x0 the configuration of
    // the AT1846S chip may take more than 20ms, making the codec2 thread miss
    // the syncronization point with the output stream. By delaying the start
    // of the voice prompt by 50ms, a time span almost not noticeable, we avoid
    // to incur in such a problem.
    // TODO: remove this once switched to hardware-based I2C driver for AT1846S
    // management.
    if ((vpStartTime > 0) && ((getTick() - vpStartTime) > 50)) {
        vpStartTime = 0;
        voicePromptActive = true;
        enableSpkOutput();
        codec_startDecode(vpAudioPath);
    }

    if (voicePromptActive == false)
        return;

    while (nextInQueue()) {
        // get the codec2 data for the current prompt if needed.
        if (vpCurrentSequence.c2DataLength == 0) {
            // obtain the data for the prompt.
            loadClip(vpCurrentSequence.buffer[vpCurrentSequence.pos]);
        }

        while (vpCurrentSequence.c2DataIndex < vpCurrentSequence.c2DataLength) {
            // push the codec2 data in lots of 8 byte frames.
            uint8_t c2Frame[8] = { 0 };

            loadFrame(c2Frame);

            // Do not push codec2 data if audio path is closed or suspended
            if (audioPath_getStatus(vpAudioPath) != PATH_OPEN)
                return;

            if (codec_pushFrame(c2Frame, false) < 0)
                return;

            vpCurrentSequence.c2DataIndex += 8;
        }

        vpCurrentSequence.pos++; // ready for next prompt in sequence.
        vpCurrentSequence.c2DataLength = 0; // flag that we need more data.
        vpCurrentSequence.c2DataIndex = 0;
    }

    // see if we've finished.
    if (vpCurrentSequence.pos == vpCurrentSequence.length) {
        voicePromptActive = false;
        vpCurrentSequence.pos = 0;
        vpCurrentSequence.c2DataIndex = 0;
        vpCurrentSequence.c2DataLength = 0;
        codec_stop(vpAudioPath);
        disableSpkOutput();
    }
}

bool vp_isPlaying()
{
    return voicePromptActive;
}

bool vp_sequenceNotEmpty()
{
    return (vpCurrentSequence.length > 0);
}

void vp_beep(uint16_t freq, uint16_t duration)
{
    if (state.settings.vpLevel < vpBeep)
        return;

    vp_tone(freq, duration);
}

void vp_tone(uint16_t freq, uint16_t duration)
{
    // Do not play a new one if one is playing.
    if (currentBeepDuration != 0)
        return;

    // avoid extra long beeps!
    if (duration > 20)
        duration = 20;

    beepSeriesBuffer[0].freq = freq;
    beepSeriesBuffer[0].duration = duration;
    beepSeriesBuffer[1].freq = 0;
    beepSeriesBuffer[1].duration = 0;
    currentBeepDuration = duration;
    beepSeriesIndex = 0;
    platform_beepStart(freq);
    enableSpkOutput();
}

void vp_beepSeries(const uint16_t *beepSeries)
{
    if (state.settings.vpLevel < vpBeep)
        return;

    if (currentBeepDuration != 0)
        return;

    enableSpkOutput();

    if (beepSeries == NULL)
        return;

    memcpy(beepSeriesBuffer, beepSeries,
           BEEP_SEQ_BUF_SIZE * sizeof(beepData_t));
    // Always ensure that the array is terminated!
    beepSeriesBuffer[BEEP_SEQ_BUF_SIZE - 1].freq = 0;
    beepSeriesBuffer[BEEP_SEQ_BUF_SIZE - 1].duration = 0;

    currentBeepDuration = beepSeriesBuffer[0].duration;
    beepSeriesIndex = 0;
    delayBeepUntilTick = true;
}
