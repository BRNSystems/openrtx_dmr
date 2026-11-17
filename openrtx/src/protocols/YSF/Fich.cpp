/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * Field layout of MMDVMHost (https://github.com/g4klx/MMDVMHost, YSFFICH.cpp)
 * and of the defaults of MMDVM_CM (https://github.com/nostar/MMDVM_CM,
 * YSF2DMR/YSF2DMR.ini): octet 0 FI(2) CS(2) CM(2) BN(2), octet 1 BT(2) FN(3)
 * FT(3), octet 2 Dev(1) MR(3) VoIP(1) DT(2), octet 3 SQL(1) SQ/DG-ID(7).
 */

#include "protocols/YSF/Fich.hpp"

using namespace YSF;

enum fichField {
    FI_SHIFT = 6,
    CS_SHIFT = 4,
    FN_SHIFT = 3,
    FN_MASK = 0x38,
    FT_MASK = 0x07,
    DT_MASK = 0x03,
    DG_ID_MASK = 0x7F,
    CS_DEFAULT = 2, ///< Callsign information, as Yaesu radios send.
    FT_DEFAULT = 6, ///< Seven frames per superframe in V/D mode 2.
};

Fich::Fich()
{
    reset();
}

Fich::~Fich()
{
}

void Fich::reset()
{
    info.fill(0x00);
    info[0] = CS_DEFAULT << CS_SHIFT;
    setFrameType(FrameType::COMMUNICATIONS);
    setFrameTotal(FT_DEFAULT);
    setDataType(DataType::VD_MODE2);
}

void Fich::setData(const std::array<uint8_t, SIZE> &data)
{
    info = data;
}

FrameType Fich::frameType() const
{
    return static_cast<FrameType>(info[0] >> FI_SHIFT);
}

void Fich::setFrameType(const FrameType type)
{
    info[0] = (info[0] & 0x3F) | (static_cast<uint8_t>(type) << FI_SHIFT);
}

uint8_t Fich::frameNumber() const
{
    return (info[1] & FN_MASK) >> FN_SHIFT;
}

void Fich::setFrameNumber(const uint8_t number)
{
    info[1] = (info[1] & ~FN_MASK) | ((number << FN_SHIFT) & FN_MASK);
}

uint8_t Fich::frameTotal() const
{
    return info[1] & FT_MASK;
}

void Fich::setFrameTotal(const uint8_t total)
{
    info[1] = (info[1] & ~FT_MASK) | (total & FT_MASK);
}

DataType Fich::dataType() const
{
    return static_cast<DataType>(info[2] & DT_MASK);
}

void Fich::setDataType(const DataType type)
{
    info[2] = (info[2] & ~DT_MASK) | static_cast<uint8_t>(type);
}

uint8_t Fich::dgId() const
{
    return info[3] & DG_ID_MASK;
}

void Fich::setDgId(const uint8_t id)
{
    info[3] = (info[3] & ~DG_ID_MASK) | (id & DG_ID_MASK);
}
