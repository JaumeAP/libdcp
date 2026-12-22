/*
    Copyright (C) 2012-2021 Carl Hetherington <cth@carlh.net>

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


#include "common.h"
#include "cpl.h"
#include "dcp.h"
#include "decrypted_kdm.h"
#include "encrypted_kdm.h"
#include "exceptions.h"
#include "filesystem.h"
#include "format_runtime.h"
#include "interop_text_asset.h"
#include "mono_j2k_picture_asset.h"
#include "j2k_picture_asset.h"
#include "reel.h"
#include "reel_picture_asset.h"
#include "reel_sound_asset.h"
#include "reel_text_asset.h"
#include "smpte_text_asset.h"
#include "sound_asset.h"
#include "text_asset.h"
#include "text_image.h"
#include "text_string.h"
#include <getopt.h>
#include <fmt/format.h>
#include <boost/filesystem.hpp>
#include <boost/algorithm/string.hpp>
#include <iostream>
#include <cstdlib>
#include <sstream>
#include <inttypes.h>


using std::cerr;
using std::cout;
using std::dynamic_pointer_cast;
using std::exception;
using std::max;
using std::min;
using std::pair;
using std::shared_ptr;
using std::string;
using std::stringstream;
using std::vector;
using boost::optional;
using namespace dcp;


static void
help (string n)
{
	cerr << "Syntax: " << n << " [options] [<DCP>] [<CPL>]\n"
	     << "  -s, --subtitles              list all subtitles\n"
	     << "  -p, --picture                analyse picture\n"
	     << "  -d, --decompress             decompress picture when analysing (this is slow)\n"
	     << "  -o, --only                   only output certain pieces of information; see below.\n"
	     << "      --kdm                    KDM to decrypt DCP\n"
	     << "      --private-key            private key for the certificate that the KDM is targeted at\n"
	     << "      --ignore-missing-assets  ignore missing asset files\n";

	cerr << "--only takes a comma-separated list of strings, one or more of:\n"
		"    dcp-path     DCP path\n"
		"    cpl-name-id  CPL name and ID\n"
		"    picture      picture information\n"
		"    sound        sound information\n"
		"    subtitle     picture information\n"
		"    total-time   total DCP time\n";
}

static double
mbits_per_second (int size, Fraction frame_rate)
{
	return size * 8 * frame_rate.as_float() / 1e6;
}


/* Categories of output that can be selected with --only */
static char const * const DCP_PATH = "dcp-path";
static char const * const CPL_NAME_ID = "cpl-name-id";
static char const * const PICTURE = "picture";
static char const * const SOUND = "sound";
static char const * const SUBTITLE = "subtitle";
static char const * const TOTAL_TIME = "total-time";


static bool
should_output(vector<string> const& only, string t)
{
	return only.empty() || find(only.begin(), only.end(), t) != only.end();
}

static void
maybe_output(vector<string> const& only, string t, string s)
{
	if (should_output(only, t)) {
		cout << s;
	}
}


/** Format and write a line of output in the category `category', if it is selected by --only */
template <typename... Args>
static void
output(vector<string> const& only, string category, string format, Args const&... args)
{
	maybe_output(only, category, format_runtime(format, args...));
}


static
dcp::Time
main_picture (vector<string> const& only, shared_ptr<Reel> reel, bool analyse, bool decompress)
{
	shared_ptr<dcp::ReelPictureAsset> mp = reel->main_picture ();
	if (!mp) {
		return dcp::Time();
	}

	output(only, PICTURE, "      Picture ID:  {}", mp->id());
	if (mp->entry_point()) {
		output(only, PICTURE, " entry {}", *mp->entry_point());
	}
	if (mp->duration()) {
		output(
			only, PICTURE,
			" duration {} ({}) intrinsic {}",
			*mp->duration(),
			dcp::Time(*mp->duration(), mp->frame_rate().as_float(), mp->frame_rate().as_float()).as_string(dcp::Standard::SMPTE),
		     	mp->intrinsic_duration()
			);
	} else {
		output(only, PICTURE, " intrinsic duration {}", mp->intrinsic_duration());
	}

	if (mp->asset_ref().resolved()) {
		if (mp->asset()) {
			output(only, PICTURE, "\n      Picture:     {}x{}\n", mp->asset()->size().width, mp->asset()->size().height);
		}

		shared_ptr<MonoJ2KPictureAsset> ma = dynamic_pointer_cast<MonoJ2KPictureAsset>(mp->asset());
		if (analyse && ma) {
			shared_ptr<MonoJ2KPictureAssetReader> reader = ma->start_read ();
			pair<int, int> j2k_size_range (INT_MAX, 0);
			for (int64_t i = 0; i < ma->intrinsic_duration(); ++i) {
				shared_ptr<const MonoJ2KPictureFrame> frame = reader->get_frame (i);
				if (should_output(only, PICTURE)) {
					printf("Frame %" PRId64 " J2K size %7d", i, frame->size());
				}
				j2k_size_range.first = min(j2k_size_range.first, frame->size());
				j2k_size_range.second = max(j2k_size_range.second, frame->size());

				if (decompress) {
					try {
						frame->xyz_image();
						if (should_output(only, PICTURE)) {
							printf(" decrypted OK");
						}
					} catch (exception& e) {
						if (should_output(only, PICTURE)) {
							printf(" decryption FAILED");
						}
					}
				}

				if (should_output(only, PICTURE)) {
					printf("\n");
				}

			}
			if (should_output(only, PICTURE)) {
				printf(
						"J2K size ranges from %d (%.1f Mbit/s) to %d (%.1f Mbit/s)\n",
						j2k_size_range.first, mbits_per_second(j2k_size_range.first, ma->frame_rate()),
						j2k_size_range.second, mbits_per_second(j2k_size_range.second, ma->frame_rate())
				      );
			}
		}
	} else {
		output(only, PICTURE, " - not present in this DCP.\n");
	}

	return dcp::Time (
			mp->duration().get_value_or(mp->intrinsic_duration()),
			mp->frame_rate().as_float(),
			mp->frame_rate().as_float()
			);
}

static
void
main_sound (vector<string> const& only, shared_ptr<Reel> reel)
{
	shared_ptr<dcp::ReelSoundAsset> ms = reel->main_sound ();
	if (!ms) {
		return;
	}

	output(only, SOUND, "      Sound ID:    {}", ms->id());
	if (ms->entry_point()) {
		output(only, SOUND, " entry {}", *ms->entry_point());
	}
	if (ms->duration()) {
		output(only, SOUND, " duration {} intrinsic {}", *ms->duration(), ms->intrinsic_duration());
	} else {
		output(only, SOUND, " intrinsic duration {}", ms->intrinsic_duration());
	}

	if (ms->asset_ref().resolved()) {
		if (ms->asset()) {
			output(
				only, SOUND,
				"\n      Sound:       {} channels at {}Hz\n",
				ms->asset()->channels(),
				ms->asset()->sampling_rate()
				);
		}
	} else {
		output(only, SOUND, " - not present in this DCP.\n");
	}
}

static
void
main_subtitle (vector<string> const& only, shared_ptr<Reel> reel, bool list_subtitles)
{
	auto ms = reel->main_subtitle();
	if (!ms) {
		return;
	}

	output(only, SUBTITLE, "      Subtitle ID: {}", ms->id());

	if (ms->asset_ref().resolved()) {
		auto subs = ms->asset()->texts();
		output(only, SUBTITLE, "\n      Subtitle:    {} subtitles", subs.size());
		auto iop = dynamic_pointer_cast<InteropTextAsset>(ms->asset());
		if (iop) {
			output(only, SUBTITLE, " in {}\n", iop->language());
		}
		auto smpte = dynamic_pointer_cast<SMPTETextAsset>(ms->asset());
		if (smpte && smpte->language ()) {
			output(only, SUBTITLE, " in {}\n", smpte->language().get());
		}
		if (list_subtitles) {
			for (auto k: subs) {
				auto ks = dynamic_pointer_cast<const TextString>(k);
				if (ks) {
					stringstream s;
					s << *ks;
					output(only, SUBTITLE, "{}\n", s.str());
				}
				auto is = dynamic_pointer_cast<const TextImage>(k);
				if (is) {
					stringstream s;
					s << *is;
					output(only, SUBTITLE, "{}\n", s.str());
				}
			}
		}
	} else {
		output(only, SUBTITLE, " - not present in this DCP.\n");
	}
}


int
main (int argc, char* argv[])
{
	dcp::init ();

	bool subtitles = false;
	bool picture = false;
	bool decompress = false;
	bool ignore_missing_assets = false;
	optional<boost::filesystem::path> kdm;
	optional<boost::filesystem::path> private_key;
	optional<string> only_string;

	int option_index = 0;
	while (true) {
		static struct option long_options[] = {
			{ "version", no_argument, 0, 'v' },
			{ "help", no_argument, 0, 'h' },
			{ "subtitles", no_argument, 0, 's' },
			{ "picture", no_argument, 0, 'p' },
			{ "decompress", no_argument, 0, 'd' },
			{ "only", required_argument, 0, 'o' },
			{ "ignore-missing-assets", no_argument, 0, 'A' },
			{ "kdm", required_argument, 0, 'B' },
			{ "private-key", required_argument, 0, 'C' },
			{ 0, 0, 0, 0 }
		};

		int c = getopt_long (argc, argv, "vhspdo:AB:C:", long_options, &option_index);

		if (c == -1) {
			break;
		}

		switch (c) {
		case 'v':
			cout << "libdcp version " << dcp::version << "\n";
			exit (EXIT_SUCCESS);
		case 'h':
			help (argv[0]);
			exit (EXIT_SUCCESS);
		case 's':
			subtitles = true;
			break;
		case 'p':
			picture = true;
			break;
		case 'd':
			decompress = true;
			break;
		case 'o':
			only_string = optarg;
			break;
		case 'A':
			ignore_missing_assets = true;
			break;
		case 'B':
			kdm = optarg;
			break;
		case 'C':
			private_key = optarg;
			break;
		}
	}

	if (argc <= optind || argc > (optind + 1)) {
		help (argv[0]);
		exit (EXIT_FAILURE);
	}

	if (!filesystem::exists(argv[optind])) {
		cerr << argv[0] << ": DCP or CPL " << argv[optind] << " not found.\n";
		exit (EXIT_FAILURE);
	}

	vector<string> only;
	if (only_string) {
		only = boost::split(only, *only_string, boost::is_any_of(","));
	}

	vector<shared_ptr<CPL>> cpls;
	if (boost::filesystem::is_directory(argv[optind])) {
		DCP* dcp = 0;
		vector<dcp::VerificationNote> notes;
		try {
			dcp = new DCP (argv[optind]);
			dcp->read (&notes);
			if (kdm && private_key) {
				dcp->add(DecryptedKDM(EncryptedKDM(file_to_string(*kdm)), file_to_string(*private_key)));
			}
		} catch (FileError& e) {
			cerr << "Could not read DCP " << argv[optind] << "; " << e.what() << "\n";
			exit (EXIT_FAILURE);
		} catch (ReadError& e) {
			cerr << "Could not read DCP " << argv[optind] << "; " << e.what() << "\n";
			exit (EXIT_FAILURE);
		} catch (KDMDecryptionError& e) {
			cerr << e.what() << "\n";
			exit (EXIT_FAILURE);
		}

		output(only, DCP_PATH, "DCP: {}\n", boost::filesystem::path(argv[optind]).string());

		for (auto i: dcp::filter_notes(notes, ignore_missing_assets, false)) {
			cerr << "Error: " << note_to_string(i) << "\n";
		}

		cpls = dcp->cpls ();
	} else {
		cpls.push_back (shared_ptr<CPL>(new CPL(boost::filesystem::path(argv[optind]))));
		ignore_missing_assets = true;
	}

	dcp::Time total_time;

	for (auto i: cpls) {
		if (i->annotation_text()) {
			output(only, CPL_NAME_ID, "  CPL: {} {}\n", *i->annotation_text(), i->id());
		} else {
			output(only, CPL_NAME_ID, "  CPL: {}\n", i->id());
		}

		int R = 1;
		for (auto j: i->reels()) {
			if (should_output(only, PICTURE) || should_output(only, SOUND) || should_output(only, SUBTITLE)) {
				cout << "    Reel " << R << "\n";
			}

			try {
				total_time += main_picture(only, j, picture, decompress);
			} catch (UnresolvedRefError& e) {
				if (!ignore_missing_assets) {
					cerr << e.what() << " (for main picture)\n";
				}
			}

			try {
				main_sound(only, j);
			} catch (UnresolvedRefError& e) {
				if (!ignore_missing_assets) {
					cerr << e.what() << " (for main sound)\n";
				}
			}

			try {
				main_subtitle (only, j, subtitles);
			} catch (UnresolvedRefError& e) {
				if (!ignore_missing_assets) {
					cerr << e.what() << " (for main subtitle)\n";
				}
			}

			++R;
		}
	}

	output(only, TOTAL_TIME, "Total: {}\n", total_time.as_string(dcp::Standard::SMPTE));

	return 0;
}
