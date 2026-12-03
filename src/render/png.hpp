// Tiny PNG writer (stored deflate blocks, no compression) for screenshots.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "framebuffer.hpp"

namespace hg {

std::vector<uint8_t> encode_png(const Framebuffer& fb);
bool write_png(const std::string& path, const Framebuffer& fb);  // false when the file cannot be written
uint32_t crc32(const uint8_t* data, size_t n, uint32_t crc = 0);
uint32_t adler32(const uint8_t* data, size_t n);

}  // namespace hg
