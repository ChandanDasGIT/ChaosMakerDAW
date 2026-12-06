#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

// SHA-256 (FIPS 180-4), for checking downloads before they are installed.
class Sha256 {
public:
    Sha256();
    void add(const void* data, std::size_t size);
    std::string hex();                                  // lowercase; ends the hash

    static std::string ofText(std::string_view text);
    static std::optional<std::string> ofFile(const std::string& path);   // nothing if unreadable

private:
    void block(const std::uint8_t* data);

    std::uint32_t m_state[8];
    std::uint8_t m_buffer[64];
    std::size_t m_buffered = 0;
    std::uint64_t m_length = 0;
};
