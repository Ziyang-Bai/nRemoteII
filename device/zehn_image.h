// SPDX-License-Identifier: GPL-3.0-only
// Ndless additional permission: ../THIRD_PARTY_NOTICES.md
#pragma once

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <zehn.h>
#include <zlib.h>

namespace nremote {

// One foreground document. Only the private image is relocated; the source
// file and the installed Ndless loader keep their normal contents.
struct ZehnImage {
    uint8_t *data = nullptr;
    uint32_t size = 0;
    uint32_t entry = 0;

    ZehnImage() = default;
    ZehnImage(const ZehnImage &) = delete;
    ZehnImage &operator=(const ZehnImage &) = delete;
    ~ZehnImage() { free(data); }

    bool load(const char *path, unsigned revision)
    {
        FILE *file = fopen(path, "rb");
        if (!file)
            return false;
        const bool loaded = readDocument(file, revision);
        fclose(file);
        return loaded;
    }

private:
    bool readDocument(FILE *file, unsigned revision)
    {
        if (fseek(file, 0, SEEK_END))
            return false;
        const long length = ftell(file);
        if (length < long(sizeof(Zehn_header)) || fseek(file, 0, SEEK_SET))
            return false;
        // The SDK's make-prg may prepend a loader. Ndless searches the first 20 KiB.
        uint32_t signature = 0, word = 0;
        for (long pos = -4; pos + 8 <= 20 * 1024; pos += 4) {
            signature = word;
            if (fread(&word, 4, 1, file) != 1)
                return false;
            if (signature != ZEHN_SIGNATURE || word != ZEHN_VERSION)
                continue;
            Zehn_header h;
            if (fseek(file, pos, SEEK_SET) || fread(&h, sizeof(h), 1, file) != 1
                || h.file_size > uint32_t(length - pos))
                return false;
            const uint64_t prefix = sizeof(h) + uint64_t(h.reloc_count) * sizeof(Zehn_reloc)
                                  + uint64_t(h.flag_count) * sizeof(Zehn_flag) + h.extra_size;
            if ((prefix & 3) || prefix >= h.file_size || h.file_size > h.alloc_size
                || h.alloc_size > 64u * 1024 * 1024 || (h.entry_offset & 3)
                || h.entry_offset >= h.alloc_size - prefix)
                return false;
            const auto table = static_cast<Zehn_reloc *>(malloc(h.reloc_count * sizeof(Zehn_reloc)));
            const bool ok = (!h.reloc_count || (table && fread(table, sizeof(*table), h.reloc_count, file) == h.reloc_count))
                         && compatible(file, h.flag_count, revision)
                         && !fseek(file, pos + long(prefix), SEEK_SET)
                         && readImage(file, h, uint32_t(prefix), table);
            free(table);
            return ok;
        }
        return false;
    }

    static bool compatible(FILE *file, unsigned count, unsigned revision)
    {
        unsigned min = 0, max = UINT32_MAX, minRev = 0, maxRev = UINT32_MAX;
        bool rotated = false;
        for (unsigned i = 0; i < count; ++i) {
            Zehn_flag flag;
            if (fread(&flag, sizeof(flag), 1, file) != 1)
                return false;
            switch (flag.type) {
            case Zehn_flag_type::RUNS_ON_COLOR:
            case Zehn_flag_type::RUNS_ON_TOUCHPAD:
                if (!flag.data)
                    return false;
                break;
            case Zehn_flag_type::RUNS_ON_HWW: rotated = flag.data; break;
            case Zehn_flag_type::NDLESS_VERSION_MIN: min = flag.data; break;
            case Zehn_flag_type::NDLESS_VERSION_MAX: max = flag.data; break;
            case Zehn_flag_type::NDLESS_REVISION_MIN: minRev = flag.data; break;
            case Zehn_flag_type::NDLESS_REVISION_MAX: maxRev = flag.data; break;
            default: break;
            }
        }
        // This loader targets the CX II Ndless 6.2 API and native rotated displays.
        return rotated && (min < 62 || (min == 62 && revision >= minRev))
                       && (max > 62 || (max == 62 && revision <= maxRev));
    }

    bool readImage(FILE *file, const Zehn_header &h, uint32_t prefix, const Zehn_reloc *table)
    {
        const uint32_t stored = h.file_size - prefix;
        const uint32_t capacity = h.alloc_size - prefix;
        data = static_cast<uint8_t *>(calloc(1, capacity));
        if (!data)
            return false;
        uint32_t first = 0;
        if (h.reloc_count && table[0].type == Zehn_reloc_type::FILE_COMPRESSED) {
            if (table[0].offset != unsigned(Zehn_compress_type::ZLIB))
                return false;
            auto *compressed = static_cast<uint8_t *>(malloc(stored));
            uLongf bytes = capacity;
            const bool ok = compressed && fread(compressed, 1, stored, file) == stored
                         && uncompress(data, &bytes, compressed, stored) == Z_OK;
            free(compressed);
            if (!ok)
                return false;
            size = bytes;
            first = 1;
        } else {
            if (fread(data, 1, stored, file) != stored)
                return false;
            size = stored;
        }
        entry = h.entry_offset;
        if (size < 4 || entry > size - 4)
            return false;
        for (uint32_t i = first; i < h.reloc_count; ++i) {
            const auto type = table[i].type;
            uint32_t offset = table[i].offset;
            if (type == Zehn_reloc_type::UNALIGNED_RELOC && !offset)
                continue;
            if (type != Zehn_reloc_type::ADD_BASE && type != Zehn_reloc_type::ADD_BASE_GOT
                && type != Zehn_reloc_type::SET_ZERO)
                return false;
            do {
                if (offset > size - 4)
                    return false;
                uint32_t word;
                memcpy(&word, data + offset, sizeof(word));
                if (type == Zehn_reloc_type::ADD_BASE_GOT && word == UINT32_MAX)
                    break;
                word = type == Zehn_reloc_type::SET_ZERO ? 0 : word + uint32_t(uintptr_t(data));
                memcpy(data + offset, &word, sizeof(word));
                offset += 4;
            } while (type == Zehn_reloc_type::ADD_BASE_GOT);
        }
        return true;
    }
};

} // namespace nremote
