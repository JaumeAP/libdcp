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


/** @file  src/j2k_picture_asset_writer_common.h
 *  @brief Parts shared by the mono and stereo J2KPictureAssetWriter classes.
 *  Internal header: not installed.
 */


#ifndef LIBDCP_J2K_PICTURE_ASSET_WRITER_COMMON_H
#define LIBDCP_J2K_PICTURE_ASSET_WRITER_COMMON_H


#include "exceptions.h"
#include "filesystem.h"
#include "j2k_picture_asset.h"
#include "j2k_picture_asset_writer.h"
#include "util.h"
#include "warnings.h"
LIBDCP_DISABLE_WARNINGS
#include <asdcp/AS_DCP.h>
#include <asdcp/KM_fileio.h>
LIBDCP_ENABLE_WARNINGS
#include <fmt/format.h>
#include <memory>


namespace dcp {


struct ASDCPJ2KStateBase
{
	ASDCPJ2KStateBase()
		: frame_buffer (4 * Kumu::Megabyte)
	{}

	ASDCP::JP2K::CodestreamParser j2k_parser;
	ASDCP::JP2K::FrameBuffer frame_buffer;
	ASDCP::WriterInfo writer_info;
	ASDCP::JP2K::PictureDescriptor picture_descriptor;
};


/** Parse a J2K frame into the frame buffer of state, ready to be written to the MXF */
template <class State>
void
parse_frame (State& state, uint8_t const * data, int size)
{
	if (ASDCP_FAILURE (state.j2k_parser.OpenReadFrame(data, size, state.frame_buffer))) {
		boost::throw_exception (MiscError ("could not parse J2K frame"));
	}
	state.frame_buffer.PlaintextOffset(0);
}


/** Throw if an asdcplib call made while writing or finalizing the MXF file of `file' failed
 *  @param what "writing" or "finalizing"
 */
template <class R>
void
check_mxf (R r, boost::filesystem::path const& file, char const * what)
{
	if (ASDCP_FAILURE(r)) {
		throw_from_asdcplib(r, file, MXFFileError(fmt::format("error in {} video MXF", what), file.string(), r));
	}
}


/** Write one frame with write_frame(&hash), which must return the asdcplib result, and describe it in the MXF
 *  @return The position, size and hash of the frame in the MXF file
 */
template <class MXFWriter, class WriteFrame>
J2KFrameInfo
write_frame_info (MXFWriter& mxf_writer, boost::filesystem::path const& file, WriteFrame write_frame)
{
	uint64_t const before_offset = mxf_writer.Tell ();

	std::string hash;
	check_mxf (write_frame(&hash), file, "writing");

	return J2KFrameInfo(before_offset, mxf_writer.Tell() - before_offset, hash);
}


/** Finalize the MXF writer if any frames were started, then set the intrinsic duration to the number of frames written */
template <class MXFWriter>
void
finalize_mxf (MXFWriter& mxf_writer, boost::filesystem::path const& file, bool started, int64_t frames_written, int64_t& intrinsic_duration)
{
	if (started) {
		check_mxf (mxf_writer.Finalize(), file, "finalizing");
	}

	intrinsic_duration = frames_written;
}


/** Finalize an MXF writer that the caller did not finalize, ignoring any error: this runs in a destructor */
template <class MXFWriter>
void
finalize_on_destruction (MXFWriter& mxf_writer, bool finalized)
{
	try {
		/* Last-resort finalization to close the file, at least */
		if (!finalized) {
			mxf_writer.Finalize();
		}
	} catch (...) {}
}


template <class P, class Q>
void
J2KPictureAssetWriter::open_mxf (std::shared_ptr<P> state, Q* asset, uint8_t const * data, int size)
{
	asset->set_file (_file);

	parse_frame (*state, data, size);

	state->j2k_parser.FillPictureDescriptor (state->picture_descriptor);
	state->picture_descriptor.EditRate = ASDCP::Rational (asset->edit_rate().numerator, asset->edit_rate().denominator);

	asset->set_size (Size (state->picture_descriptor.StoredWidth, state->picture_descriptor.StoredHeight));
	asset->set_screen_aspect_ratio (Fraction (state->picture_descriptor.AspectRatio.Numerator, state->picture_descriptor.AspectRatio.Denominator));

	asset->fill_writer_info (&state->writer_info, asset->id());

	auto r = state->mxf_writer.OpenWrite(
		dcp::filesystem::fix_long_path(*asset->file()).string().c_str(),
		state->writer_info,
		state->picture_descriptor,
		16384,
		_overwrite
		);

	if (ASDCP_FAILURE(r)) {
		boost::throw_exception (MXFFileError("could not open MXF file for writing", asset->file()->string(), r));
	}

	_started = true;
}


}


#endif
