#pragma once
// The single LeviLamina custom packet shared by WorldAtlas (client) and
// WorldAtlasServer. Both targets include this header so the packet id LL derives
// from the type name matches. It carries one opaque protocol frame (common/atlas/Protocol.h).

#include <cstdint>
#include <utility>
#include <vector>

#include "ll/api/network/packet/Packet.h"
#include "mc/deps/core/utility/BinaryStream.h"
#include "mc/deps/core/utility/ReadOnlyBinaryStream.h"

#include "atlas/Protocol.h"

namespace atlas {

class AtlasPacket : public ll::network::PacketBase<AtlasPacket> {
public:
    // Players without the mod (or servers without the plugin) keep working.
    static constexpr bool Optional = true;

    std::vector<std::uint8_t> frame;

    AtlasPacket() = default;
    explicit AtlasPacket(std::vector<std::uint8_t> payload) : frame(std::move(payload)) {}

    void write(::BinaryStream& stream) const override {
        stream.writeUnsignedVarInt(static_cast<uint>(frame.size()), nullptr, nullptr);
        if (!frame.empty()) stream.write(reinterpret_cast<char const*>(frame.data()), static_cast<uint64>(frame.size()));
    }

    [[nodiscard]] ::Bedrock::Result<void> read(::ReadOnlyBinaryStream& stream) override {
        auto length = stream.getUnsignedVarInt();
        if (!length) return nonstd::make_unexpected(length.error());
        if (*length == 0 || *length > proto::kMaxFrameBytes)
            return nonstd::make_unexpected(Bedrock::ErrorInfo<std::error_code>{std::make_error_code(std::errc::value_too_large)});
        frame.assign(*length, 0);
        return stream.read(frame.data(), static_cast<uint64>(*length));
    }
};

} // namespace atlas
