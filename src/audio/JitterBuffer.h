#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <vector>

namespace harborchat::audio {

class JitterBuffer {
  public:
    void push(std::uint32_t sequence, std::vector<float> samples);
    std::size_t pop_into(float* output, std::size_t frame_count);
    [[nodiscard]] std::size_t queued_frames() const;
    void reset();

  private:
    std::map<std::uint32_t, std::vector<float>> packets_;
    std::optional<std::uint32_t> next_sequence_;
    std::size_t packet_offset_ {};
};

}  // namespace harborchat::audio
