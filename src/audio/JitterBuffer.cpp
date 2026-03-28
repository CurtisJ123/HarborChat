#include "audio/JitterBuffer.h"

#include <algorithm>
#include <cstring>

namespace harborchat::audio {

void JitterBuffer::push(std::uint32_t sequence, std::vector<float> samples) {
    if (samples.empty()) {
        return;
    }

    if (packets_.contains(sequence)) {
        return;
    }

    packets_.emplace(sequence, std::move(samples));

    if (packets_.size() > 64) {
        packets_.erase(packets_.begin());
    }

    if (!next_sequence_.has_value() || sequence < *next_sequence_) {
        next_sequence_ = sequence;
    }
}

std::size_t JitterBuffer::pop_into(float* output, std::size_t frame_count) {
    if (output == nullptr || frame_count == 0 || packets_.empty()) {
        return 0;
    }

    std::fill(output, output + frame_count, 0.0f);

    std::size_t written = 0;
    while (written < frame_count && !packets_.empty()) {
        if (!next_sequence_.has_value()) {
            next_sequence_ = packets_.begin()->first;
        }

        auto packet = packets_.find(*next_sequence_);
        if (packet == packets_.end()) {
            next_sequence_ = packets_.begin()->first;
            packet = packets_.find(*next_sequence_);
            if (packet == packets_.end()) {
                break;
            }
        }

        const auto available = packet->second.size() - packet_offset_;
        const auto to_copy = std::min<std::size_t>(available, frame_count - written);
        std::memcpy(output + written, packet->second.data() + packet_offset_, to_copy * sizeof(float));
        written += to_copy;
        packet_offset_ += to_copy;

        if (packet_offset_ >= packet->second.size()) {
            packets_.erase(packet);
            packet_offset_ = 0;
            if (next_sequence_.has_value()) {
                ++(*next_sequence_);
            }
        }
    }

    return written;
}

std::size_t JitterBuffer::queued_frames() const {
    std::size_t total = 0;
    for (const auto& [_, packet] : packets_) {
        total += packet.size();
    }
    return total >= packet_offset_ ? total - packet_offset_ : 0;
}

void JitterBuffer::reset() {
    packets_.clear();
    next_sequence_.reset();
    packet_offset_ = 0;
}

}  // namespace harborchat::audio
