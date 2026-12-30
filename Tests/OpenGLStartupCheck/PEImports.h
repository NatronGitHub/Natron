/* ***** BEGIN LICENSE BLOCK *****
 * This file is part of Natron <https://natrongithub.github.io/>,
 * (C) 2018-2027 The Natron developers
 *
 * Natron is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * Natron is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with Natron.  If not, see <http://www.gnu.org/licenses/gpl-2.0.html>
 * ***** END LICENSE BLOCK ***** */

#ifndef NATRON_TESTS_PEIMPORTS_H
#define NATRON_TESTS_PEIMPORTS_H

// The DLLs that a PE file (a Windows .exe or .dll) imports, from the bytes of the file: the names of its import
// directory (not its delay imports), lowercase. Empty if the bytes are not a PE file. (Microsoft's "PE Format"
// specification: the DOS header's e_lfanew at 0x3c, the COFF header, the optional header's data directory 1, the
// section table, and the import directory table's 20-byte entries, whose Name is at offset 12.)

#include <cctype>
#include <cstdint>
#include <string>
#include <vector>

namespace NatronTest {
inline std::vector<std::string>
peImports(const std::string& bytes)
{
    std::vector<std::string> names;
    auto u16 = [&bytes](std::size_t at) -> std::uint32_t {
        if ( at + 2 > bytes.size() ) {
            return 0;
        }

        const std::uint32_t low = static_cast<unsigned char>(bytes[at]);
        const std::uint32_t high = static_cast<unsigned char>(bytes[at + 1]);

        return low | (high << 8);
    };
    auto u32 = [&u16](std::size_t at) -> std::uint32_t {
        return u16(at) | (u16(at + 2) << 16);
    };
    if ( (bytes.size() < 0x40) || (bytes[0] != 'M') || (bytes[1] != 'Z') ) {
        return names;
    }
    const std::size_t pe = u32(0x3c);
    if ( (pe + 24 > bytes.size()) || (bytes.compare(pe, 4, std::string("PE\0\0", 4)) != 0) ) {
        return names;
    }
    const std::uint32_t sections = u16(pe + 6);
    const std::uint32_t optionalSize = u16(pe + 20);
    const std::size_t optional = pe + 24;
    const std::uint32_t magic = u16(optional);
    const std::size_t directories = optional + ( (magic == 0x20b) ? 112 : 96 ); // PE32+, else PE32
    // (NumberOfRvaAndSizes, just before the directories: the import table is directory 1, within the optional header)
    if ( (u32(directories - 4) < 2) || (directories + 16 > optional + optionalSize) ) {
        return names;
    }
    const std::uint32_t importRva = u32(directories + 8);
    if (importRva == 0) {
        return names;
    }
    const std::size_t table = optional + optionalSize;
    // a relative virtual address as an offset in the file (0 if in no section)
    auto offsetOf = [&](std::uint32_t rva) -> std::size_t {
        for (std::uint32_t i = 0; i < sections; ++i) {
            const std::size_t s = table + 40 * i;
            const std::uint32_t virtualSize = u32(s + 8), virtualAddress = u32(s + 12);
            const std::uint32_t rawSize = u32(s + 16), rawPointer = u32(s + 20);
            const std::uint32_t size = (virtualSize > rawSize) ? virtualSize : rawSize;
            if ( (rva >= virtualAddress) && (rva < virtualAddress + size) ) {
                return rawPointer + (rva - virtualAddress);
            }
        }

        return 0;
    };
    std::size_t entry = offsetOf(importRva);
    while ( entry && (entry + 20 <= bytes.size()) ) {
        const std::uint32_t nameRva = u32(entry + 12);
        if ( (nameRva == 0) && (u32(entry) == 0) && (u32(entry + 16) == 0) ) {
            break; // the null entry that ends the table
        }
        const std::size_t name = offsetOf(nameRva);
        std::string dll;
        for (std::size_t i = name; name && (i < bytes.size()) && bytes[i]; ++i) {
            dll += static_cast<char>( std::tolower( static_cast<unsigned char>(bytes[i]) ) );
        }
        names.push_back(dll);
        entry += 20;
    }

    return names;
}
} // namespace NatronTest

#endif // NATRON_TESTS_PEIMPORTS_H
