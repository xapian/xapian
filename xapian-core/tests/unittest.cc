/** @file
 * @brief Unit tests of non-Xapian-specific internal code.
 */
/* Copyright (C) 2006-2026 Olly Betts
 * Copyright (C) 2007,2010 Richard Boulton
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License as
 * published by the Free Software Foundation; either version 2 of the
 * License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, see
 * <https://www.gnu.org/licenses/>.
 */

#include <config.h>

#include <cctype>
#include <cerrno>
#include <cfloat>
#include <climits>
#include <cmath>
#include <cstring>
#include <iostream>
#include <limits>
#include <memory>
#include <string_view>
#include <utility>

#include "safeunistd.h"

#define XAPIAN_UNITTEST
static const char* unittest_assertion_failed = nullptr;
#define UNITTEST_CHECK_EXCEPTION \
    if (unittest_assertion_failed) { \
        const char * unittest_assertion_failed_ = unittest_assertion_failed;\
        unittest_assertion_failed = nullptr;\
        throw unittest_assertion_failed_;\
    }

#include "testsuite.h"

#define UNITTEST_ASSERT_LOCATION__(LINE,MSG) __FILE__":"#LINE": "#MSG
#define UNITTEST_ASSERT_LOCATION_(LINE,MSG) UNITTEST_ASSERT_LOCATION__(LINE,MSG)
#define UNITTEST_ASSERT_LOCATION(MSG) UNITTEST_ASSERT_LOCATION_(__LINE__,MSG)
#define UNITTEST_ASSERT_NOTHROW(COND, RET) \
    do {\
        if (rare(!(COND))) {\
            unittest_assertion_failed = UNITTEST_ASSERT_LOCATION(COND);\
            return RET;\
        }\
    } while (false)

// Utility code we use:
#include "../backends/multi.h"
#include "../common/stringutils.h"

// Simpler version of TEST_EXCEPTION macro.
#define TEST_EXCEPTION(TYPE, CODE) \
    do { \
        try { \
            CODE; \
            UNITTEST_CHECK_EXCEPTION \
            FAIL_TEST("Expected exception "#TYPE" not thrown"); \
        } catch (const TYPE &) { \
        } \
    } while (0)

// Code we're unit testing:
#include "../backends/uuids.cc"
#include "../common/closefrom.cc"
#include "../common/errno_to_string.cc"
#include "../common/io_utils.cc"
#include "../common/fileutils.cc"
#include "../common/overflow.h"
#include "../common/pack.cc"
#include "../common/parseint.h"
#include "../common/posixy_wrapper.cc"
#include "../common/serialise-double.cc"
#include "../common/str.cc"
#include "../net/serialise-error.cc"
#include "../api/error.cc"
#include "../api/smallvector.cc"
#include "../api/sortable-serialise.cc"
#include "../include/xapian/intrusive_ptr.h"

// fileutils.cc uses opendir(), etc though not in a function we currently test.
#include "../common/msvc_dirent.cc"

// The UUID code uses Xapian::C::hex_decode().
#include "../api/constinfo.cc"

using namespace std;

// Stub replacement, which doesn't deal with escaping or producing valid UTF-8.
// The full implementation needs Xapian::Utf8Iterator and
// Xapian::Unicode::append_utf8().
void
description_append(std::string& desc, std::string_view s)
{
    desc += s;
}

DEFINE_TESTCASE(simple_exceptions_work1) {
    try {
        throw 42;
    } catch (int val) {
        TEST_EQUAL(val, 42);
    }
}

class TestException { };

DEFINE_TESTCASE(class_exceptions_work1) {
    try {
        throw TestException();
    } catch (const TestException &) {
    }
}

static inline string
r_r_p(string a, const string & b)
{
    resolve_relative_path(a, b);
    return a;
}

DEFINE_TESTCASE(resolverelativepath1) {
    TEST_EQUAL(r_r_p("/abs/o/lute", ""), "/abs/o/lute");
    TEST_EQUAL(r_r_p("/abs/o/lute", "/"), "/abs/o/lute");
    TEST_EQUAL(r_r_p("/abs/o/lute", "//"), "/abs/o/lute");
    TEST_EQUAL(r_r_p("/abs/o/lute", "foo"), "/abs/o/lute");
    TEST_EQUAL(r_r_p("/abs/o/lute", "foo/"), "/abs/o/lute");
    TEST_EQUAL(r_r_p("/abs/o/lute", "/foo"), "/abs/o/lute");
    TEST_EQUAL(r_r_p("/abs/o/lute", "/foo/"), "/abs/o/lute");
    TEST_EQUAL(r_r_p("/abs/o/lute", "foo/bar"), "/abs/o/lute");
    TEST_EQUAL(r_r_p("/abs/o/lute", "foo/bar/"), "/abs/o/lute");
    TEST_EQUAL(r_r_p("/abs/o/lute", "/foo/bar"), "/abs/o/lute");
    TEST_EQUAL(r_r_p("/abs/o/lute", "/foo/bar/"), "/abs/o/lute");
    TEST_EQUAL(r_r_p("rel/a/tive", ""), "rel/a/tive");
    TEST_EQUAL(r_r_p("rel/a/tive", "/"), "/rel/a/tive");
    TEST_EQUAL(r_r_p("rel/a/tive", "//"), "//rel/a/tive");
    TEST_EQUAL(r_r_p("rel/a/tive", "foo"), "rel/a/tive");
    TEST_EQUAL(r_r_p("rel/a/tive", "foo/"), "foo/rel/a/tive");
    TEST_EQUAL(r_r_p("rel/a/tive", "/foo"), "/rel/a/tive");
    TEST_EQUAL(r_r_p("rel/a/tive", "/foo/"), "/foo/rel/a/tive");
    TEST_EQUAL(r_r_p("rel/a/tive", "foo/bar"), "foo/rel/a/tive");
    TEST_EQUAL(r_r_p("rel/a/tive", "foo/bar/"), "foo/bar/rel/a/tive");
    TEST_EQUAL(r_r_p("rel/a/tive", "/foo/bar"), "/foo/rel/a/tive");
    TEST_EQUAL(r_r_p("rel/a/tive", "/foo/bar/"), "/foo/bar/rel/a/tive");
#ifndef __WIN32__
    TEST_EQUAL(r_r_p("/abs/o/lute", "/foo\\bar"), "/abs/o/lute");
    TEST_EQUAL(r_r_p("rel/a/tive", "/foo\\bar"), "/rel/a/tive");
#else
    TEST_EQUAL(r_r_p("\\dos\\path", ""), "\\dos\\path");
    TEST_EQUAL(r_r_p("\\dos\\path", "/"), "\\dos\\path");
    TEST_EQUAL(r_r_p("\\dos\\path", "\\"), "\\dos\\path");
    TEST_EQUAL(r_r_p("\\dos\\path", "c:"), "c:\\dos\\path");
    TEST_EQUAL(r_r_p("\\dos\\path", "c:\\"), "c:\\dos\\path");
    TEST_EQUAL(r_r_p("\\dos\\path", "c:\\temp"), "c:\\dos\\path");
    TEST_EQUAL(r_r_p("\\dos\\path", "c:\\temp\\"), "c:\\dos\\path");
    TEST_EQUAL(r_r_p("rel/a/tive", "\\"), "\\rel/a/tive");
    TEST_EQUAL(r_r_p("rel/a/tive", "foo\\"), "foo\\rel/a/tive");
    TEST_EQUAL(r_r_p("rel\\a\\tive", "/foo/"), "/foo/rel\\a\\tive");
    TEST_EQUAL(r_r_p("rel/a/tive", "c:/foo/bar"), "c:/foo/rel/a/tive");
    TEST_EQUAL(r_r_p("rel/a/tive", "c:foo/bar/"), "c:foo/bar/rel/a/tive");
    TEST_EQUAL(r_r_p("rel/a/tive", "c:"), "c:rel/a/tive");
    TEST_EQUAL(r_r_p("rel/a/tive", "c:\\"), "c:\\rel/a/tive");
    TEST_EQUAL(r_r_p("C:rel/a/tive", "c:\\foo\\bar"), "C:\\foo\\rel/a/tive");
    TEST_EQUAL(r_r_p("C:rel/a/tive", "c:"), "C:rel/a/tive");
    // This one is impossible to reliably resolve without knowing the current
    // drive - if it is C:, then the answer is: "C:/abs/o/rel/a/tive"
    TEST_EQUAL(r_r_p("C:rel/a/tive", "/abs/o/lute"), "C:rel/a/tive");
    // UNC paths tests:
    TEST_EQUAL(r_r_p("\\\\SRV\\VOL\\FILE", "/a/b"), "\\\\SRV\\VOL\\FILE");
    TEST_EQUAL(r_r_p("rel/a/tive", "\\\\SRV\\VOL\\DIR\\FILE"), "\\\\SRV\\VOL\\DIR\\rel/a/tive");
    TEST_EQUAL(r_r_p("/abs/o/lute", "\\\\SRV\\VOL\\FILE"), "\\\\SRV\\VOL/abs/o/lute");
    TEST_EQUAL(r_r_p("/abs/o/lute", "\\\\S\\V\\FILE"), "\\\\S\\V/abs/o/lute");
    TEST_EQUAL(r_r_p("/abs/o/lute", "\\\\S\\V\\"), "\\\\S\\V/abs/o/lute");
    TEST_EQUAL(r_r_p("/abs/o/lute", "\\\\S\\V"), "\\\\S\\V/abs/o/lute");
    TEST_EQUAL(r_r_p("//SRV/VOL/FILE", "/a/b"), "//SRV/VOL/FILE");
    TEST_EQUAL(r_r_p("rel/a/tive", "//SRV/VOL/DIR/FILE"), "//SRV/VOL/DIR/rel/a/tive");
    TEST_EQUAL(r_r_p("/abs/o/lute", "//SRV/VOL/FILE"), "//SRV/VOL/abs/o/lute");
    TEST_EQUAL(r_r_p("/abs/o/lute", "//S/V/FILE"), "//S/V/abs/o/lute");
    TEST_EQUAL(r_r_p("/abs/o/lute", "//S/V/"), "//S/V/abs/o/lute");
    TEST_EQUAL(r_r_p("/abs/o/lute", "//S/V"), "//S/V/abs/o/lute");
    TEST_EQUAL(r_r_p("/abs/o/lute", "\\\\?\\C:\\wibble"), "\\\\?\\C:\\abs\\o\\lute");
    TEST_EQUAL(r_r_p("/abs/o/lute", "\\\\?\\UNC\\S\\V"), "\\\\?\\UNC\\S\\V\\abs\\o\\lute");
    TEST_EQUAL(r_r_p("/abs/o/lute", "\\\\?\\UNC\\S\\V\\"), "\\\\?\\UNC\\S\\V\\abs\\o\\lute");
    TEST_EQUAL(r_r_p("/abs/o/lute", "\\\\?\\UNC\\S\\V\\TMP\\README.TXT"), "\\\\?\\UNC\\S\\V\\abs\\o\\lute");
    TEST_EQUAL(r_r_p("r/elativ/e", "\\\\?\\C:\\wibble"), "\\\\?\\C:\\r\\elativ\\e");
    TEST_EQUAL(r_r_p("r/elativ/e", "\\\\?\\C:\\wibble\\wobble"), "\\\\?\\C:\\wibble\\r\\elativ\\e");
#if 0 // Is this a valid testcase?  It fails, but isn't relevant to Xapian.
    TEST_EQUAL(r_r_p("r/elativ/e", "\\\\?\\UNC\\S\\V"), "\\\\?\\UNC\\S\\V\\r\\elativ\\e");
#endif
    TEST_EQUAL(r_r_p("r/elativ/e", "\\\\?\\UNC\\S\\V\\"), "\\\\?\\UNC\\S\\V\\r\\elativ\\e");
    TEST_EQUAL(r_r_p("r/elativ/e", "\\\\?\\UNC\\S\\V\\TMP\\README.TXT"), "\\\\?\\UNC\\S\\V\\TMP\\r\\elativ\\e");
#endif
}

static void
check_double_serialisation(double u)
{
    // Since C++11, std::string::data() is specified to return a pointer to a
    // buffer including a terminating nul (the same as encoded.c_str()).  This
    // means that valgrind won't catch a read one past the end of the
    // serialised value, so we copy just the serialised value into a temporary
    // buffer with uninitialised space after it.
    char buf[16];
    string encoded = serialise_double(u);
    // Xapian 2 switched to serialising doubles as little-endian IEEE 754
    // doubles, so the encoded size should always be exactly 8 bytes.
    TEST_EQUAL(encoded.size(), 8);
    memcpy(buf, encoded.data(), encoded.size());
    // Put a NULL pointer either side, to catch incrementing/decrementing at
    // the wrong level of indirection (regression test for a bug in an
    // unreleased version).
    const char* ptr[3] = { nullptr, buf, nullptr };
    const char* end = ptr[1] + encoded.size();
    double v = unserialise_double(&(ptr[1]), end);
    tout.str(string());
    tout << u << " -> " << v << ", difference = " << v - u << '\n';
    tout << "FLT_RADIX = " << FLT_RADIX << '\n';
    tout << "DBL_MAX_EXP = " << DBL_MAX_EXP << '\n';
    TEST_EQUAL(u, v);
    // +0.0 and -0.0 compare equal so explicitly check the signbits match too.
    TEST_EQUAL(!!signbit(u), !!signbit(v));
    TEST_EQUAL(static_cast<const void*>(ptr[1]), static_cast<const void*>(end));
}

// Check serialisation of doubles.
DEFINE_TESTCASE(serialisedouble1) {
    static const double test_values[] = {
        3.14159265,
        1e57,
        123.1,
        257.12,
        1234.567e123,
        255.5,
        256.125,
        257.03125,
    };

    {
        // Test decoding a known pre-encoded value.  Regression test for
        // bug introduced in 2.0.0 and fixed in 2.2.0, which only affects
        // big-endian platforms which don't use IEEE double representation.
        static const char endianness_check[8] = {
            0, 0, 0, 0, 0, 0, 0x45, 0x40
        };
        const char * p = endianness_check;
        TEST_EQUAL(unserialise_double(&p, p + 8), 42.0);
        TEST_EQUAL(p - endianness_check, 8);
    }

    check_double_serialisation(0.0);
    check_double_serialisation(-0.0);
    check_double_serialisation(1.0);
    check_double_serialisation(-1.0);
    check_double_serialisation(DBL_MAX);
    check_double_serialisation(-DBL_MAX);
    check_double_serialisation(DBL_MIN);
    check_double_serialisation(-DBL_MIN);

    for (double val : test_values) {
        check_double_serialisation(val);
        check_double_serialisation(-val);
        check_double_serialisation(1.0 / val);
        check_double_serialisation(-1.0 / val);
    }
}

// Test pack_uint() and unpack_uint().
static void test_packuint1()
{
    size_t n = 0;
    while (n < 0xff000000) {
        string s;
        pack_uint(s, n);
        const char* p = s.data();
        const char* p_end = p + s.size();
        size_t decoded_n;
        TEST(unpack_uint(&p, p_end, &decoded_n));
        if (n != decoded_n || p != p_end) tout << "[" << s << "]\n";
        TEST_EQUAL(n, decoded_n);
        TEST_EQUAL(p_end - p, 0);
        if (n < 5000) {
            ++n;
        } else {
            n += 53643;
        }
    }
}

/// Test pack_uint_preserving_sort().
static void test_pack_uint_preserving_sort1()
{
    string prev_packed;
    for (unsigned int i = 0; i != 1000; ++i) {
        string packed;
        pack_uint_preserving_sort(packed, i);
        const char* ptr = packed.data();
        const char* end = ptr + packed.size();
        unsigned int result;
        TEST(unpack_uint_preserving_sort(&ptr, end, &result));
        TEST_EQUAL(result, i);
        TEST(ptr == end);
        TEST_REL(prev_packed, <, packed);
        swap(prev_packed, packed);
    }
    for (unsigned int i = 2345; i < 65000; i += 113) {
        string packed;
        pack_uint_preserving_sort(packed, i);
        const char* ptr = packed.data();
        const char* end = ptr + packed.size();
        unsigned int result;
        TEST(unpack_uint_preserving_sort(&ptr, end, &result));
        TEST_EQUAL(result, i);
        TEST(ptr == end);
        TEST_REL(prev_packed, <, packed);
        swap(prev_packed, packed);
    }
    for (unsigned int i = 65000; ; i = (i << 1) ^ 1337) {
        string packed;
        pack_uint_preserving_sort(packed, i);
        const char* ptr = packed.data();
        const char* end = ptr + packed.size();
        unsigned int result;
        TEST(unpack_uint_preserving_sort(&ptr, end, &result));
        TEST_EQUAL(result, i);
        TEST(ptr == end);
        TEST_REL(prev_packed, <, packed);
        swap(prev_packed, packed);
        if (i & 0x80000000u) break;
    }

    /* Test packing multiple numbers to one string. */
    string packed;
    for (unsigned int i = 23456; i < 765432; i += 1131) {
        pack_uint_preserving_sort(packed, i);
    }
    const char* ptr = packed.data();
    const char* end = ptr + packed.size();
    for (unsigned int i = 23456; i < 765432; i += 1131) {
        unsigned int result;
        TEST(unpack_uint_preserving_sort(&ptr, end, &result));
        TEST_EQUAL(result, i);
    }
    TEST(ptr == end);
}

static void
packstring1_helper(size_t len)
{
    string s;
    pack_string(s, string(len, 'x'));
    {
        const char* p = s.data();
        const char* p_end = p + s.size();
        // unpack_string() should overwrite any existing value.
        string r = "dummy";
        TEST(unpack_string(&p, p_end, r));
        TEST_EQUAL(r.size(), len);
        TEST_EQUAL(r.find_first_not_of('x'), r.npos);
        TEST(p == p_end);

        string_view v;
        p = s.data();
        TEST(unpack_string_view(&p, p_end, v));
        TEST_EQUAL(v.size(), len);
        TEST_EQUAL(v.find_first_not_of('x'), v.npos);
        TEST_EQUAL(v.data() + v.size(), p);
        TEST(p == p_end);
    }
    s += 'x';
    {
        const char* p = s.data();
        const char* p_end = p + s.size();
        // unpack_string() should overwrite any existing value.
        string r = "dummy";
        TEST(unpack_string(&p, p_end, r));
        TEST_EQUAL(r.size(), len);
        TEST_EQUAL(r.find_first_not_of('x'), r.npos);
        TEST_EQUAL(p_end - p, 1);

        string_view v;
        p = s.data();
        TEST(unpack_string_view(&p, p_end, v));
        TEST_EQUAL(v.size(), len);
        TEST_EQUAL(v.find_first_not_of('x'), v.npos);
        TEST_EQUAL(v.data() + v.size(), p);
        TEST_EQUAL(p_end - p, 1);
    }
    // Test truncated encodings fail to unpack.
    size_t trunc_len = s.size() - 2;
    do {
        const char* p = s.data();
        const char* p_end = p + trunc_len;
        string r;
        TEST(!unpack_string(&p, p_end, r));
        TEST(!p);

        string_view v;
        p = s.data();
        TEST(!unpack_string_view(&p, p_end, v));
        TEST(!p);
        trunc_len >>= 1;
    } while (trunc_len);
}

// Test pack_string(), unpack_string() and unpack_string_view().
static void test_packstring1()
{
    packstring1_helper(0);
    packstring1_helper(1);
    // Nothing magic here, just test a range of odd and even values.
    for (size_t n = 2; n < 1000; n = (n + 1) * 2 + (n >> 1)) {
        packstring1_helper(n);
    }
}

// Test pack_string_empty()
static void test_packstring2()
{
    string s;
    pack_string(s, {});
    string s_empty;
    pack_string_empty(s_empty);
    TEST_EQUAL(s, s_empty);
}

#ifdef XAPIAN_HAS_REMOTE_BACKEND
// Check serialisation of Xapian::Error.
static void test_serialiseerror1()
{
    string enoent_msg = errno_to_string(ENOENT);
    Xapian::DatabaseOpeningError e("Failed to open database", ENOENT);
    // Regression test for bug in 1.0.0 - it didn't convert errno values for
    // get_description() if they hadn't already been converted.
    TEST_STRINGS_EQUAL(e.get_description(), "DatabaseOpeningError: Failed to open database (" + enoent_msg + ")");

    TEST_STRINGS_EQUAL(e.get_error_string(), enoent_msg);

    string serialisation = serialise_error(e);

    // Test if unserialise_error() throws with a flag to avoid the possibility
    // of an "unreachable code" warning when we get around to marking
    // unserialise_error() as "noreturn".
    bool threw = false;
    try {
        // unserialise_error throws an exception.
        unserialise_error(serialisation, "", "");
    } catch (const Xapian::Error & ecaught) {
        TEST_STRINGS_EQUAL(ecaught.get_error_string(), enoent_msg);
        threw = true;
    }
    TEST(threw);

    // Check that the original is still OK.
    TEST_STRINGS_EQUAL(e.get_error_string(), enoent_msg);

    // Regression test - in 1.0.0, copying used to duplicate the error_string
    // pointer, resulting in double calls to free().
    Xapian::DatabaseOpeningError ecopy(e);
    TEST_STRINGS_EQUAL(ecopy.get_error_string(), enoent_msg);
}
#endif

static const double test_sortableserialise_numbers[] = {
    -HUGE_VAL,
    -DBL_MAX,
    -exp2(1022),
    -1024.5,
    -3.14159265358979323846,
    -3,
    -2,
    -1.8,
    -1.1,
    -1,
    -0.5,
    -0.2,
    -0.1,
    -0.000005,
    -0.000002,
    -0.000001,
    -exp2(-1023),
    -exp2(-1024),
    -exp2(-1074),
    -DBL_MIN,
    0,
    DBL_MIN,
    exp2(-1074),
    exp2(-1024),
    exp2(-1023),
    0.000001,
    0.000002,
    0.000005,
    0.1,
    0.2,
    0.5,
    1,
    1.1,
    1.8,
    2,
    3,
    3.14159265358979323846,
    1024.5,
    exp2(1022),
    DBL_MAX,
    HUGE_VAL,
};

// Test serialisation and unserialisation of various numbers.
// This is actually a public API, but we want extra assertions in the code
// while we test it.
static void test_sortableserialise1()
{
    double prevnum = 0;
    string prevstr;
    bool started = false;
    for (double num : test_sortableserialise_numbers) {
        tout << "Number: " << num << '\n';
        string str = Xapian::sortable_serialise(num);
        tout << "String: " << str << '\n';
        TEST_EQUAL(Xapian::sortable_unserialise(str), num);

        if (started) {
            int num_cmp = 0;
            if (prevnum < num) {
                num_cmp = -1;
            } else if (prevnum > num) {
                num_cmp = 1;
            }
            int str_cmp = 0;
            if (prevstr < str) {
                str_cmp = -1;
            } else if (prevstr > str) {
                str_cmp = 1;
            }

            TEST_AND_EXPLAIN(num_cmp == str_cmp,
                             "Numbers " << prevnum << " and " << num <<
                             " don't sort the same way as their string "
                             "counterparts");
        }

        prevnum = num;
        prevstr = str;
        started = true;
    }
}

template<typename S>
inline static void tostring_helper() {
    const S max_val = numeric_limits<S>::max();
    const S min_val = numeric_limits<S>::min();
    tout << "Testing with tostring_helper\n";
    std::ostringstream oss;
    oss << (long long)max_val;
    TEST_EQUAL(str(max_val), oss.str());
    oss.str("");
    oss.clear();

    oss << (long long)min_val;
    TEST_EQUAL(str(min_val), oss.str());
    oss.str("");
    oss.clear();
}

static void test_tostring1()
{
    TEST_EQUAL(str(0), "0");
    TEST_EQUAL(str(0u), "0");
    TEST_EQUAL(str(1), "1");
    TEST_EQUAL(str(1u), "1");
    TEST_EQUAL(str(9), "9");
    TEST_EQUAL(str(9u), "9");
    TEST_EQUAL(str(10), "10");
    TEST_EQUAL(str(10u), "10");
    TEST_EQUAL(str(-1), "-1");
    TEST_EQUAL(str(-9), "-9");
    TEST_EQUAL(str(-10), "-10");
    TEST_EQUAL(str(0x7f), "127");
    TEST_EQUAL(str(-0x80), "-128");
    TEST_EQUAL(str(0x7fff), "32767");
    TEST_EQUAL(str(0xffffffff), "4294967295");
    TEST_EQUAL(str(0x7fffffff), "2147483647");
    TEST_EQUAL(str(0x7fffffffu), "2147483647");
    TEST_EQUAL(str(-0x7fffffff), "-2147483647");

    tostring_helper<char>();
    tostring_helper<short>();
    tostring_helper<int>();
    tostring_helper<long>();
    tostring_helper<long long>();

#ifdef __WIN32__
    /* Test the 64 bit integer conversion to string.
     * (Currently only exists for windows.)
     */
    TEST_EQUAL(str(10ll), "10");
    TEST_EQUAL(str(-10ll), "-10");
    TEST_EQUAL(str(0x200000000ll), "8589934592");
// We don't currently have an "unsigned long long" version since it's not required
// anywhere in the library.
//    TEST_EQUAL(str(0x200000000ull), "8589934592");
#endif
}

/// Regression test for bug fixed in 1.1.1.
static void test_strbool1()
{
    TEST_EQUAL(str(true), "1");
    TEST_EQUAL(str(false), "0");
}

static void test_closefrom1()
{
#ifndef __WIN32__
    // Simple test.  Start from 13 as on macOS the FDTracker seems to get fd
    // 10 and we don't want to collide with that.
    closefrom(13);

    // Simple test when there are definitely no fds to close.
    closefrom(42);

    // Test passing a really high threshold.
    closefrom(INT_MAX);

    // Open some fds and check the expected ones are closed.
    TEST_EQUAL(dup2(1, 14), 14);
    TEST_EQUAL(dup2(1, 15), 15);
    TEST_EQUAL(dup2(1, 18), 18);
    closefrom(15);
    TEST_EQUAL(close(14), 0);
    TEST(close(15) == -1 && errno == EBADF);
    TEST(close(18) == -1 && errno == EBADF);
#endif
}

static void test_shard1()
{
    for (Xapian::docid did = 1; did != 10; ++did) {
        for (Xapian::doccount n = 1; n != 10; ++n) {
            Xapian::docid s_did = shard_docid(did, n);
            Xapian::doccount shard = shard_number(did, n);
            TEST_EQUAL(s_did, (did - 1) / n + 1);
            TEST_EQUAL(shard, (did - 1) % n);
            if (n == 1)
                TEST_EQUAL(did, s_did);
            if (did == 1)
                TEST_EQUAL(s_did, 1);
            if (s_did == 1)
                TEST(did <= n);
            TEST(s_did != 0);
            TEST(s_did <= did);
            TEST(shard < n);
            TEST_EQUAL(did, unshard(s_did, shard, n));
        }
    }
}

static void test_uuid1()
{
    Uuid uuid, uuid2;

    // Test a generated uuid.
    uuid.generate();
    TEST(!uuid.is_null());
    string str = uuid.to_string();
    TEST_EQUAL(str.size(), 36);
    TEST_NOT_EQUAL(str, "00000000-0000-0000-0000-000000000000");
    // Check UUID pattern is correct and that upper case is not used.
    for (int i = 0; i != 8; ++i) {
        unsigned char ch = str[i];
        TEST(isxdigit(ch));
        TEST(!isupper(ch));
    }
    TEST_EQUAL(str[8], '-');
    for (int i = 9; i != 13; ++i) {
        unsigned char ch = str[i];
        TEST(isxdigit(ch));
        TEST(!isupper(ch));
    }
    TEST_EQUAL(str[13], '-');
    for (int i = 14; i != 18; ++i) {
        unsigned char ch = str[i];
        TEST(isxdigit(ch));
        TEST(!isupper(ch));
    }
    TEST_EQUAL(str[18], '-');
    for (int i = 19; i != 23; ++i) {
        unsigned char ch = str[i];
        TEST(isxdigit(ch));
        TEST(!isupper(ch));
    }
    TEST_EQUAL(str[23], '-');
    for (int i = 24; i != 36; ++i) {
        unsigned char ch = str[i];
        TEST(isxdigit(ch));
        TEST(!isupper(ch));
    }

    uuid2.parse(str);
    TEST(memcmp(uuid.data(), uuid2.data(), uuid.BINARY_SIZE) == 0);

    // Check the variant is "10x" and the version between 1 and 5.  Mostly this
    // is to catch bugs where the platform's API for generating UUIDs uses a
    // different endianness for fields (which we've run into under both WIN32
    // and FreeBSD).
    TEST_EQUAL(uuid.data()[8] & 0xc0, 0x80);
    TEST_REL(str[19], >=, '8');
    TEST_REL(str[19], <=, 'b');
    TEST_REL(int(uuid.data()[6]), >=, 0x10);
    TEST_REL(int(uuid.data()[6]), <=, 0x5f);
    TEST_REL(str[14], >=, '1');
    TEST_REL(str[14], <=, '5');

    // Test generating another uuid gives us a different non-null uuid.
    uuid2.generate();
    TEST(!uuid2.is_null());
    TEST(memcmp(uuid.data(), uuid2.data(), uuid.BINARY_SIZE) != 0);

    // Test null uuid.
    uuid.clear();
    TEST(uuid.is_null());
    str = uuid.to_string();
    TEST_EQUAL(str, "00000000-0000-0000-0000-000000000000");
    uuid2.generate();
    TEST(!uuid2.is_null());
    uuid2.parse(str);
    TEST(memcmp(uuid.data(), uuid2.data(), uuid.BINARY_SIZE) == 0);
}

// Classes used by movesupport1 test
class A : public Xapian::Internal::intrusive_base {
    int x = 0;
  public:
    explicit A(int x_) : x(x_) {}

    int get_x() const {
        return x;
    }
};

class B : public Xapian::Internal::opt_intrusive_base {
    int x = 0;
    bool & alive;
  public:
    B(int x_, bool & alive_) : x(x_), alive(alive_) {
        alive = true;
    }

    ~B() {
        alive = false;
    }

    int get_x() const {
        return x;
    }

    B * release() {
        opt_intrusive_base::release();
        return this;
    }
};

static void test_movesupport1()
{
    {
        // Test move semantics support for intrusive_ptr class
        Xapian::Internal::intrusive_ptr<A> p1(new A{5});
        Xapian::Internal::intrusive_ptr<A> p3;

        // Test move constructor
        Xapian::Internal::intrusive_ptr<A> p2(std::move(p1));
        TEST(p2);
        TEST_EQUAL(p2->get_x(), 5);
        TEST(p1.get() == nullptr);
        TEST(!p1);

        // Test move assignment
        p3 = std::move(p2);
        TEST(p3);
        TEST_EQUAL(p3->get_x(), 5);
        TEST(p2.get() == nullptr);
        TEST(!p2);
    }

    {
        // Same test for intrusive_ptr_nonnull class
        Xapian::Internal::intrusive_ptr_nonnull<A> p1(new A{5});
        Xapian::Internal::intrusive_ptr_nonnull<A> p3(new A{6});

        // Test move constructor
        Xapian::Internal::intrusive_ptr_nonnull<A> p2(std::move(p1));
        TEST(p2.get());
        TEST_EQUAL(p2->get_x(), 5);

        // Test move assignment
        p3 = std::move(p2);
        TEST(p3.get());
        TEST_EQUAL(p3->get_x(), 5);
    }

    bool alive = false;
    {
        // Same test for opt_intrusive_ptr class
        B * b1 = new B{5, alive};
        b1->release();
        Xapian::Internal::opt_intrusive_ptr<B> p1(b1);
        Xapian::Internal::opt_intrusive_ptr<B> p3;

        // Test move constructor
        Xapian::Internal::opt_intrusive_ptr<B> p2(std::move(p1));
        TEST(p2);
        TEST_EQUAL(p2->get_x(), 5);
        TEST(p1.get() == nullptr);
        TEST(!p1);
        TEST_EQUAL(alive, true);

        // Test move assignment
        p3 = std::move(p2);
        TEST(p3);
        TEST_EQUAL(p3->get_x(), 5);
        TEST(p2.get() == nullptr);
        TEST(!p2);
        TEST_EQUAL(alive, true);
    }
    // Test that object b1 has been deleted.
    TEST_EQUAL(alive, false);
}

static void test_addoverflows1()
{
    const auto ulong_max = numeric_limits<unsigned long>::max();
    const auto uint_max = numeric_limits<unsigned int>::max();
    const auto ushort_max = numeric_limits<unsigned short>::max();
    const auto uchar_max = numeric_limits<unsigned char>::max();

    unsigned long res_ulong;
    unsigned res_uint;
    unsigned short res_ushort;
    unsigned char res_uchar;

    TEST(!add_overflows(0UL, 0UL, res_ulong));
    TEST_EQUAL(res_ulong, 0);
    TEST(!add_overflows(0UL, 0UL, res_uint));
    TEST_EQUAL(res_uint, 0);
    TEST(!add_overflows(0UL, 0UL, res_ushort));
    TEST_EQUAL(res_ushort, 0);
    TEST(!add_overflows(0UL, 0UL, res_uchar));
    TEST_EQUAL(res_uchar, 0);

    TEST(add_overflows(ulong_max, 1UL, res_ulong));
    TEST_EQUAL(res_ulong, 0);
    TEST(add_overflows(uint_max, 1UL, res_uint));
    TEST_EQUAL(res_uint, 0);
    TEST(add_overflows(ushort_max, 1UL, res_ushort));
    TEST_EQUAL(res_ushort, 0);
    TEST(add_overflows(uchar_max, 1UL, res_uchar));
    TEST_EQUAL(res_uchar, 0);

    TEST(add_overflows(1UL, ulong_max, res_ulong));
    TEST_EQUAL(res_ulong, 0);
    TEST(add_overflows(1UL, uint_max, res_uint));
    TEST_EQUAL(res_uint, 0);
    TEST(add_overflows(1UL, ushort_max, res_ushort));
    TEST_EQUAL(res_ushort, 0);
    TEST(add_overflows(1UL, uchar_max, res_uchar));
    TEST_EQUAL(res_uchar, 0);

    TEST(add_overflows(ulong_max, ulong_max, res_ulong));
    TEST_EQUAL(res_ulong, ulong_max - 1UL);
    TEST(add_overflows(uint_max, uint_max, res_uint));
    TEST_EQUAL(res_uint, uint_max - 1UL);
    TEST(add_overflows(ushort_max, ushort_max, res_ushort));
    TEST_EQUAL(res_ushort, ushort_max - 1UL);
    TEST(add_overflows(uchar_max, uchar_max, res_uchar));
    TEST_EQUAL(res_uchar, uchar_max - 1UL);

    res_uchar = 1;
    TEST(add_overflows(res_uchar, unsigned(uchar_max) + 1U, res_uchar));
    TEST_EQUAL(res_uchar, 1);
}

static void test_suboverflows1()
{
    unsigned long res;
    TEST(!sub_overflows(0UL, 0UL, res));
    TEST_EQUAL(res, 0);

    TEST(sub_overflows(0UL, 1UL, res));
    TEST_EQUAL(res, ULONG_MAX);

    TEST(sub_overflows(ULONG_MAX - 1UL, ULONG_MAX, res));
    TEST_EQUAL(res, ULONG_MAX);

    TEST(sub_overflows(0UL, ULONG_MAX, res));
    TEST_EQUAL(res, 1);
}

static void test_muloverflows1()
{
    unsigned long res;
    TEST(!mul_overflows(0UL, 0UL, res));
    TEST_EQUAL(res, 0);

    TEST(!mul_overflows(ULONG_MAX, 0UL, res));
    TEST_EQUAL(res, 0);

    TEST(!mul_overflows(0UL, ULONG_MAX, res));
    TEST_EQUAL(res, 0);

    TEST(!mul_overflows(ULONG_MAX, 1UL, res));
    TEST_EQUAL(res, ULONG_MAX);

    TEST(!mul_overflows(1UL, ULONG_MAX, res));
    TEST_EQUAL(res, ULONG_MAX);

    TEST(mul_overflows((ULONG_MAX >> 1UL) + 1UL, 2UL, res));
    TEST_EQUAL(res, 0);

    TEST(mul_overflows(2UL, (ULONG_MAX >> 1UL) + 1UL, res));
    TEST_EQUAL(res, 0);

    TEST(mul_overflows(ULONG_MAX, ULONG_MAX, res));
}

template<typename U, typename T>
inline static void
test_parse_unsigned(const char* s, T expect)
{
    U val;
    TEST(parse_unsigned(s, val));
    TEST_EQUAL(val, expect);

    // We want to test the variant which takes a length.  Copy the string into
    // a freshly allocated block so if the implementation reads beyond the
    // length it can reliably be detected by valgrind and sanitisers.
    size_t len = strlen(s);
    unique_ptr<char[]> block(new char[len]);
    memcpy(block.get(), s, len);
    U val2;
    TEST(parse_unsigned(block.get(), len, val2));
    TEST_EQUAL(val2, expect);
}

template<typename U>
inline static void
test_parse_unsigned_fails(const char* s)
{
    U val;
    TEST(!parse_unsigned(s, val));

    // We want to test the variant which takes a length.  Copy the string into
    // a freshly allocated block so if the implementation reads beyond the
    // length it can reliably be detected by valgrind and sanitisers.
    size_t len = strlen(s);
    unique_ptr<char[]> block(new char[len]);
    memcpy(block.get(), s, len);
    U val2;
    TEST(!parse_unsigned(block.get(), len, val2));
}

template<typename U>
inline static void parseunsigned_helper() {
    constexpr U max_val = numeric_limits<U>::max();
    tout << "Testing with parseunsigned_helper\n";

    test_parse_unsigned<U>("0", 0u);
    test_parse_unsigned<U>("99", 99u);
    test_parse_unsigned<U>(str(max_val).c_str(), max_val);

    test_parse_unsigned_fails<U>("");
    test_parse_unsigned_fails<U>("-1");
    test_parse_unsigned_fails<U>("abc");
    test_parse_unsigned_fails<U>("0a");
    // Only test if we can construct a value one larger easily.
    constexpr auto max_ull = numeric_limits<unsigned long long>::max();
    if constexpr (max_val != max_ull) {
        test_parse_unsigned_fails<U>(str(max_val + 1ull).c_str());
    }
}

static void test_parseunsigned1()
{
    parseunsigned_helper<unsigned char>();
    parseunsigned_helper<unsigned short>();
    parseunsigned_helper<unsigned>();
    parseunsigned_helper<unsigned long>();
    parseunsigned_helper<unsigned long long>();
}

template<typename S, typename T>
inline static void
test_parse_signed(const char* s, T expect)
{
    S val;
    TEST(parse_signed(s, val));
    TEST_EQUAL(val, expect);

    // We want to test the variant which takes a length.  Copy the string into
    // a freshly allocated block so if the implementation reads beyond the
    // length it can reliably be detected by valgrind and sanitisers.
    size_t len = strlen(s);
    unique_ptr<char[]> block(new char[len]);
    memcpy(block.get(), s, len);
    S val2;
    TEST(parse_signed(block.get(), len, val2));
    TEST_EQUAL(val2, expect);
}

template<typename S>
inline static void
test_parse_signed_fails(const char* s)
{
    S val;
    TEST(!parse_signed(s, val));

    // We want to test the variant which takes a length.  Copy the string into
    // a freshly allocated block so if the implementation reads beyond the
    // length it can reliably be detected by valgrind and sanitisers.
    size_t len = strlen(s);
    unique_ptr<char[]> block(new char[len]);
    memcpy(block.get(), s, len);
    S val2;
    TEST(!parse_signed(block.get(), len, val2));
}

template<typename S>
inline static void parsesigned_helper() {
    const S max_val = numeric_limits<S>::max();
    const S min_val = numeric_limits<S>::min();

    tout << "Testing with parsesigned_helper\n";
    test_parse_signed<S>("0", 0);
    test_parse_signed<S>("99", 99);
    test_parse_signed<S>("-99", -99);
    test_parse_signed<S>(str(max_val).c_str(), max_val);
    test_parse_signed<S>(str(min_val).c_str(), min_val);

    test_parse_signed_fails<S>("");
    test_parse_signed_fails<S>("abc");
    test_parse_signed_fails<S>("0a");
    test_parse_signed_fails<S>("-99a");
    test_parse_signed_fails<S>("-a99");
    test_parse_signed_fails<S>("--99");

    unsigned long long one_too_large = max_val + 1ull;
    test_parse_signed_fails<S>(str(one_too_large).c_str());

    // We need to use an unsigned long long here so this works when S is
    // long long.  The somewhat contorted way we calculate this is to
    // avoid unsigned overflow and value-changing implicit conversions.
    // These aren't undefined behaviour, but we want to limit where they
    // happen in the library to a few low-level places and ubsan's extra
    // checks provide a way to check that, so keeping the testsuite clean
    // of such warnings is useful.
    unsigned long long one_too_small_negated =
        static_cast<unsigned long long>(-(min_val + 1)) + 2ull;
    test_parse_signed_fails<S>(("-" + str(one_too_small_negated)).c_str());
}

static void test_parsesigned1()
{
    parsesigned_helper<signed char>();
    parsesigned_helper<short>();
    parsesigned_helper<int>();
    parsesigned_helper<long>();
    parsesigned_helper<long long>();
}

/// Test working with a block-based file using functions from io_utils.h.
static void test_ioblock1()
try {
    const char* tmp_file = ".unittest_ioutils1";
    int fd = -1;
    try {
        constexpr int BLOCK_SIZE = 1024;

        fd = io_open_block_wr(tmp_file, true);
        TEST_REL(fd, >=, 0);

        string buf(BLOCK_SIZE, 'x');
        string out;

        // ZFS default blocksize is 128K so we need to write at least that far
        // into the file to be able to successfully detect support for sparse
        // files below.  We won't detect sparse file support if the blocksize
        // is larger, but that's not a problem.
        io_write_block(fd, buf.data(), BLOCK_SIZE, 128);
        out.resize(BLOCK_SIZE);
        io_read_block(fd, &out[0], BLOCK_SIZE, 128);
        TEST(buf == out);

        // Call io_sync() with no special flags and check it claims to work.
        // Checking it actually has any effect is much harder to do.
        TEST(io_sync(fd, 0));

        io_write_block(fd, buf.data(), BLOCK_SIZE, 129);
        out.resize(BLOCK_SIZE);
        io_read_block(fd, &out[0], BLOCK_SIZE, 129);
        TEST(buf == out);

        // Check that Xapian::DB_FULL_SYNC at least claims to work.  Checking
        // it actually has any effect is much harder to do.
        TEST(io_sync(fd, Xapian::DB_FULL_SYNC));

        if constexpr (sizeof(off_t) <= 4) {
            SKIP_TEST("Skipping rest of testcase - no Large File Support");
        }

#ifdef SEEK_HOLE
        struct stat statbuf;
        TEST(fstat(fd, &statbuf) == 0);

        off_t hole = lseek(fd, 0, SEEK_HOLE);
        if (hole < 0) {
            SKIP_TEST("Skipping rest of testcase - SEEK_HOLE failed");
        }
        if (hole >= statbuf.st_size) {
            SKIP_TEST("Skipping rest of testcase - sparse file support not "
                      "detected");
        }

        // Write a block at an offset a little above 4GB and check that we wrote
        // the specified block by checking the filesize.  This should catch bugs
        // which truncate the offset used.
        constexpr off_t high_offset = off_t(0x100000000 + BLOCK_SIZE);
        constexpr off_t high_block = high_offset / BLOCK_SIZE;
        try {
            io_write_block(fd, buf.data(), BLOCK_SIZE, high_block);
        } catch (const Xapian::DatabaseError& e) {
            if (e.get_error_string() == errno_to_string(EFBIG))
                SKIP_TEST("Skipping rest of testcase - FS doesn't allow a > 4GB "
                          "file");
            throw;
        }
        TEST(fstat(fd, &statbuf) == 0);
        TEST_EQUAL(statbuf.st_size, high_offset + BLOCK_SIZE);

        // io_sync(fd, Xapian::DB_NO_SYNC) should do nothing and return true.
        TEST(io_sync(fd, Xapian::DB_NO_SYNC));

        close(fd);

        fd = io_open_block_rd(tmp_file);

        // We can't easily test that io_readahead_block() actually does anything if
        // it returns true, but we can at least call it to check it doesn't crash.
        (void)io_readahead_block(fd, BLOCK_SIZE, high_block);

        // Check we can read back the same data we wrote.
        io_read_block(fd, &out[0], BLOCK_SIZE, high_block);
        TEST(buf == out);

        close(fd);
        fd = -1;
        io_unlink(tmp_file);
#else
        SKIP_TEST("Skipping rest of testcase - SEEK_HOLE not supported");
#endif
    } catch (...) {
        close(fd);
        io_unlink(tmp_file);
        throw;
    }
} catch (const Xapian::Error& e) {
    // Translate Xapian::Error exceptions to std::string exceptions which
    // utestsuite can catch.
    throw e.get_description();
}

DEFINE_TESTCASE(vec1) {
    Xapian::Vec<int> v_int;
    Xapian::Vec<double> v_double;
    Xapian::Vec<char> v_char;
    Xapian::Vec<const char*> v_cstring;
    for (int i = 0; i < 100; ++i) {
        v_int.push_back(i);
        v_double.push_back(double(i));
        v_char.push_back(char(i & 0xff));
        v_cstring.push_back("string");
    }
}

DEFINE_TESTCASE(vecdeleter1) {
    Xapian::VecUniquePtr<int> v_unique_int;
    struct U { int x; };
    Xapian::VecUniquePtr<U> v_unique_u;
    for (int i = 0; i < 100; ++i) {
        v_unique_int.push_back(new int(42));
        v_unique_u.push_back(new U());
    }
}

static const test_desc tests[] = {
    TESTCASE(simple_exceptions_work1),
    TESTCASE(class_exceptions_work1),
    TESTCASE(resolverelativepath1),
    TESTCASE(serialisedouble1),
    TESTCASE(packuint1),
    TESTCASE(pack_uint_preserving_sort1),
    TESTCASE(packstring1),
    TESTCASE(packstring2),
#ifdef XAPIAN_HAS_REMOTE_BACKEND
    TESTCASE(serialiseerror1),
#endif
    TESTCASE(sortableserialise1),
    TESTCASE(tostring1),
    TESTCASE(strbool1),
    TESTCASE(closefrom1),
    TESTCASE(shard1),
    TESTCASE(uuid1),
    TESTCASE(movesupport1),
    TESTCASE(addoverflows1),
    TESTCASE(suboverflows1),
    TESTCASE(muloverflows1),
    TESTCASE(parseunsigned1),
    TESTCASE(parsesigned1),
    TESTCASE(ioblock1),
    TESTCASE(vec1),
    TESTCASE(vecdeleter1),
    END_OF_TESTCASES
};

int main(int argc, char **argv)
try {
    test_driver::parse_command_line(argc, argv);
    return test_driver::run(tests);
} catch (const char * e) {
    cout << e << '\n';
    return 1;
}
