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


/** @file  src/mxf_writer_common.h
 *  @brief Error checks and finalization shared by the picture asset writers (J2K and MPEG-2).
 *  Internal header: not installed.
 */


#ifndef LIBDCP_MXF_WRITER_COMMON_H
#define LIBDCP_MXF_WRITER_COMMON_H


#include "exceptions.h"
#include "filesystem.h"
#include "types.h"
#include "warnings.h"
LIBDCP_DISABLE_WARNINGS
#include <asdcp/AS_DCP.h>
LIBDCP_ENABLE_WARNINGS
#include <fmt/format.h>
#include <cstdint>


namespace dcp {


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


/** Copy the edit rate of asset into the descriptor and the size and aspect ratio of the descriptor
 *  into asset, then open the MXF file of asset for writing.
 */
template <class MXFWriter, class Asset, class Descriptor>
void
open_mxf_writer (MXFWriter& mxf_writer, Asset& asset, ASDCP::WriterInfo const& writer_info, Descriptor& descriptor, bool overwrite)
{
	descriptor.EditRate = ASDCP::Rational(asset.edit_rate().numerator, asset.edit_rate().denominator);

	asset.set_size(Size(descriptor.StoredWidth, descriptor.StoredHeight));
	asset.set_screen_aspect_ratio(Fraction(descriptor.AspectRatio.Numerator, descriptor.AspectRatio.Denominator));

	auto r = mxf_writer.OpenWrite(
		dcp::filesystem::fix_long_path(*asset.file()).string().c_str(),
		writer_info,
		descriptor,
		16384,
		overwrite
		);

	if (ASDCP_FAILURE(r)) {
		boost::throw_exception(MXFFileError("could not open MXF file for writing", asset.file()->string(), r));
	}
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


}


#endif
