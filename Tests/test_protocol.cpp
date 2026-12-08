#include <gtest/gtest.h>

#include "Map/Viewport.h"
#include "Network/Connection.h"
#include "Network/NetworkMessage.h"
#include "Protocol/Protocol.h"

using namespace g2d;

TEST(NetworkMessage, WriteReadAndOpcode) {
    auto w = message(ServerOp::TextMessage);
    w.addByte(3);
    w.add<uint16_t>(0xBEEF);
    w.add<uint32_t>(0xDEADBEEF);
    w.addString("hello");
    w.addPosition({1000, 2000, 7});
    ASSERT_EQ(w.size(), 4u + 1 + 2 + 4 + 2 + 5 + 5);
    NetworkMessage r(w.data());
    EXPECT_EQ(r.getOpcode(), uint32_t(ServerOp::TextMessage));
    EXPECT_EQ(r.getByte(), 3);
    EXPECT_EQ(r.get<uint16_t>(), 0xBEEF);
    EXPECT_EQ(r.get<uint32_t>(), 0xDEADBEEFu);
    EXPECT_EQ(r.getString(), "hello");
    EXPECT_EQ(r.getPosition(), (Position{1000, 2000, 7}));
    EXPECT_NO_THROW(r.expectEnd());
    EXPECT_THROW(r.getByte(), ProtocolError);
}

TEST(NetworkMessage, RejectsBadInput) {
    NetworkMessage w;
    w.add<uint16_t>(500);  // string length larger than data
    NetworkMessage r(w.data());
    EXPECT_THROW(r.getString(), ProtocolError);
    NetworkMessage w2;
    w2.addString(std::string(100, 'x'));
    NetworkMessage r2(w2.data());
    EXPECT_THROW(r2.getString(10), ProtocolError);
}

TEST(Framing, FragmentationAndChecksum) {
    std::vector<uint8_t> big(MAX_FRAME_PAYLOAD * 2 + 123);
    for (size_t i = 0; i < big.size(); ++i) {
        big[i] = uint8_t(i * 7);
    }
    auto frames = splitIntoFrames(big);
    ASSERT_EQ(frames.size(), 3u);
    FrameAssembler a;
    std::vector<uint8_t> out;
    for (size_t i = 0; i < frames.size(); ++i) {
        auto& f = frames[i];
        const size_t len = f[0] | (f[1] << 8);
        uint32_t sum = 0;
        for (int k = 0; k < 4; ++k) {
            sum |= uint32_t(f[3 + k]) << (8 * k);
        }
        EXPECT_EQ(a.push(f[2], sum, f.data() + FRAME_HEADER, len, out), i + 1 == frames.size());
    }
    EXPECT_EQ(out, big);
    // corrupted payload is rejected
    auto f = splitIntoFrames({1, 2, 3})[0];
    f[FRAME_HEADER] ^= 0xFF;
    uint32_t sum = 0;
    for (int k = 0; k < 4; ++k) {
        sum |= uint32_t(f[3 + k]) << (8 * k);
    }
    FrameAssembler b;
    EXPECT_THROW(b.push(f[2], sum, f.data() + FRAME_HEADER, 3, out), std::runtime_error);
    EXPECT_EQ(adler32(reinterpret_cast<const uint8_t*>("Wikipedia"), 9), 0x11E60398u);
}

TEST(Protocol, AreaEncodeDecodeRoundTrip) {
    ItemTypes types;
    for (uint16_t id : {1, 2, 3}) {
        ItemType t;
        t.id = id;
        t.kind = id == 1 ? ItemKind::Ground : ItemKind::Common;
        types.add(t);
    }
    Map m;
    m.width = 100;
    m.height = 100;
    for (int x = 0; x < 100; x += 3) {
        for (int y = 0; y < 100; y += 2) {
            for (int z : {5, 7}) {
                auto& t = m.getOrCreateTile({uint16_t(x), uint16_t(y), uint8_t(z)});
                t.addItem(Item(1), types);
                if (x % 2) {
                    t.addItem(Item(2, 5), types);
                }
            }
        }
    }
    CreatureInfo ci;
    ci.id = 42;
    ci.name = "Bob";
    m.getTile({51, 50, 7}) ? (void)0 : (void)m.getOrCreateTile({51, 50, 7});
    m.getTile({51, 50, 7})->addCreature(42);
    auto lookup = [&](uint32_t id) -> const CreatureInfo* { return id == 42 ? &ci : nullptr; };
    const Position c{50, 50, 7};
    NetworkMessage w;
    encodeArea(w, m, c.x - VIEW_LEFT, c.y - VIEW_TOP, c.z, VIEW_W, VIEW_H, lookup);
    NetworkMessage r(w.data());
    size_t count = 0, nonEmpty = 0;
    bool sawCreature = false;
    decodeArea(r, c.x - VIEW_LEFT, c.y - VIEW_TOP, c.z, VIEW_W, VIEW_H, [&](const Position& p, NetTile&& t) {
        ++count;
        const Tile* src = m.getTile(p);
        if (!t.items.empty()) {
            ++nonEmpty;
            ASSERT_NE(src, nullptr);
            ASSERT_EQ(src->items().size(), t.items.size());
            EXPECT_TRUE(canSee(c, p));
        }
        for (auto& cr : t.creatures) {
            sawCreature |= cr.id == 42 && cr.name == "Bob";
        }
    });
    r.expectEnd();
    EXPECT_EQ(count, size_t(VIEW_W * VIEW_H * 8));
    EXPECT_EQ(nonEmpty, 6u * 7u * 2u);  // grid every 3rd x, 2nd y on floors 5 and 7
    EXPECT_TRUE(sawCreature);
}
