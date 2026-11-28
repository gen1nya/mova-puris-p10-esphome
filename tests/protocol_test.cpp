// Host test. Optional stdin rows: decimal milliseconds followed by one incoming hex frame.
#include "../components/puris_p10/protocol.h"

#include <algorithm>
#include <cassert>
#include <iostream>
#include <map>
#include <numeric>
#include <string>
#include <vector>

using Bytes = std::vector<uint8_t>;
using Property = std::pair<unsigned, unsigned>;
class Peer : public esphome::puris_p10::Protocol {
 public:
  std::map<Property, unsigned> values;
  std::vector<Bytes> sent;
  unsigned reports{0};

  void feed(const Bytes &bytes, uint32_t time) {
    for (auto byte : bytes) receive(byte, time);
  }

 private:
  void transmit(const uint8_t *p, size_t len) override {
    assert(p[0] == 0xac && p[2] + (p[3] << 8) + 6u == len);
    const uint16_t sum = std::accumulate(p + 1, p + len - 2, 0u);
    assert(sum == p[len - 2] + (p[len - 1] << 8));
    sent.emplace_back(p, p + len);
  }
  int8_t signal_strength() override { return -48; }
  void property(uint8_t s, uint8_t id, uint16_t v) override { values[{s, id}] = v; }
  void end_report() override { ++reports; }
};

static Bytes frame(uint8_t type, Bytes payload = {}) {
  if (payload.size() % 2) payload.push_back(0);
  Bytes bytes{0xac, type, uint8_t(payload.size()), 0};
  bytes.insert(bytes.end(), payload.begin(), payload.end());
  const unsigned sum = std::accumulate(bytes.begin() + 1, bytes.end(), 0u);
  bytes.push_back(uint8_t(sum));
  bytes.push_back(uint8_t(sum >> 8));
  return bytes;
}

static void exercise_commands() {
  Peer peer;
  assert(!peer.request_power(true, 0));
  peer.feed(frame(1), 100);
  assert(peer.sent.back()[5] == 1);
  peer.feed(frame(2), 101);
  assert(peer.sent.back() == frame(2, {1, 1, 1, 0, 0, 1, 4, 0, 0, 2, 2, 0, 0, 2, 21, 0, 0}));
  peer.feed(frame(4, {1, 1, 1, 0, 0, 0, 1, 4, 4, 0, 0, 2, 2, 29, 0, 0, 2, 21, 1, 0, 0}), 110);
  assert(peer.sent.back() == frame(4, {0}));
  assert(peer.values.at({1, 1}) == 0 && peer.values.at({1, 4}) == 4);
  assert(peer.values.at({2, 2}) == 29 && peer.values.at({2, 21}) == 1);
  peer.feed(frame(1), 200);
  assert(peer.sent.back()[5] == 0);
  assert(!peer.request_mode(5, 205));
  assert(peer.request_power(true, 210));
  assert(peer.request_mode(2, 211));
  assert(peer.request_mode(3, 212));
  peer.feed(frame(1), 220);
  assert(peer.sent.back()[5] == 1);
  peer.feed(frame(2), 221);
  peer.feed(frame(2), 222);
  assert(peer.sent.back() == frame(2, {0, 1, 1, 1, 0}));
  assert(peer.sent[peer.sent.size() - 2] == peer.sent.back());
  peer.feed(frame(4, {0, 1, 1, 1, 0, 0}), 230);
  assert(peer.values.at({1, 1}) == 0);  // A set echo never changes the HA state.
  peer.feed(frame(5, {0, 1, 1, 1, 0, 1, 4, 4, 0}), 232);
  peer.feed(frame(1), 240);
  peer.feed(frame(2), 241);
  assert(peer.sent.back() == frame(2, {0, 1, 4, 3, 0}));
  peer.feed(frame(4, {0, 1, 4, 3, 0, 0}), 245);
  peer.feed(frame(5, {0, 1, 1, 1, 0, 1, 4, 3, 0}), 250);
  assert(peer.values.at({1, 4}) == 3);
  peer.feed(frame(1), 260);
  assert(peer.sent.back()[5] == 0);
  assert(peer.request_power(false, 261));
  peer.feed(frame(0), 262);
  peer.feed(frame(1), 270);
  peer.feed(frame(2), 271);
  assert(peer.sent.back()[4] == 1);  // MCU restart discards stale writes.
  assert(!peer.request_power(true, 3000));
}

static void exercise_decoder() {
  Peer peer;
  peer.feed({0x24, 0xac, 0x05, 0xfe, 0xff}, 10);
  auto bad = frame(5, {0, 1, 4, 3, 0});
  bad.back() ^= 1;
  peer.feed(bad, 20);
  assert(peer.reports == 0 && peer.sent.empty());
  peer.feed({0xac, 5, 0x80, 0}, 30);  // Incomplete frame expires.
  peer.feed(frame(5, {0, 1, 4, 2, 0}), 145);
  assert(peer.values.at({1, 4}) == 2);
  peer.feed(frame(5, {0, 1, 4, 3, 0, 42}), 150);  // Invalid padding.
  assert(peer.sent.back() == frame(5, {1}) && peer.values.at({1, 4}) == 2);
  peer.feed(frame(4, {1, 1, 4, 1, 0, 1}), 160);  // Read result with an error.
  assert(peer.values.at({1, 4}) == 2);
  peer.feed(frame(1), 170);
  peer.feed(frame(1), 171);
  assert(peer.sent[peer.sent.size() - 2] == peer.sent.back());
}

int main() {
  exercise_commands();
  exercise_decoder();
  Peer replay;
  uint32_t ms;
  std::string hex;
  while (std::cin >> ms >> hex) {
    assert(hex.size() % 2 == 0);
    Bytes bytes;
    for (size_t i = 0; i < hex.size(); i += 2) bytes.push_back(std::stoul(hex.substr(i, 2), nullptr, 16));
    replay.sent.clear();
    auto reports = replay.reports;
    replay.feed(bytes, ms);
    if (bytes[1] == 4 || bytes[1] == 5) {
      assert(replay.reports == reports + 1 && replay.sent.size() == 1);
      assert(replay.sent.back() == frame(bytes[1], {0}));
      for (const Property p : {Property{1, 1}, {1, 4}, {2, 2}, {2, 21}})
        std::cout << (replay.values.count(p) ? int(replay.values.at(p)) : -1) << ' ';
      std::cout << '\n';
    } else if (bytes[1] == 1) {
      assert(replay.sent.size() == 1 && replay.sent.back()[1] == 1 && replay.sent.back()[2] == 8);
    }
  }
}
