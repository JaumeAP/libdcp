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


/** @file  test/verify_test_helpers.h
 *  @brief Helpers shared by the verification tests
 */


#ifndef LIBDCP_VERIFY_TEST_HELPERS_H
#define LIBDCP_VERIFY_TEST_HELPERS_H


#include "v_align.h"
#include "verify.h"
#include <boost/filesystem/path.hpp>
#include <boost/optional.hpp>
#include <list>
#include <memory>
#include <string>
#include <utility>
#include <vector>


namespace dcp {
class CPL;
class TextAsset;
}


/** Helpers for the tests of dcp::verify() */
namespace verify_test {


/** Stages passed to stage() since the list was last cleared */
extern std::list<std::pair<std::string, boost::optional<boost::filesystem::path>>> stages;

void stage (std::string s, boost::optional<boost::filesystem::path> p);
void progress (float);
void prepare_directory (boost::filesystem::path path);
std::string to_string (dcp::VerificationNote const& note);
void check_verify_result (std::vector<dcp::VerificationNote> notes, std::vector<dcp::VerificationNote> test_notes);
int count_notes (std::vector<dcp::VerificationNote> const& notes, dcp::VerificationNote::Code code);
void add_font (std::shared_ptr<dcp::TextAsset> asset);
dcp::VerificationNote note (dcp::VerificationNote::Code code, std::shared_ptr<const dcp::CPL> cpl);
dcp::VerificationNote note (dcp::VerificationNote::Code code, boost::filesystem::path path, std::shared_ptr<const dcp::CPL> cpl);
void add_test_subtitle (
	std::shared_ptr<dcp::TextAsset> asset, int start_frame, int end_frame, float v_position = 0,
	dcp::VAlign v_align = dcp::VAlign::CENTER, std::string text = "Hello"
	);


}


#endif
