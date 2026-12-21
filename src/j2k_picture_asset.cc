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


/** @file  src/picture_asset.cc
 *  @brief J2KPictureAsset class
 */


#include "dcp_assert.h"
#include "equality_options.h"
#include "exceptions.h"
#include "j2k_transcode.h"
#include "openjpeg_image.h"
#include "j2k_picture_asset.h"
#include "j2k_picture_asset_writer.h"
#include <asdcp/AS_DCP.h>
#include <asdcp/KM_fileio.h>
#include <libxml++/nodes/element.h>
#include <fmt/format.h>
#include <boost/filesystem.hpp>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <list>


using std::string;
using std::list;
using std::max;
using std::pair;
using std::make_pair;
using std::shared_ptr;
using namespace dcp;


namespace {


/** @return Mean and standard deviation of the absolute differences between the components of two images */
struct DifferenceStatistics {
	double mean;
	double std_dev;
};


DifferenceStatistics
difference_statistics (OpenJPEGImage const& a, OpenJPEGImage const& b)
{
	auto const pixels = a.size().width * a.size().height;

	/* Sums are in doubles, so no term is truncated */
	double sum = 0;
	double sum_of_squares = 0;
	for (int c = 0; c < 3; ++c) {
		auto const data_a = a.data(c);
		auto const data_b = b.data(c);
		for (int j = 0; j < pixels; ++j) {
			double const t = std::abs(data_a[j] - data_b[j]);
			sum += t;
			sum_of_squares += t * t;
		}
	}

	auto const count = double(pixels) * 3;
	auto const mean = sum / count;
	auto const variance = max(0.0, sum_of_squares / count - mean * mean);
	return { mean, std::sqrt(variance) };
}


}


J2KPictureAsset::J2KPictureAsset(boost::filesystem::path file)
	: PictureAsset(file)
{

}


J2KPictureAsset::J2KPictureAsset(Fraction edit_rate, Standard standard)
	: PictureAsset(edit_rate, standard)
{

}


void
J2KPictureAsset::read_picture_descriptor (ASDCP::JP2K::PictureDescriptor const & desc)
{
	_size.width = desc.StoredWidth;
	_size.height = desc.StoredHeight;
	_edit_rate = Fraction (desc.EditRate.Numerator, desc.EditRate.Denominator);
	_intrinsic_duration = desc.ContainerDuration;
	_frame_rate = Fraction (desc.SampleRate.Numerator, desc.SampleRate.Denominator);
	_screen_aspect_ratio = Fraction (desc.AspectRatio.Numerator, desc.AspectRatio.Denominator);
}


bool
J2KPictureAsset::descriptor_equals (
	ASDCP::JP2K::PictureDescriptor const & a, ASDCP::JP2K::PictureDescriptor const & b, NoteHandler note
	) const
{
	if (
		a.EditRate != b.EditRate ||
		a.SampleRate != b.SampleRate ||
		a.StoredWidth != b.StoredWidth ||
		a.StoredHeight != b.StoredHeight ||
		a.AspectRatio != b.AspectRatio ||
		a.Rsize != b.Rsize ||
		a.Xsize != b.Xsize ||
		a.Ysize != b.Ysize ||
		a.XOsize != b.XOsize ||
		a.YOsize != b.YOsize ||
		a.XTsize != b.XTsize ||
		a.YTsize != b.YTsize ||
		a.XTOsize != b.XTOsize ||
		a.YTOsize != b.YTOsize ||
		a.Csize != b.Csize
//		a.CodingStyleDefault != b.CodingStyleDefault ||
//		a.QuantizationDefault != b.QuantizationDefault
		) {

		note (NoteType::ERROR, "video MXF picture descriptors differ");
		return false;
	}

	if (a.ContainerDuration != b.ContainerDuration) {
		note (NoteType::ERROR, "video container durations differ");
	}

//		for (unsigned int j = 0; j < ASDCP::JP2K::MaxComponents; ++j) {
//			if (a.ImageComponents[j] != b.ImageComponents[j]) {
//				notes.pack_start ("video MXF picture descriptors differ");
//			}
//		}

	return true;
}


bool
J2KPictureAsset::frame_buffer_equals (
	int frame, EqualityOptions const& opt, NoteHandler note,
	uint8_t const * data_A, unsigned int size_A, uint8_t const * data_B, unsigned int size_B
	) const
{
	if (size_A == size_B && memcmp (data_A, data_B, size_A) == 0) {
		note (NoteType::NOTE, "J2K identical");
		/* Easy result; the J2K data is identical */
		return true;
	}

	/* Decompress the images to bitmaps */
	auto const image_A = decompress_j2k (data_A, size_A, 0);
	auto const image_B = decompress_j2k (data_B, size_B, 0);

		if (image_A->size() != image_B->size()) {
		note(NoteType::ERROR, fmt::format("image sizes for frame {} differ", frame));
			return false;
		}

	auto const stats = difference_statistics (*image_A, *image_B);

	note (NoteType::NOTE, fmt::format("mean difference {} deviation {}", stats.mean, stats.std_dev));

	if (stats.mean > opt.max_mean_pixel_error) {
		note (
			NoteType::ERROR,
			fmt::format("mean {} out of range {} in frame {}", stats.mean, opt.max_mean_pixel_error, frame)
			);

		return false;
	}

	if (stats.std_dev > opt.max_std_dev_pixel_error) {
		note (
			NoteType::ERROR,
			fmt::format("standard deviation {} out of range {} in frame {}", stats.std_dev, opt.max_std_dev_pixel_error, frame)
			);

		return false;
	}

	return true;
}


bool
J2KPictureAsset::compare_frames (
	int frames, int other_frames, EqualityOptions const& opt, NoteHandler note,
	boost::function<bool (int, NoteHandler)> const& compare_frame
	) const
{
	bool result = true;

	for (int i = 0; i < frames; ++i) {
		if (i >= other_frames) {
			return false;
		}

		/* Notes for this frame are collected and then passed on in frame order */
		list<pair<NoteType, string>> notes;
		auto const frame_note = [&notes](NoteType t, string s) {
			notes.push_back (make_pair (t, s));
		};

		bool same = false;
		try {
			same = compare_frame (i, frame_note);
		} catch (ReadError& e) {
			/* If there was a problem reading the frame data we'll just assume the two frames are not equal. */
			frame_note (NoteType::ERROR, e.what ());
		}

		note (NoteType::PROGRESS, fmt::format("Compared video frame {} of {}", i, frames));
		for (auto const& n: notes) {
			note (n.first, n.second);
		}

		if (!same) {
			result = false;
			if (!opt.keep_going) {
				break;
			}
		}
	}

	return result;
}


string
J2KPictureAsset::static_pkl_type (Standard standard)
{
	switch (standard) {
	case Standard::INTEROP:
		return "application/x-smpte-mxf;asdcpKind=Picture";
	case Standard::SMPTE:
		return "application/mxf";
	default:
		DCP_ASSERT (false);
	}
}


string
J2KPictureAsset::pkl_type (Standard standard) const
{
	return static_pkl_type (standard);
}
