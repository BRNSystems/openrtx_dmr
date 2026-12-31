/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cerrno>
#include <string>
#include <vector>

#include "core/aes256.h"

using Bytes = std::vector<uint8_t>;

static Bytes unhex(const std::string &text)
{
    Bytes out;
    for (size_t i = 0; i < text.size(); i += 2)
        out.push_back((uint8_t)std::stoul(text.substr(i, 2), nullptr, 16));
    return out;
}

TEST_CASE("AES-256 encrypts the block of FIPS 197, C.3", "[aes]")
{
    struct aes256 aes;
    Bytes block = unhex("00112233445566778899aabbccddeeff");

    aes256_init(&aes, unhex("000102030405060708090a0b0c0d0e0f"
                            "101112131415161718191a1b1c1d1e1f")
                          .data());
    aes256_encrypt(&aes, block.data());
    REQUIRE(block == unhex("8ea2b7ca516745bfeafc49904b496089"));
}

TEST_CASE("AES-256 expands the key of FIPS 197, A.3", "[aes]")
{
    struct aes256 aes;

    aes256_init(&aes, unhex("603deb1015ca71be2b73aef0857d7781"
                            "1f352c073b6108d72d9810a30914dff4")
                          .data());
    // w8, w9 and the last one, w59; there the first byte is the highest
    REQUIRE(aes.round[8] == 0x1154a39b);
    REQUIRE(aes.round[9] == 0xaf25698e);
    REQUIRE(aes.round[59] == 0x1e636c70);
}

/// A case of the NIST CAVP file VTT256.rsp: 32 bytes of extra data, 24 of text.
struct Vector {
    const char *key, *nonce, *extra, *text, *sealed;
    size_t tagLen;
};

static const Vector vectors[] = {
    { "9074b1ae4ca3342fe5bf6f14bcf2f27904f0b15179d95a654f61e699692e6f71",
      "2e1e0132468500d4bd47862563",
      "3c5f5404370abdcb1edde99de60d0682c600b034e063b7d3237723da70ab7552",
      "239029f150bccbd67edbb67f8ae456b4ea066a4beee065f9",
      "9c8d5dd227fd9f81237601830afee4f0115636c8e5d5fd743cb9afed", 4 },
    { "bae73483de27b581a7c13f178a6d7bda168c1b4a1cb9180512a13e3ab914eb61",
      "daf54faef6e4fc7867624b76f2",
      "7022eaa52c9da821da72d2edd98f6b91dfe474999b75b34699aeb38465f70c1c",
      "28ef408d57930086011b167ac04b866e5b58fe6690a0b9c3",
      "356367c6cee4453658418d9517f7c6faddcd7c65aef460138cf050f48c505151", 8 },
    { "bae73483de27b581a7c13f178a6d7bda168c1b4a1cb9180512a13e3ab914eb61",
      "daf54faef6e4fc7867624b76f2",
      "a61b6c1f0293a7c35520abf158a995e5ae59b43ec5f38ff6fd6529970c9f83ac",
      "1c5ad37d2a55afbc390b27cde0c42d6651fe191239bfaa27",
      "01d6f436b322ea0c6051bc2237786df2d76b9b1107eb73f76bca352f92f383e1", 8 },
    { "60823b64e0b2da3a7eb772bd5941c534e6ff94ea96b564e2b38f82c78bb54522",
      "48526f1bffc97dd65e42906983",
      "fab62b3e5deda7a9c1128663cc81c44b74ab1bfe70bc1c9dec7c7fd08173b80a",
      "a8be794613835c4366e75817d228438f011a2ec8a86f9797",
      "cc3efe04d84a4ec5cb6a6c28dc2c2d386a359d9550dbdec963ddd56464aed6d0"
      "613159d1aa181dcb",
      16 },
};

TEST_CASE("CCM seals and opens the vectors of NIST", "[aes]")
{
    for (const Vector &v : vectors) {
        CAPTURE(v.text);
        struct aes256 aes;
        const Bytes nonce = unhex(v.nonce);
        Bytes extra = unhex(v.extra);
        const Bytes text = unhex(v.text);
        const Bytes sealed = unhex(v.sealed);
        const struct aesCcm ccm = { &aes, nonce.data(), extra.data(),
                                    extra.size(), v.tagLen };
        Bytes data = text;
        data.resize(text.size() + v.tagLen);

        aes256_init(&aes, unhex(v.key).data());
        aesCcm_seal(&ccm, data.data(), text.size(), &data[text.size()]);
        REQUIRE(data == sealed);

        REQUIRE(aesCcm_open(&ccm, data.data(), text.size(), &data[text.size()])
                == 0);
        REQUIRE(Bytes(data.begin(), data.begin() + text.size()) == text);

        // Any bit changed, of text, tag or extra data
        for (size_t i = 0; i < (8 * sealed.size()); i++) {
            data = sealed;
            data[i / 8] ^= 1 << (i % 8);
            REQUIRE(
                aesCcm_open(&ccm, data.data(), text.size(), &data[text.size()])
                == -EBADMSG);
            // Nothing of the text is left
            REQUIRE(Bytes(data.begin(), data.begin() + text.size())
                    == Bytes(text.size(), 0));
        }
        extra[31] ^= 1;
        data = sealed;
        REQUIRE(aesCcm_open(&ccm, data.data(), text.size(), &data[text.size()])
                == -EBADMSG);
    }
}
