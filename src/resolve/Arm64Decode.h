// SPDX-FileCopyrightText: 2026 MarmieQi
// SPDX-License-Identifier: Apache-2.0

#pragma once
// Pure, host-compilable ARM64 instruction decoders (zero RTTI, zero platform deps).

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string_view>

namespace verspan::arm64 {

using Word = std::uint32_t;

inline constexpr std::uintptr_t stripTaggedAddress(std::uintptr_t addr) {
    return addr & 0x00FFFFFFFFFFFFFFull;
}

inline constexpr std::int64_t signExtend(Word value, unsigned bits) {
    const Word mask = (bits >= 32u) ? ~Word{0} : ((Word{1} << bits) - 1u);
    value &= mask;
    const Word signBit = Word{1} << (bits - 1u);
    if (value & signBit) {
        return static_cast<std::int64_t>(value) - static_cast<std::int64_t>(1ull << bits);
    }
    return static_cast<std::int64_t>(value);
}

inline Word readWord(std::string_view bytes, std::size_t offset) {
    Word w{};
    std::memcpy(&w, bytes.data() + offset, sizeof w);
    return w;
}

// B / BL <target>
inline bool decodeDirectBranch(Word w, std::uintptr_t insnAddr, std::uintptr_t& targetOut, bool link) {
    if ((w & 0xFC000000u) != (link ? 0x94000000u : 0x14000000u)) return false;
    const std::int64_t imm26 = signExtend(w & 0x03FFFFFFu, 26u);
    targetOut = static_cast<std::uintptr_t>(static_cast<std::int64_t>(insnAddr) + imm26 * 4);
    return true;
}

inline bool decodeBranchLinkTarget(Word w, std::uintptr_t insnAddr, std::uintptr_t& targetOut) {
    return decodeDirectBranch(w, insnAddr, targetOut, true);
}

// ADRP Xd, #page ; ADD Xd, Xd, #lo12
inline std::uintptr_t decodeAdrpAddPair(std::uintptr_t adrpAddr, Word w0, Word w1) {
    if ((w0 & 0x9F000000u) != 0x90000000u) return 0;
    const unsigned rd = w0 & 31u;
    if ((w1 & 0xFFC003FFu) != (0x91000000u | (rd << 5) | rd)) return 0;
    const std::int64_t imm = signExtend((((w0 >> 5) & 0x7FFFFu) << 2) | ((w0 >> 29) & 0x3u), 21u);
    return ((adrpAddr & ~std::uintptr_t{0xFFFu}) + static_cast<std::uintptr_t>(imm << 12)) +
           ((w1 >> 10) & 0xFFFu);
}

// LDR Xt, [Xn, #imm*8]
inline bool decodeLdrXImm(Word w, unsigned rn, unsigned rt, std::size_t& offOut) {
    if ((w & 0xFFC003FFu) != (0xF9400000u | (rn << 5) | rt)) return false;
    offOut = static_cast<std::size_t>(((w >> 10) & 0xFFFu) * 8u);
    return true;
}

// LDR Wt, [Xn, #imm*4]
inline bool decodeLdrWImm(Word w, unsigned rn, unsigned rt, std::size_t& offOut) {
    if ((w & 0xFFC003FFu) != (0xB9400000u | (rn << 5) | rt)) return false;
    offOut = static_cast<std::size_t>(((w >> 10) & 0xFFFu) * 4u);
    return true;
}

// ADD Xd, Xn, #imm (unshifted)
inline bool decodeAddXImm(Word w, unsigned rn, unsigned rd, std::size_t& immOut) {
    if ((w & 0xFFC003FFu) != (0x91000000u | (rn << 5) | rd)) return false;
    immOut = static_cast<std::size_t>((w >> 10) & 0xFFFu);
    return true;
}

// CMP Wn, #imm (SUBS WZR, Wn, #imm)
inline bool decodeCmpWImm(Word w, unsigned rn, int& immOut) {
    if ((w & 0xFFC003FFu) != (0x7100001Fu | (rn << 5))) return false;
    immOut = static_cast<int>((w >> 10) & 0xFFFu);
    return true;
}

// Common ARM64 function entry instructions:
// - SUB SP, SP, #imm (0xD10003FF mask 0xFFC003FF)
// - STP X29, X30, [SP, #-imm]! (pre-index, 0xA9A07BFD..0xA9BF7BFD -> (w & 0xFFE07FFFu) == 0xA9A07BFDu)
inline bool isSubSpImm(Word w) { return (w & 0xFFC003FFu) == 0xD10003FFu; }
inline bool isStpFpLrPreIndex(Word w) { return (w & 0xFFE07FFFu) == 0xA9A07BFDu; }

// Walk backwards from an in-function offset to find the true function entry prologue.
// Handles both `SUB SP, SP, #imm; STP ...` and `STP X29, X30, [SP, #-imm]!; ...; SUB SP, SP, #imm`.
inline std::size_t findPrologueBackward(std::string_view bytes, std::size_t fromOffset,
                                        std::size_t maxBackWords) {
    const std::size_t limit = fromOffset > maxBackWords * 4 ? fromOffset - maxBackWords * 4 : 0;
    for (std::size_t p = fromOffset; p >= limit; p -= 4) {
        const Word w = readWord(bytes, p);
        if (isStpFpLrPreIndex(w)) {
            if (p >= 4 && isSubSpImm(readWord(bytes, p - 4))) return p - 4;
            return p;
        }
        if (isSubSpImm(w)) {
            const std::size_t stpLimit = p > 8 * 4 ? p - 8 * 4 : 0;
            for (std::size_t q = p; q > stpLimit; q -= 4) {
                if (isStpFpLrPreIndex(readWord(bytes, q - 4))) return q - 4;
            }
            return p;
        }
        if (p < 4) break;
    }
    return SIZE_MAX;
}

}  // namespace verspan::arm64
