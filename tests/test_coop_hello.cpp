// SPDX-FileCopyrightText: Copyright 2026 bbport contributors
// SPDX-License-Identifier: GPL-2.0-or-later
// The server link's party hello (gpu/bbnet20/shlink/coop_hello.h) against the bytes protoc makes
// of Yharnam Together's server/coop/coop.proto at 5cef8e0c (protoc --encode=bbcoop.Envelope).

#include <string>
#include <vector>

#include "gtest_lite.h"

#include "coop_hello.h"

using namespace Libraries::Net;

namespace {

std::vector<u8> Bytes(std::initializer_list<int> list) {
    std::vector<u8> bytes;
    for (const int b : list) {
        bytes.push_back(static_cast<u8>(b));
    }
    return bytes;
}

} // namespace

// hello { protocol: 8 party: "a:b" member: "6869" run: 3 }
TEST(CoopHello, AHelloIsProtocsEnvelope) {
    const auto encoded = CoopHello::EncodeHello({.party = "a:b", .member = "6869", .run = 3});
    EXPECT_EQ(encoded, Bytes({0x0a, 0x0f, 0x08, 0x08, 0x12, 0x03, 0x61, 0x3a, 0x62, 0x1a, 0x04,
                              0x36, 0x38, 0x36, 0x39, 0x20, 0x03}));
}

// hello { protocol: 8 party: "party:s3cret" member: "706c6179657231" run: 2147483649 host: true }
TEST(CoopHello, ALongRunAndTheHostFlag) {
    const auto encoded = CoopHello::EncodeHello(
        {.party = "party:s3cret", .member = "706c6179657231", .run = 0x80000001u, .host = true});
    EXPECT_EQ(encoded,
              Bytes({0x0a, 0x28, 0x08, 0x08, 0x12, 0x0c, 0x70, 0x61, 0x72, 0x74, 0x79, 0x3a, 0x73,
                     0x33, 0x63, 0x72, 0x65, 0x74, 0x1a, 0x0e, 0x37, 0x30, 0x36, 0x63, 0x36, 0x31,
                     0x37, 0x39, 0x36, 0x35, 0x37, 0x32, 0x33, 0x31, 0x20, 0x81, 0x80, 0x80, 0x80,
                     0x08, 0x28, 0x01}));
}

// welcome { accepted: true text: "ok" epoch: 5 }
TEST(CoopHello, AWelcomeDecodes) {
    const auto welcome =
        CoopHello::DecodeWelcome(Bytes({0x12, 0x08, 0x08, 0x01, 0x12, 0x02, 0x6f, 0x6b, 0x18, 0x05}));
    ASSERT_TRUE(welcome.has_value());
    EXPECT_TRUE(welcome->accepted);
    EXPECT_EQ(welcome->text, std::string{"ok"});
}

TEST(CoopHello, ARefusalAndOtherMessages) {
    // welcome { text: "no party key or member name" }: accepted absent is false.
    std::vector<u8> refusal = Bytes({0x12, 0x1d, 0x12, 0x1b});
    const std::string text = "no party key or member name";
    refusal.insert(refusal.end(), text.begin(), text.end());
    const auto welcome = CoopHello::DecodeWelcome(refusal);
    ASSERT_TRUE(welcome.has_value());
    EXPECT_FALSE(welcome->accepted);
    EXPECT_EQ(welcome->text, text);
    // entries {} (field 5) is not a welcome; a hello neither.
    EXPECT_FALSE(CoopHello::DecodeWelcome(Bytes({0x2a, 0x00})).has_value());
    EXPECT_FALSE(CoopHello::DecodeWelcome(CoopHello::EncodeHello({.party = "a:b"})).has_value());
    // Cut short: nothing.
    EXPECT_FALSE(CoopHello::DecodeWelcome(Bytes({0x12, 0x08, 0x08, 0x01})).has_value());
    EXPECT_FALSE(CoopHello::DecodeWelcome(Bytes({0x12, 0x02, 0x08, 0xff})).has_value());
}

GTEST_LITE_MAIN
