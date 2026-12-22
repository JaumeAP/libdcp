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


/** @file  test/verify_fsk_sync_test.cc
 *  @brief Verification test for the FSK sync label that a CPL with Atmos needs
 */


#include "atmos_asset.h"
#include "atmos_asset_writer.h"
#include "cpl.h"
#include "dcp.h"
#include "reel.h"
#include "reel_atmos_asset.h"
#include "reel_mono_picture_asset.h"
#include "reel_sound_asset.h"
#include "test.h"
#include "verify.h"
#include "verify_test_helpers.h"
#include <boost/test/unit_test.hpp>


using std::make_shared;
using std::string;
using namespace verify_test;


/** @return the number of MISSING_FSK_SYNC_LABEL notes for a 14-channel DCP with the given MainSoundConfiguration */
static
int
fsk_sync_label_notes(string name, string main_sound_configuration, bool atmos)
{
	auto const path = boost::filesystem::path("build/test") / name;
	auto constexpr frames = 24;

	boost::filesystem::remove_all(path);
	boost::filesystem::create_directories(path);
	auto dcp = make_shared<dcp::DCP>(path);
	auto cpl = make_shared<dcp::CPL>("hello", dcp::ContentKind::TRAILER, dcp::Standard::SMPTE);
	cpl->set_annotation_text(string{"hello"});
	cpl->set_main_sound_configuration(dcp::MainSoundConfiguration(main_sound_configuration));
	cpl->set_main_sound_sample_rate(48000);
	cpl->set_main_picture_stored_area(dcp::Size(1998, 1080));
	cpl->set_main_picture_active_area(dcp::Size(1998, 1080));
	cpl->set_version_number(1);

	auto reel = make_shared<dcp::Reel>(
		make_shared<dcp::ReelMonoPictureAsset>(simple_picture(path, "1", frames, {}), 0),
		make_shared<dcp::ReelSoundAsset>(simple_sound(path, "1", dcp::MXFMetadata(), "en-US", frames, 48000, {}, 14), 0)
		);
	if (atmos) {
		auto asset = make_shared<dcp::AtmosAsset>(dcp::Fraction(24, 1), 0, 10, 118, 1);
		auto writer = asset->start_write(path / "atmos.mxf");
		std::vector<uint8_t> const frame(1024, 0);
		for (int i = 0; i < frames; ++i) {
			writer->write(frame.data(), static_cast<int>(frame.size()));
		}
		writer->finalize();
		reel->add(make_shared<dcp::ReelAtmosAsset>(asset, 0));
	}
	cpl->add(reel);
	dcp->add(cpl);
	dcp->set_annotation_text("hello");
	dcp->write_xml();

	return count_notes(
		dcp::verify({path}, {}, &stage, &progress, {}, xsd_test).notes,
		dcp::VerificationNote::Code::MISSING_FSK_SYNC_LABEL
		);
}


/* SMPTE ST 429-19 6.4: with Atmos, channel 14 carries the FSK sync signal and must be labelled FSKSync */
BOOST_AUTO_TEST_CASE(verify_missing_fsk_sync_label)
{
	BOOST_CHECK_EQUAL(fsk_sync_label_notes("verify_missing_fsk_sync_label", "51/L,R,C,LFE,Ls,Rs,-,-,-,-,-,-,-,-", true), 1);
	BOOST_CHECK_EQUAL(fsk_sync_label_notes("verify_present_fsk_sync_label", "51/L,R,C,LFE,Ls,Rs,-,-,-,-,-,-,-,FSKSync", true), 0);
	BOOST_CHECK_EQUAL(fsk_sync_label_notes("verify_fsk_sync_label_without_atmos", "51/L,R,C,LFE,Ls,Rs,-,-,-,-,-,-,-,-", false), 0);
}
