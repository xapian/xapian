/** @file
 * @brief functions to convert classes to strings and back
 */
/* Copyright (C) 2006,2007,2008,2009,2012,2014,2024,2026 Olly Betts
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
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

#ifndef XAPIAN_INCLUDED_SERIALISE_H
#define XAPIAN_INCLUDED_SERIALISE_H

#include <string>
#include <string_view>

#include "xapian/weight.h"

// Forward class declarations:

namespace Xapian {
    class Document;
    class RSet;
}

/** Serialise a stats object.
 *
 *  @param stats    The stats object to serialise.
 *
 *  @return         Serialisation of @a stats.
 */
std::string serialise_stats(const Xapian::Weight::Internal &stats);

/** Unserialise a serialised stats object.
 *
 *  @param p        Pointer to data to unserialise.
 *  @param p_end    End of data to unserialise.
 *  @param stats    The stats object to unserialise to.
 */
void unserialise_stats(const char* p, const char* p_end,
                       Xapian::Weight::Internal& stats);

/** Serialise a Xapian::RSet object.
 *
 *  @param rset     The object to serialise.
 *
 *  @return         The serialisation of the Xapian::RSet object.
 */
std::string serialise_rset(const Xapian::RSet& rset);

/** Unserialise a serialised Xapian::RSet object.
 *
 *  @param s        The serialised object as a string.
 *
 *  @return         The unserialised Xapian::RSet object.
 */
Xapian::RSet unserialise_rset(std::string_view s);

/** Serialise a Xapian::Document object.
 *
 *  @param doc      The object to serialise.
 *
 *  @return         The serialisation of the Xapian::Document object.
 */
std::string serialise_document(const Xapian::Document &doc);

/** Unserialise a serialised Xapian::Document object.
 *
 *  @param s        The serialised object as a string.
 *
 *  @return         The unserialised Xapian::Document object.
 */
Xapian::Document unserialise_document(std::string_view s);

#endif
