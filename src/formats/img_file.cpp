#include "formats/img_file.h"

#include <utility>

namespace skynet::formats {

std::optional<ImgHeader> ImgFile::read_header(ByteSpan bytes) {
    if (bytes.size < static_cast<std::size_t>(header_size)) {
        return std::nullopt;
    }
    return ImgHeader{read_u16(bytes, 0), read_u16(bytes, 2), read_u16(bytes, 4),
                     read_u16(bytes, 6), read_u16(bytes, 8), read_u16(bytes, 10)};
}

std::optional<ImgFile> ImgFile::parse(ByteSpan bytes) {
    const std::optional<ImgHeader> header = read_header(bytes);
    if (!header) {
        return std::nullopt;
    }
    const int x = std::get<0>(*header);
    const int y = std::get<1>(*header);
    const int width = std::get<2>(*header);
    const int height = std::get<3>(*header);
    const int compression = std::get<4>(*header);
    const int record_size = std::get<5>(*header);
    if (width <= 0 || height <= 0 || compression != 0) {
        return std::nullopt;
    }

    const std::size_t count = static_cast<std::size_t>(width) *
                              static_cast<std::size_t>(height);
    if (bytes.size < static_cast<std::size_t>(header_size) + count) {
        return std::nullopt;
    }

    return ImgFile(x, y, width, height, compression, record_size,
                   bytes.slice(header_size, count).to_vector());
}

}  // namespace skynet::formats
