/* ***** BEGIN LICENSE BLOCK *****
 * This file is part of Natron <https://natrongithub.github.io/>,
 * (C) 2018-2027 The Natron developers
 * (C) 2013-2018 INRIA and Alexandre Gauthier-Foichat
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

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <cstdlib>
#include <cstring>
#include <initializer_list>

#include <gtest/gtest.h>

#if !defined(Q_MOC_RUN) && !defined(SBK_RUN)
#include <boost/crc.hpp>
#endif

#include <QString>

#include "Engine/Hash64.h"
#include "Engine/ImagePlaneDesc.h"
#include "Engine/PyNode.h" // ImageLayer

NATRON_NAMESPACE_USING

TEST(Hash64,
     GeneralTest)
{
    Hash64 hash1;

    ASSERT_FALSE( hash1.valid() ) << "A fresh hash is not valid.";

    hash1.computeHash();
    ASSERT_FALSE( hash1.valid() ) << "Compute on an empty hash doesn't make it valid";

    hash1.append<int>(3);
    ASSERT_FALSE( hash1.valid() ) << "You need to call compute to make the hash valid";

    hash1.computeHash();
    ASSERT_TRUE( hash1.valid() );

    hash1.reset();
    ASSERT_FALSE( hash1.valid() );

    srand(2000);
    // coverity[dont_call]
    int hash1ElementCount = rand() % 100 + 80;
    std::vector<int> hash1Elements;
    for (int i = 0; i < hash1ElementCount; ++i) {
        // coverity[dont_call]
        int v = rand();
        hash1Elements.push_back(v);
        hash1.append<int>(v);
    }

    hash1.computeHash();
    ASSERT_TRUE( hash1.valid() );

    Hash64 hash2;
    for (int i = 0; i < hash1ElementCount; ++i) {
        hash2.append<int>(hash1Elements[i]);
    }
    hash2.computeHash();
    ASSERT_TRUE( hash2.valid() );

    EXPECT_EQ( hash1.value(), hash2.value() ) << "Hashs with same elements should be equal.";
    EXPECT_EQ(hash1, hash2);

    hash2.reset();
    ASSERT_FALSE( hash2.valid() );

    // coverity[dont_call]
    int hash2ElementCount = hash1ElementCount + (rand() % 10 + 1);
    for (int i = 0; i < hash2ElementCount; ++i) {
        // coverity[dont_call]
        hash2.append<int>( rand() );
    }
    hash2.computeHash();
    ASSERT_TRUE( hash2.valid() );

    EXPECT_NE( hash1.value(), hash2.value() );
    EXPECT_NE(hash1, hash2);
} // TEST


// toU64() puts the bytes of the value at the start of a zeroed U64 (#1613): these values, and so the
// hashes and the disk cache keys, must not change. The expected values are those of a little-endian
// machine, as every platform Natron supports.
TEST(Hash64,
     ToU64Bytes)
{
    EXPECT_EQ( U64(1), Hash64::toU64(true) );
    EXPECT_EQ( U64(0), Hash64::toU64(false) );
    EXPECT_EQ( U64(0x41), Hash64::toU64('A') );
    EXPECT_EQ( U64(0xFFFFFFFFULL), Hash64::toU64(-1) ); // the 4 bytes of an int, not sign-extended
    EXPECT_EQ( U64(0x3F800000ULL), Hash64::toU64(1.f) );
    EXPECT_EQ( U64(0x3FF0000000000000ULL), Hash64::toU64(1.) );
    EXPECT_EQ( U64(0x0123456789ABCDEFULL), Hash64::toU64( U64(0x0123456789ABCDEFULL) ) );
}

// The node hashes, and so the disk cache keys, must not change: computeHash() is the CRC-64 (polynomial 0x42F0E1EBA9EA3693,
// not reflected, init 0, no final xor) of the bytes of the appended values, as the U64s of a little-endian machine.
TEST(Hash64,
     FixedValues)
{
    // the CRC-64/ECMA-182 check value, with the parameters of computeHash()
    {
        const char check[] = "123456789";
        boost::crc_optimal<64, 0x42F0E1EBA9EA3693ULL, 0, 0, false, false> crc64;
        crc64.process_bytes( check, std::strlen(check) );
        EXPECT_EQ( U64(0x6C40DF5F0B497347ULL), crc64.checksum() );
    }

    const auto hashOf = [](std::initializer_list<U64> values) {
        Hash64 hash;
        for (U64 v : values) {
            hash.append<U64>(v);
        }
        hash.computeHash();

        return hash.value();
    };

    EXPECT_EQ( U64(0xB2D742EB5FA23398ULL), hashOf({3}) );
    EXPECT_EQ( U64(0x59A8D98C8674C555ULL), hashOf({1, 2, 3}) );
    EXPECT_EQ( U64(0x80140022C0094B49ULL), hashOf({0x0123456789ABCDEFULL}) );
    EXPECT_EQ( U64(0xFCACBEBD5931A992ULL), hashOf({0xFFFFFFFFFFFFFFFFULL}) );
    EXPECT_EQ( U64(0), hashOf({0}) ) << "a CRC with init 0 of zero bytes is 0";

    {
        Hash64 hash;
        hash.append<int>(3); // the 4 bytes of the int, then 4 zero bytes, as the U64 3
        hash.computeHash();
        EXPECT_EQ( U64(0xB2D742EB5FA23398ULL), hash.value() );
    }
    {
        Hash64 hash;
        Hash64_appendQString( &hash, QString::fromUtf8("Natron") );
        hash.computeHash();
        EXPECT_EQ( U64(0x87805D5BFE7FA9FEULL), hash.value() );
    }
    {
        Hash64 hash;
        for (U64 i = 0; i < 1000; ++i) {
            hash.append<U64>(i * 0x9E3779B97F4A7C15ULL);
        }
        hash.computeHash();
        EXPECT_EQ( U64(0xAE2E2DB483055D2FULL), hash.value() );
    }
}

// Python ImageLayer.getHash() returned 0, because the hash was read before being computed (#1275).
TEST(Hash64,
     ImageLayerGetHash)
{
    typedef NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::ImageLayer ImageLayer;
    ImageLayer rgba( ImagePlaneDesc::getRGBAComponents() );
    ImageLayer rgbaCopy( ImagePlaneDesc::getRGBAComponents() );
    ImageLayer rgb( ImagePlaneDesc::getRGBComponents() );

    EXPECT_NE( 0, ImageLayer::getHash(rgba) );
    EXPECT_NE( 0, ImageLayer::getHash(rgb) );
    EXPECT_EQ( ImageLayer::getHash(rgba), ImageLayer::getHash(rgbaCopy) );
    EXPECT_NE( ImageLayer::getHash(rgba), ImageLayer::getHash(rgb) );
}
