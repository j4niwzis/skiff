// SPDX-License-Identifier: AGPL-3.0-only
// Out-of-line bolt serialization/deserialization for skiff.wire messages.
module skiff.wire.proto;

import std;
import bolt;

namespace skiff::wire {

std::vector<std::byte> encodeClientMsg(const ClientMsg &msg) {
  return bolt::write(msg);
}

std::expected<ClientMsg, bolt::error> decodeClientMsg(std::span<const std::byte> bytes) {
  return bolt::try_read<ClientMsg>(bytes, kWireLimits);
}

std::vector<std::byte> encodeServerMsg(const ServerMsg &msg) {
  return bolt::write(msg);
}

std::expected<ServerMsg, bolt::error> decodeServerMsg(std::span<const std::byte> bytes) {
  return bolt::try_read<ServerMsg>(bytes, kWireLimits);
}

} // namespace skiff::wire
