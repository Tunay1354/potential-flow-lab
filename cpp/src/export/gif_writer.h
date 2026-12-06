// gif_writer.h — an animated GIF, written by the program itself (no ffmpeg; 1.x used Pillow): one shared palette of 255
// colours made from the first frame by median cut (colours never flicker), every later frame on that palette; a pixel
// that did not change since the frame before is transparent (index 255): the frame before shows through, the file is
// smaller. LZW as the GIF89a specification; the frames are written as they come.
#pragma once

#include <QFile>
#include <QImage>
#include <QString>

#include <cstdint>
#include <unordered_map>
#include <vector>

namespace flowy::exporting {

class GifWriter {
public:
    static constexpr int CLEAR = 255;            // the transparent index: "as the frame before"

    GifWriter() = default;
    ~GifWriter();
    bool open(const QString &path, int width, int height, int fps);   // false: the file cannot be written
    bool add(const QImage &frame);               // (RGB; the size of open())
    bool close();                                // the trailer; false: writing failed
    void abort();                                // closes without finishing (the caller removes the file)
    QString error() const { return error_; }

    // (tests) the palette of the first frame and a colour's index in it
    const std::vector<uint32_t> &palette() const { return palette_; }

private:
    void makePalette(const QImage &img);
    uint8_t index(uint32_t rgb);
    void writeFrame(const std::vector<uint8_t> &indices);
    void put(const void *data, qint64 n);
    void put8(int v);
    void put16(int v);

    QFile file_;
    int w_ = 0, h_ = 0, delayCs_ = 4;
    bool ok_ = false;
    QString error_;
    std::vector<uint32_t> palette_;              // 0xRRGGBB, 255 entries (index 255: transparent)
    std::unordered_map<uint32_t, uint8_t> nearest_;
    std::vector<uint8_t> prev_;
    int frames_ = 0;
};

// LZW codes of one frame's indices (8-bit minimum code size), packed into GIF data sub-blocks (tests: decodable)
std::vector<uint8_t> gifLzw(const std::vector<uint8_t> &indices);

}  // namespace flowy::exporting
