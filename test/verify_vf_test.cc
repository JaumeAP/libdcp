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


/** @file  test/verify_vf_test.cc
 *  @brief Verification tests for virtual fingerprints (VFs) and for the FSK sync label
 */


#include "atmos_asset.h"
#include "atmos_asset_writer.h"
#include "certificate_chain.h"
#include "cpl.h"
#include "dcp.h"
#include "reel.h"
#include "reel_atmos_asset.h"
#include "reel_markers_asset.h"
#include "reel_mono_picture_asset.h"
#include "reel_smpte_text_asset.h"
#include "reel_sound_asset.h"
#include "smpte_text_asset.h"
#include "test.h"
#include "util.h"
#include "verify.h"
#include "verify_test_helpers.h"
#include <boost/test/unit_test.hpp>
#include <algorithm>


using std::make_shared;
using std::shared_ptr;
using std::string;
using std::vector;
using namespace boost::filesystem;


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

	auto const notes = dcp::verify({path}, {}, &stage, &progress, {}, xsd_test).notes;
	return static_cast<int>(std::count_if(notes.begin(), notes.end(), [](dcp::VerificationNote const& note) {
		return note.code() == dcp::VerificationNote::Code::MISSING_FSK_SYNC_LABEL;
	}));
}


/* SMPTE ST 429-19 6.4: with Atmos, channel 14 carries the FSK sync signal and must be labelled FSKSync */
BOOST_AUTO_TEST_CASE(verify_missing_fsk_sync_label)
{
	BOOST_CHECK_EQUAL(fsk_sync_label_notes("verify_missing_fsk_sync_label", "51/L,R,C,LFE,Ls,Rs,-,-,-,-,-,-,-,-", true), 1);
	BOOST_CHECK_EQUAL(fsk_sync_label_notes("verify_present_fsk_sync_label", "51/L,R,C,LFE,Ls,Rs,-,-,-,-,-,-,-,FSKSync", true), 0);
	BOOST_CHECK_EQUAL(fsk_sync_label_notes("verify_fsk_sync_label_without_atmos", "51/L,R,C,LFE,Ls,Rs,-,-,-,-,-,-,-,-", false), 0);
}


/** Write a DCP (which may be a VF) containing one reel for each of the given text assets.  The asset in each reel is only
 *  written into the DCP if it was made in `dir`; assets which are somewhere else (in another DCP) are only referred to
 *  by the CPL, as in a VF.
 */
static
shared_ptr<dcp::CPL>
write_dcp_with_text_reels(path dir, dcp::TextType type, vector<shared_ptr<dcp::SMPTETextAsset>> assets)
{
	auto cpl = make_shared<dcp::CPL>("hello", dcp::ContentKind::TRAILER, dcp::Standard::SMPTE);
	for (auto asset: assets) {
		auto reel = make_shared<dcp::Reel>();
		reel->add(make_shared<dcp::ReelSMPTETextAsset>(type, asset, dcp::Fraction(24, 1), asset->intrinsic_duration(), 0));
		reel->add(simple_markers());
		cpl->add(reel);
	}

	auto dcp = make_shared<dcp::DCP>(dir);
	dcp->add(cpl);
	dcp->set_annotation_text("hello");

	auto signer = make_shared<dcp::CertificateChain>(dcp::file_to_string("test/data/certificate_chain"));
	signer->set_key(dcp::file_to_string("test/data/private.key"));
	dcp->write_xml(signer);

	return cpl;
}


/** @return a text asset written to `dir`/`filename`, with one subtitle with the given text */
static
shared_ptr<dcp::SMPTETextAsset>
write_text_asset(path dir, string filename, string text)
{
	auto asset = make_shared<dcp::SMPTETextAsset>();
	asset->set_start_time(dcp::Time());
	add_test_subtitle(asset, 96, 300, 0.0, dcp::VAlign::CENTER, text);
	asset->set_language(dcp::LanguageTag("de-DE"));
	add_font(asset);
	asset->write(dir / filename);
	return asset;
}


/** Make an OV in `ov_dir` which has one reel with a text asset of the given type, and then a VF in `vf_dir`
 *  whose CPL refers to that asset without including it.
 */
static
shared_ptr<dcp::CPL>
make_vf_referring_to_text(path ov_dir, path vf_dir, dcp::TextType type, string text)
{
	prepare_directory(ov_dir);
	auto ov_asset = write_text_asset(ov_dir, "subs.mxf", text);
	write_dcp_with_text_reels(ov_dir, type, { ov_asset });

	prepare_directory(vf_dir);
	return write_dcp_with_text_reels(vf_dir, type, { ov_asset });
}


/** Verify the VF in `vf_dir` and check that its only problems are the expected ones for a CPL
 *  whose text asset `external_asset_id` is in another DCP.
 */
static void
check_vf_with_external_text_asset(path vf_dir, shared_ptr<dcp::CPL> cpl, string external_asset_id)
{
	using VN = dcp::VerificationNote;
	using VC = VN::Code;

	vector<dcp::VerificationNote> notes;
	BOOST_REQUIRE_NO_THROW(notes = dcp::verify({vf_dir}, {}, &stage, &progress, {}, xsd_test).notes);

	check_verify_result(notes, {
		note(VC::NONE_ENCRYPTED, cpl),
		note(VC::MATCHING_CPL_HASHES, cpl),
		VN(VC::VALID_CPL_ANNOTATION_TEXT).set_cpl_id(cpl->id()).set_annotation_text(string{"hello"}),
		note(VC::MATCHING_PKL_ANNOTATION_TEXT_WITH_CPL, cpl),
		note(VC::VALID_CONTENT_KIND, cpl).set_content_kind("trailer"),
		note(VC::VALID_CONTENT_VERSION_LABEL_TEXT, cpl).set_content_version(cpl->content_version()->label_text),
		VN(VC::MISSING_CPL_METADATA, cpl->file().get()).set_cpl_id(cpl->id()),
		VN(VC::EXTERNAL_ASSET).set_asset_id(external_asset_id)
	});
}


/** Verifying a VF whose closed captions are in another DCP should not throw: we can't check the closed
 *  captions but it is not an error that they are missing (the CPL could be completed by the OV).
 */
BOOST_AUTO_TEST_CASE(verify_vf_with_closed_caption_in_another_dcp)
{
	auto const ov_dir = path("build/test/verify_vf_with_closed_caption_in_another_dcp_ov");
	auto const vf_dir = path("build/test/verify_vf_with_closed_caption_in_another_dcp_vf");
	auto cpl = make_vf_referring_to_text(ov_dir, vf_dir, dcp::TextType::CLOSED_CAPTION, "Hello");

	check_vf_with_external_text_asset(vf_dir, cpl, cpl->reels()[0]->closed_captions()[0]->id());
}


/** The same for open subtitles, which have always been handled correctly: this is the behaviour
 *  that closed captions should match.
 */
BOOST_AUTO_TEST_CASE(verify_vf_with_open_subtitle_in_another_dcp)
{
	auto const ov_dir = path("build/test/verify_vf_with_open_subtitle_in_another_dcp_ov");
	auto const vf_dir = path("build/test/verify_vf_with_open_subtitle_in_another_dcp_vf");
	auto cpl = make_vf_referring_to_text(ov_dir, vf_dir, dcp::TextType::OPEN_SUBTITLE, "Hello");

	check_vf_with_external_text_asset(vf_dir, cpl, cpl->reels()[0]->main_subtitle()->id());
}


/** An OV and a VF verified together: the problems in the closed captions are reported (once, for the OV)
 *  and verifying the VF does not throw.
 */
BOOST_AUTO_TEST_CASE(verify_vf_and_ov_with_closed_caption_problem)
{
	auto const ov_dir = path("build/test/verify_vf_and_ov_with_closed_caption_problem_ov");
	auto const vf_dir = path("build/test/verify_vf_and_ov_with_closed_caption_problem_vf");
	/* 34 characters is too long for a closed caption line */
	make_vf_referring_to_text(ov_dir, vf_dir, dcp::TextType::CLOSED_CAPTION, "0123456789012345678901234567890123");

	vector<dcp::VerificationNote> notes;
	BOOST_REQUIRE_NO_THROW(notes = dcp::verify({ov_dir, vf_dir}, {}, &stage, &progress, {}, xsd_test).notes);

	auto count = [&notes](dcp::VerificationNote::Code code) {
		return std::count_if(notes.begin(), notes.end(), [code](dcp::VerificationNote const& n) { return n.code() == code; });
	};

	BOOST_CHECK_EQUAL(count(dcp::VerificationNote::Code::INVALID_CLOSED_CAPTION_LINE_LENGTH), 1);
	BOOST_CHECK_EQUAL(count(dcp::VerificationNote::Code::EXTERNAL_ASSET), 1);
}


/** A VF with two reels, the closed captions of one being in another DCP and those of the other being in the VF.
 *  The ones that are present should still be checked.
 */
static
void
check_vf_with_some_closed_captions_in_another_dcp(string name, bool external_first)
{
	auto const ov_dir = path("build/test/" + name + "_ov");
	auto const vf_dir = path("build/test/" + name + "_vf");

	prepare_directory(ov_dir);
	auto external = write_text_asset(ov_dir, "subs.mxf", "Hello");
	write_dcp_with_text_reels(ov_dir, dcp::TextType::CLOSED_CAPTION, { external });

	prepare_directory(vf_dir);
	/* 34 characters is too long for a closed caption line */
	auto local = write_text_asset(vf_dir, "local.mxf", "0123456789012345678901234567890123");
	auto cpl = write_dcp_with_text_reels(
		vf_dir, dcp::TextType::CLOSED_CAPTION, external_first ? vector<shared_ptr<dcp::SMPTETextAsset>>{ external, local } : vector<shared_ptr<dcp::SMPTETextAsset>>{ local, external }
		);

	vector<dcp::VerificationNote> notes;
	BOOST_REQUIRE_NO_THROW(notes = dcp::verify({vf_dir}, {}, &stage, &progress, {}, xsd_test).notes);

	auto count = [&notes](dcp::VerificationNote::Code code) {
		return std::count_if(notes.begin(), notes.end(), [code](dcp::VerificationNote const& n) { return n.code() == code; });
	};

	/* The closed caption which is in the VF has been checked ... */
	BOOST_CHECK_EQUAL(count(dcp::VerificationNote::Code::INVALID_CLOSED_CAPTION_LINE_LENGTH), 1);
	/* ... and the one which is not has been reported as external (only that one) */
	BOOST_CHECK_EQUAL(count(dcp::VerificationNote::Code::EXTERNAL_ASSET), 1);
	auto missing = std::find_if(notes.begin(), notes.end(), [](dcp::VerificationNote const& n) { return n.code() == dcp::VerificationNote::Code::EXTERNAL_ASSET; });
	BOOST_REQUIRE(missing != notes.end());
	BOOST_CHECK_EQUAL(missing->asset_id().get_value_or(""), cpl->reels()[external_first ? 0 : 1]->closed_captions()[0]->id());
}


BOOST_AUTO_TEST_CASE(verify_vf_with_some_closed_captions_in_another_dcp1)
{
	check_vf_with_some_closed_captions_in_another_dcp("verify_vf_with_some_closed_captions_in_another_dcp1", true);
}


BOOST_AUTO_TEST_CASE(verify_vf_with_some_closed_captions_in_another_dcp2)
{
	check_vf_with_some_closed_captions_in_another_dcp("verify_vf_with_some_closed_captions_in_another_dcp2", false);
}
