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


/** @file  test/verify_test_helpers.cc
 *  @brief Helpers shared by the verification tests
 */


#include "cpl.h"
#include "smpte_text_asset.h"
#include "text_string.h"
#include "verify_test_helpers.h"
#include <fmt/format.h>
#include <boost/filesystem.hpp>
#include <boost/test/unit_test.hpp>
#include <algorithm>


using std::list;
using std::make_pair;
using std::pair;
using std::shared_ptr;
using std::string;
using std::vector;
using boost::optional;
using namespace boost::filesystem;


list<pair<string, optional<path>>> verify_test::stages;


void
verify_test::stage (string s, optional<path> p)
{
	stages.push_back (make_pair (s, p));
}


void
verify_test::progress (float)
{

}


void
verify_test::prepare_directory (path path)
{
	using namespace boost::filesystem;
	remove_all (path);
	create_directories (path);
}


string
verify_test::to_string(dcp::VerificationNote const& note)
{
	string s = note_to_string(note) + fmt::format(
		"\n  [{} {} {} {} {} {} ",
		static_cast<int>(note.type()),
		static_cast<int>(note.code()),
		note.file().get_value_or("<none>").string(),
		note.line().get_value_or(0),
		note.frame().get_value_or(0),
		note.reel_index().get_value_or(-1)
		);

	s += fmt::format(
		"{} {} {} {} {}]\n",
		note.asset_id().get_value_or("<none>"),
		note.other_asset_id().get_value_or("<none>"),
		note.cpl_id().get_value_or("<none>"),
		note.reference_hash().get_value_or("<none>"),
		note.calculated_hash().get_value_or("<none>")
		);

	return s;
}


void
verify_test::check_verify_result(vector<dcp::VerificationNote> notes, vector<dcp::VerificationNote> test_notes)
{
	std::sort(notes.begin(), notes.end());
	std::sort(test_notes.begin(), test_notes.end());

	string message = "\n";

	vector<dcp::VerificationNote> not_expected;
	for (auto note: notes) {
		auto iter = std::find_if(test_notes.begin(), test_notes.end(), [note](dcp::VerificationNote const& n) { return note.type() == n.type() && note.code() == n.code(); });
		if (iter != test_notes.end() && *iter != note) {
			message += "Wrong details:\n --seen     " + to_string(note) + " --expected " + to_string(*iter) + "\n";
		} else if (iter == test_notes.end()) {
			not_expected.push_back(note);
		}
	}

	vector<dcp::VerificationNote> not_seen;
	for (auto note: test_notes) {
		auto iter = std::find_if(notes.begin(), notes.end(), [note](dcp::VerificationNote const& n) { return note.type() == n.type() && note.code() == n.code(); });
		if (iter == notes.end()) {
			not_seen.push_back(note);
		}
	}

	for (auto note: not_expected) {
		message += "Not expected:\n" + to_string(note) + "\n";
	}

	for (auto note: not_seen) {
		message += "Not seen:\n" + to_string(note) + "\n";
	}

	BOOST_REQUIRE_MESSAGE(notes == test_notes, message);
}


void
verify_test::add_font(shared_ptr<dcp::TextAsset> asset)
{
	dcp::ArrayData fake_font(1024);
	asset->add_font("font", fake_font);
}


dcp::VerificationNote
verify_test::note(dcp::VerificationNote::Code code, shared_ptr<const dcp::CPL> cpl)
{
       return dcp::VerificationNote(code).set_cpl_id(cpl->id());
}


dcp::VerificationNote
verify_test::note(dcp::VerificationNote::Code code, boost::filesystem::path path, shared_ptr<const dcp::CPL> cpl)
{
       return dcp::VerificationNote(code, path).set_cpl_id(cpl->id());
}


void
verify_test::add_test_subtitle (shared_ptr<dcp::TextAsset> asset, int start_frame, int end_frame, float v_position, dcp::VAlign v_align, string text)
{
	asset->add (
		std::make_shared<dcp::TextString>(
			optional<string>(),
			false,
			false,
			false,
			dcp::Colour(),
			42,
			1,
			dcp::Time(start_frame, 24, 24),
			dcp::Time(end_frame, 24, 24),
			0,
			dcp::HAlign::CENTER,
			v_position,
			v_align,
			0, vector<dcp::Text::VariableZPosition>(),
			dcp::Direction::LTR,
			text,
			dcp::Effect::NONE,
			dcp::Colour(),
			dcp::Time(),
			dcp::Time(),
			0,
			std::vector<dcp::Ruby>()
		)
	);
}


/** @return the number of notes that have the given code */
int
verify_test::count_notes(vector<dcp::VerificationNote> const& notes, dcp::VerificationNote::Code code)
{
	return static_cast<int>(std::count_if(notes.begin(), notes.end(), [code](dcp::VerificationNote const& note) {
		return note.code() == code;
	}));
}
