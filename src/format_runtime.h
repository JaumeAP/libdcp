/*
    Copyright (C) 2026 Jaume Puig

    This file is part of libdcp.

    libdcp is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.

    libdcp is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with libdcp.  If not, see <http://www.gnu.org/licenses/>.

    In addition, as a special exception, the copyright holders give
    permission to link the code of portions of this program with the
    OpenSSL library under certain conditions as described in each
    individual source file, and distribute linked combinations
    including the two.

    You must obey the GNU General Public License in all respects
    for all of the code used other than OpenSSL.  If you modify
    file(s) with this exception, you may extend this exception to your
    version of the file(s), but you are not obligated to do so.  If you
    do not wish to do so, delete this exception statement from your
    version.  If you delete this exception statement from all source
    files in the program, then also delete it here.
*/


/** @file  src/format_runtime.h
 *  @brief Formatting with a format string that is only known at run time.
 *  Internal header: not installed.
 */


#ifndef LIBDCP_FORMAT_RUNTIME_H
#define LIBDCP_FORMAT_RUNTIME_H


#include <fmt/format.h>
#include <string>


namespace dcp {


/** fmt::format() for a format string which is not a literal.  fmt::runtime() does the same but needs fmt 8,
 *  and we also build with older versions.
 *  @throw fmt::format_error if the format is not valid for args
 */
template <typename... Args>
std::string
format_runtime(std::string const& format, Args const&... args)
{
	return fmt::vformat(format, fmt::make_format_args(args...));
}


}


#endif
