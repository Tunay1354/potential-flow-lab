#include "export/gif_writer.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace flowy::exporting {

namespace {

struct Box {
    std::vector<uint32_t> colours;               // (with repeats: weights)
    int longest(int &channel) const {
        int lo[3] = {255, 255, 255}, hi[3] = {0, 0, 0};
        for (uint32_t c : colours)
            for (int k = 0; k < 3; ++k) {
                const int v = int((c >> (16 - 8 * k)) & 0xff);
                lo[k] = std::min(lo[k], v);
                hi[k] = std::max(hi[k], v);
            }
        channel = 0;
        for (int k = 1; k < 3; ++k)
            if (hi[k] - lo[k] > hi[channel] - lo[channel])
                channel = k;
        return hi[channel] - lo[channel];
    }
};

uint32_t rgbOf(QRgb p) { return uint32_t(p) & 0xffffff; }

}  // namespace

GifWriter::~GifWriter() {
    if (file_.isOpen())
        abort();
}

void GifWriter::put(const void *data, qint64 n) {
    if (ok_ && file_.write(static_cast<const char *>(data), n) != n) {
        ok_ = false;
        error_ = file_.errorString();
    }
}

void GifWriter::put8(int v) {
    const char c = char(v & 0xff);
    put(&c, 1);
}

void GifWriter::put16(int v) {
    put8(v & 0xff);
    put8((v >> 8) & 0xff);
}

bool GifWriter::open(const QString &path, int width, int height, int fps) {
    w_ = width;
    h_ = height;
    delayCs_ = std::max(2, int(std::lround(100.0 / std::max(1, fps))));
    file_.setFileName(path);
    ok_ = file_.open(QIODevice::WriteOnly | QIODevice::Truncate);
    if (!ok_) {
        error_ = file_.errorString();
        return false;
    }
    frames_ = 0;
    prev_.clear();
    palette_.clear();
    nearest_.clear();
    put("GIF89a", 6);
    put16(w_);
    put16(h_);
    put8(0xF7);                                  // global colour table, 8 bits per channel, 256 entries
    put8(0);                                     // background colour index
    put8(0);                                     // pixel aspect
    return ok_;
}

void GifWriter::makePalette(const QImage &img) {
    // median cut over (a sample of) the first frame's pixels: 255 colours, the mean of each box (Pillow's MEDIANCUT)
    Box all;
    const int step = std::max(1, int(std::sqrt(double(img.width()) * img.height() / 250000.0)));
    for (int y = 0; y < img.height(); y += step) {
        const QRgb *line = reinterpret_cast<const QRgb *>(img.constScanLine(y));
        for (int x = 0; x < img.width(); x += step)
            all.colours.push_back(rgbOf(line[x]));
    }
    std::vector<Box> boxes{std::move(all)};
    while (boxes.size() < 255) {
        int best = -1, bestRange = 0, bestChannel = 0;
        for (size_t i = 0; i < boxes.size(); ++i) {
            int ch = 0;
            const int r = boxes[i].colours.size() > 1 ? boxes[i].longest(ch) : 0;
            if (r > bestRange) {
                bestRange = r;
                best = int(i);
                bestChannel = ch;
            }
        }
        if (best < 0)
            break;                               // (fewer than 255 colours in the picture)
        std::vector<uint32_t> &c = boxes[size_t(best)].colours;
        const int shift = 16 - 8 * bestChannel;
        std::sort(c.begin(), c.end(), [shift](uint32_t a, uint32_t b) { return ((a >> shift) & 0xff) < ((b >> shift) & 0xff); });
        Box upper;
        upper.colours.assign(c.begin() + std::ptrdiff_t(c.size() / 2), c.end());
        c.resize(c.size() / 2);
        boxes.push_back(std::move(upper));
    }
    for (const Box &b : boxes) {
        double s[3] = {0, 0, 0};
        for (uint32_t c : b.colours)
            for (int k = 0; k < 3; ++k)
                s[k] += double((c >> (16 - 8 * k)) & 0xff);
        const double n = std::max<size_t>(1, b.colours.size());
        palette_.push_back((uint32_t(std::lround(s[0] / n)) << 16) | (uint32_t(std::lround(s[1] / n)) << 8) |
                           uint32_t(std::lround(s[2] / n)));
    }
    while (palette_.size() < 255)
        palette_.push_back(palette_.empty() ? 0 : palette_.back());
    for (uint32_t c : palette_) {
        put8(int(c >> 16));
        put8(int((c >> 8) & 0xff));
        put8(int(c & 0xff));
    }
    put8(0);                                     // index 255 (transparent)
    put8(0);
    put8(0);
    // loop for ever (NETSCAPE2.0)
    put8(0x21);
    put8(0xFF);
    put8(11);
    put("NETSCAPE2.0", 11);
    put8(3);
    put8(1);
    put16(0);
    put8(0);
}

uint8_t GifWriter::index(uint32_t rgb) {
    const auto it = nearest_.find(rgb);
    if (it != nearest_.end())
        return it->second;
    const int r = int(rgb >> 16), g = int((rgb >> 8) & 0xff), b = int(rgb & 0xff);
    int best = 0, bestD = 1 << 30;
    for (int i = 0; i < int(palette_.size()); ++i) {
        const uint32_t c = palette_[size_t(i)];
        const int dr = r - int(c >> 16), dg = g - int((c >> 8) & 0xff), db = b - int(c & 0xff);
        const int d = dr * dr + dg * dg + db * db;
        if (d < bestD) {
            bestD = d;
            best = i;
        }
    }
    nearest_.emplace(rgb, uint8_t(best));
    return uint8_t(best);
}

bool GifWriter::add(const QImage &frame) {
    if (!ok_)
        return false;
    const QImage img = frame.convertToFormat(QImage::Format_RGB32);
    if (img.width() != w_ || img.height() != h_) {
        ok_ = false;
        error_ = QStringLiteral("a frame of another size");
        return false;
    }
    if (frames_ == 0)
        makePalette(img);
    std::vector<uint8_t> idx(size_t(w_) * size_t(h_));
    for (int y = 0; y < h_; ++y) {
        const QRgb *line = reinterpret_cast<const QRgb *>(img.constScanLine(y));
        for (int x = 0; x < w_; ++x)
            idx[size_t(y) * size_t(w_) + size_t(x)] = index(rgbOf(line[x]));
    }
    std::vector<uint8_t> out = idx;
    if (!prev_.empty())
        for (size_t i = 0; i < out.size(); ++i)
            if (idx[i] == prev_[i])
                out[i] = CLEAR;
    prev_ = std::move(idx);
    writeFrame(out);
    ++frames_;
    return ok_;
}

void GifWriter::writeFrame(const std::vector<uint8_t> &indices) {
    put8(0x21);                                  // graphic control extension
    put8(0xF9);
    put8(4);
    put8((1 << 2) | 1);                          // disposal 1 (keep), transparent colour given
    put16(delayCs_);
    put8(CLEAR);
    put8(0);
    put8(0x2C);                                  // image descriptor: the whole picture, no local colour table
    put16(0);
    put16(0);
    put16(w_);
    put16(h_);
    put8(0);
    put8(8);                                     // LZW minimum code size
    const std::vector<uint8_t> data = gifLzw(indices);
    put(data.data(), qint64(data.size()));
}

bool GifWriter::close() {
    if (!file_.isOpen())
        return false;
    put8(0x3B);
    file_.close();
    return ok_;
}

void GifWriter::abort() {
    file_.close();
    ok_ = false;
}

std::vector<uint8_t> gifLzw(const std::vector<uint8_t> &indices) {
    // GIF's LZW: codes of 9 … 12 bits, clear code 256, end 257; a full table (4096) starts again with a clear code
    constexpr int MIN = 8, CLEAR_CODE = 1 << MIN, END = CLEAR_CODE + 1;
    std::vector<uint8_t> bytes;
    uint32_t acc = 0;
    int bits = 0, width = MIN + 1;
    auto putCode = [&](int code) {
        acc |= uint32_t(code) << bits;
        bits += width;
        while (bits >= 8) {
            bytes.push_back(uint8_t(acc & 0xff));
            acc >>= 8;
            bits -= 8;
        }
    };
    // the table: (prefix code << 8 | byte) → code
    std::unordered_map<uint32_t, int> table;
    table.reserve(8192);
    int maxCode = END;                           // the last code given out
    putCode(CLEAR_CODE);
    if (!indices.empty()) {
        int prefix = indices[0];
        for (size_t i = 1; i < indices.size(); ++i) {
            const uint8_t c = indices[i];
            const uint32_t key = (uint32_t(prefix) << 8) | c;
            const auto it = table.find(key);
            if (it != table.end()) {
                prefix = it->second;
                continue;
            }
            putCode(prefix);
            table.emplace(key, ++maxCode);
            if (maxCode >= (1 << width))
                ++width;
            if (maxCode == 4095) {               // the table is full: start again (as gif.h, every decoder reads it)
                putCode(CLEAR_CODE);
                table.clear();
                width = MIN + 1;
                maxCode = END;
            }
            prefix = c;
        }
        putCode(prefix);
    }
    putCode(END);
    if (bits > 0)
        bytes.push_back(uint8_t(acc & 0xff));
    // sub-blocks of at most 255 bytes, then a zero-length block
    std::vector<uint8_t> out;
    out.reserve(bytes.size() + bytes.size() / 255 + 2);
    for (size_t i = 0; i < bytes.size(); i += 255) {
        const size_t n = std::min<size_t>(255, bytes.size() - i);
        out.push_back(uint8_t(n));
        out.insert(out.end(), bytes.begin() + std::ptrdiff_t(i), bytes.begin() + std::ptrdiff_t(i + n));
    }
    out.push_back(0);
    return out;
}

}  // namespace flowy::exporting
