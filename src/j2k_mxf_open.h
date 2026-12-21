/*
    Copyright (C) 2021 Carl Hetherington <cth@carlh.net>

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


/** @file  src/j2k_mxf_open.h
 *  @brief Opening of JPEG2000 MXF files for reading, shared by the mono and stereo picture assets.
 *  Internal header: not installed.
 */


#ifndef LIBDCP_J2K_MXF_OPEN_H
#define LIBDCP_J2K_MXF_OPEN_H


#include "exceptions.h"
#include "filesystem.h"
#include <asdcp/AS_DCP.h>
#include <boost/filesystem.hpp>
#include <boost/throw_exception.hpp>


namespace dcp {


/** Open an MXF file with a reader of type Reader (ASDCP::JP2K::MXFReader or MXFSReader)
 *  @throw MXFFileError if the file cannot be opened
 */
template <class Reader>
void
open_j2k_mxf (Reader& reader, boost::filesystem::path const& file)
{
	auto const r = reader.OpenRead(dcp::filesystem::fix_long_path(file).string().c_str());
	if (ASDCP_FAILURE(r)) {
		boost::throw_exception (MXFFileError("could not open MXF file for reading", file.string(), r));
	}
}


/** @return The picture descriptor of an MXF file opened with open_j2k_mxf()
 *  @throw ReadError if the descriptor cannot be read
 */
template <class Reader>
ASDCP::JP2K::PictureDescriptor
j2k_picture_descriptor (Reader& reader)
{
	ASDCP::JP2K::PictureDescriptor desc;
	if (ASDCP_FAILURE (reader.FillPictureDescriptor(desc))) {
		boost::throw_exception (ReadError("could not read video MXF information"));
	}
	return desc;
}


/** @return The writer info of an MXF file opened with open_j2k_mxf()
 *  @throw ReadError if the writer info cannot be read
 */
template <class Reader>
ASDCP::WriterInfo
j2k_writer_info (Reader& reader)
{
	ASDCP::WriterInfo info;
	if (ASDCP_FAILURE (reader.FillWriterInfo(info))) {
		boost::throw_exception (ReadError("could not read video MXF information"));
	}
	return info;
}


}


#endif
