#include "Map/Viewport.h"
#include "Network/Connection.h"
#include "Network/NetworkMessage.h"
#include "Protocol/Protocol.h"

#include <gtest/gtest.h>

using namespace g2d;

TEST(NetworkMessage, WriteReadAndOpcode)
{
	auto outgoingMessage = message(ServerOp::TextMessage);
	outgoingMessage.addByte(3);
	outgoingMessage.add<uint16_t>(0xBEEF);
	outgoingMessage.add<uint32_t>(0xDEADBEEF);
	outgoingMessage.addString("hello");
	outgoingMessage.addPosition({1000, 2000, 7});
	ASSERT_EQ(outgoingMessage.size(), 4u + 1 + 2 + 4 + 2 + 5 + 5);
	NetworkMessage incomingMessage(outgoingMessage.data());
	EXPECT_EQ(incomingMessage.getOpcode(), uint32_t(ServerOp::TextMessage));
	EXPECT_EQ(incomingMessage.getByte(), 3);
	EXPECT_EQ(incomingMessage.get<uint16_t>(), 0xBEEF);
	EXPECT_EQ(incomingMessage.get<uint32_t>(), 0xDEADBEEFu);
	EXPECT_EQ(incomingMessage.getString(), "hello");
	EXPECT_EQ(incomingMessage.getPosition(), (Position{1000, 2000, 7}));
	EXPECT_NO_THROW(incomingMessage.expectEnd());
	EXPECT_THROW(incomingMessage.getByte(), ProtocolError);
}

TEST(NetworkMessage, RejectsBadInput)
{
	NetworkMessage written;
	written.add<uint16_t>(500); // string length larger than data
	NetworkMessage reader(written.data());
	EXPECT_THROW(reader.getString(), ProtocolError);
	NetworkMessage secondWritten;
	secondWritten.addString(std::string(100, 'x'));
	NetworkMessage secondReader(secondWritten.data());
	EXPECT_THROW(secondReader.getString(10), ProtocolError);
}

TEST(Framing, FragmentationAndChecksum)
{
	std::vector<uint8_t> big(MAX_FRAME_PAYLOAD * 2 + 123);
	for (size_t i = 0; i < big.size(); ++i) {
		big[i] = uint8_t(i * 7);
	}
	auto frames = splitIntoFrames(big);
	ASSERT_EQ(frames.size(), 3u);
	FrameAssembler assembler;
	std::vector<uint8_t> out;
	for (size_t i = 0; i < frames.size(); ++i) {
		auto& frame = frames[i];
		const size_t length = frame[0] | (frame[1] << 8);
		uint32_t sum = 0;
		for (int k = 0; k < 4; ++k) {
			sum |= uint32_t(frame[3 + k]) << (8 * k);
		}
		EXPECT_EQ(assembler.push(frame[2], sum, frame.data() + FRAME_HEADER, length, out), i + 1 == frames.size());
	}
	EXPECT_EQ(out, big);
	// corrupted payload is rejected
	auto frame = splitIntoFrames({1, 2, 3})[0];
	frame[FRAME_HEADER] ^= 0xFF;
	uint32_t sum = 0;
	for (int k = 0; k < 4; ++k) {
		sum |= uint32_t(frame[3 + k]) << (8 * k);
	}
	FrameAssembler secondAssembler;
	EXPECT_THROW(secondAssembler.push(frame[2], sum, frame.data() + FRAME_HEADER, 3, out), std::runtime_error);
	EXPECT_EQ(adler32(reinterpret_cast<const uint8_t*>("Wikipedia"), 9), 0x11E60398u);
}

TEST(Protocol, AreaEncodeDecodeRoundTrip)
{
	ItemTypes types;
	for (uint16_t id : {1, 2, 3}) {
		ItemType itemType;
		itemType.id = id;
		itemType.kind = id == 1 ? ItemKind::Ground : ItemKind::Common;
		types.add(itemType);
	}
	Map map;
	for (int x = 0; x < 100; x += 3) {
		for (int y = 0; y < 100; y += 2) {
			for (int z : {5, 7}) {
				auto& tile = map.getOrCreateTile({uint16_t(x), uint16_t(y), uint8_t(z)});
				tile.addItem(Item(1), types);
				if (x % 2) {
					tile.addItem(Item(2, 5), types);
				}
			}
		}
	}
	CreatureInfo creatureInfo;
	creatureInfo.id = 42;
	creatureInfo.name = "Bob";
	map.getTile({51, 50, 7}) ? (void)0 : (void)map.getOrCreateTile({51, 50, 7});
	map.getTile({51, 50, 7})->addCreature(42);
	CreatureEncoder lookup{[&](uint32_t id) -> const CreatureInfo* { return id == 42 ? &creatureInfo : nullptr; }, {}};
	const Position center{50, 50, 7};
	NetworkMessage written;
	encodeArea(written, map, center.x - VIEW_LEFT, center.y - VIEW_TOP, center.z, VIEW_WIDTH, VIEW_HEIGHT, lookup);
	NetworkMessage reader(written.data());
	size_t count = 0, nonEmpty = 0;
	bool sawCreature = false;
	decodeArea(reader, center.x - VIEW_LEFT, center.y - VIEW_TOP, center.z, VIEW_WIDTH, VIEW_HEIGHT,
	           [&](const Position& position, NetTile&& decodedTile) {
		           ++count;
		           const Tile* sourceTile = map.getTile(position);
		           if (!decodedTile.items.empty()) {
			           ++nonEmpty;
			           ASSERT_NE(sourceTile, nullptr);
			           ASSERT_EQ(sourceTile->items().size(), decodedTile.items.size());
			           EXPECT_TRUE(canSee(center, position));
		           }
		           for (auto& creature : decodedTile.creatures) {
			           sawCreature |= !creature.known && creature.info.id == 42 && creature.info.name == "Bob";
		           }
	           });
	reader.expectEnd();
	EXPECT_EQ(count, size_t(VIEW_WIDTH * VIEW_HEIGHT * 8));
	EXPECT_EQ(nonEmpty, 6u * 7u * 2u); // grid every 3rd x, 2nd y on floors 5 and 7
	EXPECT_TRUE(sawCreature);
}

TEST(Protocol, KnownCreatureSendsOnlyTheId)
{
	CreatureInfo wolf;
	wolf.id = 7;
	wolf.name = "Wolf";
	wolf.type = CreatureType::Monster;
	wolf.outfit = 3;
	wolf.direction = Direction::West;
	wolf.health = 40;
	NetworkMessage unknownMessage, knownMessage;
	writeCreature(unknownMessage, wolf, false, 5);
	writeCreature(knownMessage, wolf, true);
	EXPECT_LT(knownMessage.size(), unknownMessage.size());

	NetworkMessage unknownReader(unknownMessage.data());
	const NetCreature unknownCreature = readCreature(unknownReader);
	EXPECT_FALSE(unknownCreature.known);
	EXPECT_EQ(unknownCreature.forget, 5u);
	EXPECT_EQ(unknownCreature.info.name, "Wolf");
	EXPECT_EQ(unknownCreature.info.type, CreatureType::Monster);

	NetworkMessage knownReader(knownMessage.data());
	const NetCreature knownCreature = readCreature(knownReader);
	EXPECT_TRUE(knownCreature.known);
	EXPECT_EQ(knownCreature.info.id, 7u);
	EXPECT_TRUE(knownCreature.info.name.empty());
	EXPECT_EQ(knownCreature.info.direction, Direction::West);
	EXPECT_EQ(knownCreature.info.health, 40);
}
