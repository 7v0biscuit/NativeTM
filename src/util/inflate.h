// Unpacking deflated data (RFC 1951), as in zip files and Twisted Metal 4's.
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

namespace nativetm {

class Inflater {
public:
    Inflater(const uint8_t* in, size_t n, std::vector<uint8_t>& out) : in_(in), n_(n), out_(out) {}

    bool run() {
        int last;
        do {
            last = bits(1);
            const int type = bits(2);
            if (bad_) return false;
            if (type == 0) {
                if (!stored()) return false;
            } else if (type == 1) {
                if (!fixed()) return false;
            } else if (type == 2) {
                if (!dynamic()) return false;
            } else {
                return false;
            }
        } while (!last);
        return !bad_;
    }

private:
    struct Huffman {
        uint16_t count[16] = {};
        uint16_t symbol[320] = {};
        // Builds the table; false if the code lengths are over-subscribed.
        bool build(const uint8_t* lengths, int n) {
            std::memset(count, 0, sizeof count);
            for (int i = 0; i < n; ++i) ++count[lengths[i]];
            count[0] = 0;
            int left = 1;
            for (int len = 1; len < 16; ++len) {
                left <<= 1;
                left -= count[len];
                if (left < 0) return false;
            }
            uint16_t offs[16];
            offs[1] = 0;
            for (int len = 1; len < 15; ++len) offs[len + 1] = uint16_t(offs[len] + count[len]);
            for (int i = 0; i < n; ++i)
                if (lengths[i]) symbol[offs[lengths[i]]++] = uint16_t(i);
            return true;
        }
    };

    int bits(int need) {
        uint32_t v = buf_;
        while (count_ < need) {
            if (pos_ >= n_) {
                bad_ = true;
                return 0;
            }
            v |= uint32_t(in_[pos_++]) << count_;
            count_ += 8;
        }
        buf_ = v >> need;
        count_ -= need;
        return int(v & ((1u << need) - 1));
    }

    int decode(const Huffman& h) {
        int code = 0, first = 0, index = 0;
        for (int len = 1; len < 16; ++len) {
            code |= bits(1);
            if (bad_) return -1;
            const int c = h.count[len];
            if (code - c < first) return h.symbol[index + (code - first)];
            index += c;
            first += c;
            first <<= 1;
            code <<= 1;
        }
        bad_ = true;
        return -1;
    }

    bool stored() {
        buf_ = 0;
        count_ = 0;
        if (pos_ + 4 > n_) return false;
        const unsigned len = in_[pos_] | unsigned(in_[pos_ + 1]) << 8;
        const unsigned nlen = in_[pos_ + 2] | unsigned(in_[pos_ + 3]) << 8;
        pos_ += 4;
        if (len != (~nlen & 0xFFFFu) || pos_ + len > n_) return false;
        out_.insert(out_.end(), in_ + pos_, in_ + pos_ + len);
        pos_ += len;
        return true;
    }

    bool codes(const Huffman& lencode, const Huffman& distcode) {
        static const uint16_t lbase[29] = {3,  4,  5,  6,  7,  8,  9,  10, 11,  13,  15,  17,  19,  23, 27,
                                           31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
        static const uint8_t lext[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
        static const uint16_t dbase[30] = {1,   2,   3,   4,   5,   7,    9,    13,   17,   25,   33,   49,   65,    97,    129,
                                           193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
        static const uint8_t dext[30] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};
        while (true) {
            int sym = decode(lencode);
            if (sym < 0) return false;
            if (sym < 256) {
                out_.push_back(uint8_t(sym));
            } else if (sym == 256) {
                return true;
            } else {
                sym -= 257;
                if (sym >= 29) return false;
                const size_t len = lbase[sym] + size_t(bits(lext[sym]));
                const int d = decode(distcode);
                if (d < 0 || d >= 30) return false;
                const size_t dist = dbase[d] + size_t(bits(dext[d]));
                if (bad_ || dist > out_.size()) return false;
                const size_t from = out_.size() - dist;
                for (size_t k = 0; k < len; ++k) out_.push_back(out_[from + k]);
            }
        }
    }

    bool fixed() {
        static Huffman lencode, distcode;
        static bool ready = false;
        if (!ready) {
            uint8_t lengths[288];
            int i = 0;
            for (; i < 144; ++i) lengths[i] = 8;
            for (; i < 256; ++i) lengths[i] = 9;
            for (; i < 280; ++i) lengths[i] = 7;
            for (; i < 288; ++i) lengths[i] = 8;
            lencode.build(lengths, 288);
            for (i = 0; i < 30; ++i) lengths[i] = 5;
            distcode.build(lengths, 30);
            ready = true;
        }
        return codes(lencode, distcode);
    }

    bool dynamic() {
        static const uint8_t order[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
        const int nlen = bits(5) + 257, ndist = bits(5) + 1, ncode = bits(4) + 4;
        if (bad_ || nlen > 286 || ndist > 30) return false;
        uint8_t lengths[320] = {};
        for (int i = 0; i < ncode; ++i) lengths[order[i]] = uint8_t(bits(3));
        Huffman lencode, distcode;
        if (bad_ || !lencode.build(lengths, 19)) return false;
        int index = 0;
        while (index < nlen + ndist) {
            int sym = decode(lencode);
            if (sym < 0) return false;
            if (sym < 16) {
                lengths[index++] = uint8_t(sym);
                continue;
            }
            uint8_t len = 0;
            int repeat;
            if (sym == 16) {
                if (index == 0) return false;
                len = lengths[index - 1];
                repeat = 3 + bits(2);
            } else if (sym == 17) {
                repeat = 3 + bits(3);
            } else {
                repeat = 11 + bits(7);
            }
            if (bad_ || index + repeat > nlen + ndist) return false;
            while (repeat--) lengths[index++] = len;
        }
        if (lengths[256] == 0) return false;
        if (!lencode.build(lengths, nlen) || !distcode.build(lengths + nlen, ndist)) return false;
        return codes(lencode, distcode);
    }

    const uint8_t* in_;
    size_t n_, pos_ = 0;
    std::vector<uint8_t>& out_;
    uint32_t buf_ = 0;
    int count_ = 0;
    bool bad_ = false;
};

}  // namespace nativetm
