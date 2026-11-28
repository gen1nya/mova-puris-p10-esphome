#include "protocol.h"

#include <algorithm>
#include <cstring>

namespace esphome::puris_p10 {

static uint16_t le16(const uint8_t *p) { return uint16_t(p[0]) | (uint16_t(p[1]) << 8); }

static uint16_t checksum(const uint8_t *data, size_t size) {
  uint16_t sum = 0;
  for (size_t i = 0; i < size; ++i) sum += data[i];
  return sum;
}

void Protocol::receive(uint8_t byte, uint32_t now) {
  if (now - last_byte_ > 100) used_ = 0;
  last_byte_ = now;
  if (used_ == 0 && byte != 0xac) return;
  input_[used_++] = byte;
  while (used_ >= 4) {
    const size_t size = le16(input_.data() + 2);
    const size_t total = size + 6;
    if (size % 2 == 0 && total <= input_.size()) {
      if (used_ < total) return;
      if (le16(input_.data() + total - 2) == checksum(input_.data() + 1, size + 3)) {
        dispatch(input_[1], input_.data() + 4, size, now);
        used_ -= total;
        std::memmove(input_.data(), input_.data() + total, used_);
        if (!used_ || input_[0] == 0xac) continue;
      }
    }
    const auto next = std::find(input_.begin() + 1, input_.begin() + used_, 0xac);
    used_ = size_t(input_.begin() + used_ - next);
    std::memmove(input_.data(), input_.data() + (next - input_.begin()), used_);
  }
}

void Protocol::reply(uint8_t type, const uint8_t *data, size_t size) {
  // Largest outgoing payload is the snapshot query (17 bytes plus padding).
  uint8_t frame[24]{0xac, type};
  const size_t padded = (size + 1) & ~size_t{1};
  if (padded > sizeof(frame) - 6) return;
  frame[2] = uint8_t(padded);
  if (size) std::memcpy(frame + 4, data, size);
  const auto sum = checksum(frame + 1, padded + 3);
  frame[4 + padded] = uint8_t(sum);
  frame[5 + padded] = uint8_t(sum >> 8);
  transmit(frame, padded + 6);
}

void Protocol::reset_link() {
  queued_ = 0;
  inflight_ = {};
  polling_ = false;
  need_snapshot_ = true;
  snapshot_sent_ = false;
}

bool Protocol::request_power(bool power, uint32_t now) { return enqueue(1, power, now); }

bool Protocol::request_mode(uint8_t mode, uint32_t now) {
  return mode >= 1 && mode <= 4 && enqueue(4, mode, now);
}

bool Protocol::enqueue(uint8_t id, uint8_t value, uint32_t now) {
  if (!polling_ || now - last_poll_ > 1500) return false;
  // Keep the most recent unsent request for each property, in request order.
  for (size_t i = 0; i < queued_; ++i) {
    if (queue_[i].id == id) {
      std::move(queue_.begin() + i + 1, queue_.begin() + queued_, queue_.begin() + i);
      --queued_;
      break;
    }
  }
  queue_[queued_++] = {id, value, now};
  return true;
}

void Protocol::heartbeat(uint32_t now) {
  if (polling_ && now - last_poll_ > 1500) reset_link();
  last_poll_ = now;
  polling_ = true;
  if (inflight_.id && now - inflight_.time > 1500) {
    inflight_ = {};
    need_snapshot_ = true;
  }
  while (queued_ && now - queue_[0].time > 3000) {
    queue_[0] = queue_[1];
    --queued_;
  }
  if (snapshot_sent_ && now - snapshot_time_ > 3000) snapshot_sent_ = false;
  const int8_t rssi = signal_strength();
  const bool pending = !inflight_.id && (queued_ || (need_snapshot_ && !snapshot_sent_));
  // Ready status uses 06 <pending> 01 01 05 02 c2 <RSSI>.
  const uint8_t status[]{uint8_t(rssi ? 6 : 3), uint8_t(pending), uint8_t(rssi != 0), 1, 5, 2, 0xc2,
                         uint8_t(rssi)};
  reply(1, status, sizeof(status));
}

void Protocol::fetch(uint32_t now) {
  if (!polling_ || now - last_poll_ > 1500) return;
  if (!inflight_.id && queued_) {
    inflight_ = queue_[0];
    inflight_.time = now;
    queue_[0] = queue_[1];
    --queued_;
  }
  if (inflight_.id) {
    // A repeated fetch before the result gets the same absolute set command.
    const uint8_t data[]{0, 1, inflight_.id, inflight_.value, 0};
    reply(2, data, sizeof(data));
  } else if (need_snapshot_ && !snapshot_sent_) {
    const uint8_t query[]{1, 1, 1, 0, 0, 1, 4, 0, 0, 2, 2, 0, 0, 2, 21, 0, 0};
    reply(2, query, sizeof(query));
    snapshot_time_ = now;
    snapshot_sent_ = true;
  }
}

bool Protocol::report(uint8_t type, const uint8_t *data, size_t size) {
  const size_t stride = type == 4 ? 5 : 4;
  if (size < 1 + stride || (type == 4 && data[0] > 1)) return false;
  const size_t count = (size - 1) / stride;
  const size_t end = 1 + count * stride;
  if (size != ((end + 1) & ~size_t{1}) || (end < size && data[end] != 0)) return false;
  bool power = false, mode = false;
  for (size_t offset = 1; offset < end; offset += stride) {
    const auto *p = data + offset;
    const uint16_t value = le16(p + 2);
    if (type == 4 && data[0] == 0) {
      // The set result is an acknowledgment. Publish only measured reports/readbacks.
      if (p[0] == 1 && inflight_.id && p[1] == inflight_.id && value == inflight_.value) {
        inflight_ = {};
        need_snapshot_ = true;
      }
      continue;
    }
    if (type == 4 && p[4] != 0) continue;
    property(p[0], p[1], value);
    power |= p[0] == 1 && p[1] == 1 && value <= 1;
    mode |= p[0] == 1 && p[1] == 4 && value >= 1 && value <= 4;
  }
  if (power && mode) need_snapshot_ = false;
  end_report();
  return true;
}

void Protocol::dispatch(uint8_t type, const uint8_t *data, size_t size, uint32_t now) {
  switch (type) {
    case 0:
      reset_link();
      reply(0);
      break;
    case 21:
      reply(21);
      break;
    case 1:
      if (!size) heartbeat(now);
      break;
    case 2:
      if (!size) fetch(now);
      break;
    case 4:
    case 5: {
      const uint8_t result = report(type, data, size) ? 0 : 1;
      reply(type, &result, 1);
      break;
    }
  }
}

}  // namespace esphome::puris_p10
