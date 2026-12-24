/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef HRC6000_H
#define HRC6000_H

#include "core/datatypes.h"
#include "drivers/baseband/HR_Cx000.h"

enum class C6000_SpiOpModes : uint8_t
{
    AUX    = 1,     ///< Auxiliary configuration registers.
    DATA   = 2,     ///< Write TX data register and read RX data register.
    SOUND  = 3,     ///< Voice prompt sample register.
    CONFIG = 4,     ///< Main configuration registers.
    AMBE3K = 5,     ///< AMBE3000 configuration register.
    DATA_R = 6,     ///< Write RX data register and read TX data register.
    AMBE1K = 7      ///< AMBE1000 configuration register.
};

/*
 * System interrupt flags, register 0x82: bit 1 is raised each time the FM
 * copy has filled one of its two halves, every 32 ms. RadioFoundry
 * docs/spec/modem-hrc6000.md 10.6 at 4f755642
 * (https://github.com/RadioFoundry/RadioFoundry), see docs/hardware-facts.md
 * section 3. Flags are cleared by writing them to register 0x83.
 */
#define HR_C6000_REG82_FM_COPY 0x02

/*
 * Register fields used by the physical layer mode and the FM copy. Bits as
 * named in RadioFoundry docs/spec/modem-hrc6000.md section 2 at 4f755642,
 * from the chip manual; values and sequences in docs/hardware-facts.md
 * section 4a.
 */
#define HR_C6000_REG10_FM         0x80              ///< FM, else DMR.
#define HR_C6000_REG10_TIER2      0x40              ///< Tier II.
#define HR_C6000_REG10_TIMESLOT   0x20              ///< Timeslot mode.
#define HR_C6000_REG10_LAYER(x)   (((x) & 0x03) << 3) ///< 0 physical layer.
#define HR_C6000_REG10_RELAY      0x04              ///< Relay (BS).
#define HR_C6000_REG10_ALIGNED    0x02              ///< Aligned.

#define HR_C6000_REG21_CLEAR_ENC  0x02              ///< Clear encode buffer.

/*
 * Register 0x22 starts and stops the vocoder encoder and decoder and sets
 * the I2S mode; its bit positions are not in our docs, so only the two
 * whole values of RF sections 2 and 3 are used.
 */
#define HR_C6000_REG22_ENCODE_I2S 0x86              ///< Encoder start, I2S.
#define HR_C6000_REG22_I2S        0x06              ///< Value after init.

#define HR_C6000_REG36_FEED_THROUGH 0x02            ///< FM audio to line out.

#define HR_C6000_REG40_TX_EN      0x80              ///< Transmitter on.
#define HR_C6000_REG40_RX_EN      0x40              ///< Receiver on.
#define HR_C6000_REG40_MASTER     0x20              ///< Own slot timing.
#define HR_C6000_REG40_DECODE(x)  ((x) & 0x03)      ///< 3 normal decoding.

#define HR_C6000_REG41_TX_NEXT    0x80              ///< Send in next slot.
#define HR_C6000_REG41_RX_NEXT    0x40              ///< Receive in next slot.

#define HR_C6000_REG83_CLEAR_ALL  0xFF              ///< Clear every flag.

class HR_C6000 : public HR_Cx000 < C6000_SpiOpModes >
{
public:

    /**
     * Constructor.
     *
     * @param uSpi: pointer to SPI device for "user" SPI interface.
     * @param uCs: gpioPin object for "user" SPI chip select.
     */
    HR_C6000(const struct spiDevice *uSpi, const struct gpioPin uCs) :
        HR_Cx000< C6000_SpiOpModes >(uSpi, uCs), fmFilters(0), irqMask(0) { }

    /**
     * Configure CTCSS tone transmission.
     *
     * @param tone: CTCSS tone frequency.
     * @param deviation: CTCSS tone deviation.
     */
    void setTxCtcss(const tone_t tone, const uint8_t deviation);

    /**
     * Configure CTCSS tone detection.
     *
     * @param tone: CTCSS tone frequency.
     */
    void setRxCtcss(const tone_t tone);

    /**
     * Test if RX CTCSS tone has been detected.
     *
     * @return true if RX CTCSS tone has been detected.
     */
    inline bool ctcssDetected()
    {
        uint8_t reg = readCfgRegister(0x93);
        return ((reg & 0x01) != 0) ? true : false;
    }

    /**
     * Disable all tone encode and decode.
     */
    inline void disableTones()
    {
        writeCfgRegister(0xA1, 0x00);     // Disable all tones
    }

    /**
     * Transmit a tone of a given frequency.
     *
     * @param freq: tone frequency in Hz.
     * @param deviation: tone deviation.
     */
    void sendTone(const uint32_t freq, const uint8_t deviation);

    /**
     * Put the chip in physical layer mode, to transmit the 4FSK symbols
     * written with writeSymbols() at 4800 symbols/s, and start its own slot
     * timing: the first timeslot interrupt comes within 30 ms.
     *
     * @param idle: SYMBOL_HALF_BYTES bytes of idle symbols, written to both
     * TX RAM halves before the timing starts.
     */
    void startSymbolTx(const uint8_t *idle);

    /**
     * Leave physical layer mode, back to the FM receive set-up.
     */
    void stopSymbolTx();

    /**
     * Write one half of the physical layer TX RAM, page 2 0x00-0x23 or
     * 0x24-0x47: the symbols of one 30 ms slot, four per byte, and send it
     * in the next slot. Called at each timeslot interrupt, for the half
     * the next slot reads.
     *
     * @param half: TX RAM half, 0 or 1.
     * @param data: SYMBOL_HALF_BYTES bytes of packed symbols.
     */
    void writeSymbols(const uint8_t half, const uint8_t *data);

    /**
     * Start copying the output of the chip's FM demodulator to its RAM, two
     * halves of FM_COPY_HALF_SAMPLES samples at 8 kHz. The FM audio
     * feed-through to the speaker is off until stopFmCopy().
     */
    void startFmCopy();

    /**
     * Stop the FM copy, back to the FM receive set-up.
     */
    void stopFmCopy();

    /**
     * Read samples of the FM copy, page 2 from 0x030, 16-bit big endian,
     * the two halves one after the other.
     *
     * @param first: index of the first sample, from 0 to
     * 2 * FM_COPY_HALF_SAMPLES - 1.
     * @param data: destination, 2 bytes per sample.
     * @param count: number of samples.
     */
    void readFmCopy(const size_t first, uint8_t *data, const size_t count);

    /**
     * Read the system interrupt flags, register 0x82.
     *
     * @return the flags, HR_C6000_REG82_* bits.
     */
    inline uint8_t sysInterrupts()
    {
        return readCfgRegister(0x82);
    }

    /**
     * Clear system interrupt flags, register 0x83.
     *
     * @param flags: the flags to clear, HR_C6000_REG82_* bits.
     */
    inline void clearSysInterrupts(const uint8_t flags)
    {
        writeCfgRegister(0x83, flags);
    }

    /// Bytes in a TX RAM half: 144 symbols of 2 bits, one slot (RF 10.3).
    static constexpr size_t SYMBOL_HALF_BYTES = 36;
    /// Samples in an FM copy half, 32 ms at 8 kHz (RF 10.6).
    static constexpr size_t FM_COPY_HALF_SAMPLES = 256;

private:

    /**
     * Read consecutive registers with 16-bit addresses, in one burst.
     *
     * @param opMode: register page.
     * @param addr: first register address.
     * @param data: destination for the register values.
     * @param len: number of registers to read.
     */
    void readRegs16(const C6000_SpiOpModes opMode, const uint16_t addr,
                    uint8_t *data, const size_t len)
    {
        uint8_t cmd[3];

        cmd[0] = SPI_FLAGS_READ | SPI_FLAGS_EXTD
               | static_cast< uint8_t >(opMode);
        cmd[1] = addr & 0xFF;
        cmd[2] = (addr >> 8) & 0x07;

        ScopedChipSelect cs(uSpi, uCs);
        spi_send(uSpi, cmd, sizeof(cmd));
        spi_receive(uSpi, data, len);
    }

    /**
     * Back to the FM receive set-up of fmMode(), common to both sessions.
     */
    void fmReceive();

    /// Second TX RAM half, page 2 (RF 10.3).
    static constexpr uint8_t SYMBOL_HALF1_ADDR = 0x24;
    /// First FM copy sample, page 2 (RF 10.6).
    static constexpr uint16_t FM_COPY_ADDR = 0x030;

    uint8_t fmFilters; ///< Register 0x34 before the FM copy.
    uint8_t irqMask;   ///< Register 0x81 before the FM copy.

    /**
     * Write a register with 16-bit address.
     *
     * @param opMode: "operating mode" specifier, see datasheet for details.
     * @param addr: register address.
     * @param value: value to be written.
     */
    void writeReg16(const C6000_SpiOpModes opMode, const uint16_t addr, const uint8_t value)
    {
        uint8_t data[4];

        data[0] = SPI_FLAGS_EXTD | static_cast< uint8_t >(opMode);
        data[2] = (addr >> 8) & 0x07;
        data[1] = addr & 0xFF;
        data[3] = value;

        ScopedChipSelect cs(uSpi, uCs);
        spi_send(uSpi, data, 4);
    }

    /**
     * Read a register with 16-bit address.
     *
     * @param opMode: "operating mode" specifier, see datasheet for details.
     * @param addr: register address.
     * @return: value read from the register.
     */
    uint8_t readReg16(const C6000_SpiOpModes opMode, const uint16_t addr)
    {
        uint8_t data[3];
        uint8_t value[1];

        data[0] = SPI_FLAGS_READ | SPI_FLAGS_EXTD
                | static_cast< uint8_t >(opMode);
        data[2] = (addr >> 8) & 0x07;
        data[1] = addr & 0xFF;

        ScopedChipSelect cs(uSpi, uCs);
        spi_send(uSpi, data, sizeof(data));
        spi_receive(uSpi, value, 1);

        return value[0];
    }
};

#endif /* HRC6000_H */
