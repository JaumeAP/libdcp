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


/** @file  src/mono_picture_asset.cc
 *  @brief MonoJ2KPictureAsset class
 */


#include "dcp_assert.h"
#include "equality_options.h"
#include "exceptions.h"
#include "j2k_mxf_open.h"
#include "mono_j2k_picture_asset.h"
#include "mono_j2k_picture_asset_reader.h"
#include "mono_j2k_picture_asset_writer.h"
#include "mono_j2k_picture_frame.h"
#include <asdcp/AS_DCP.h>
#include <asdcp/KM_fileio.h>


using std::dynamic_pointer_cast;
using std::shared_ptr;
using std::string;
using namespace dcp;


MonoJ2KPictureAsset::MonoJ2KPictureAsset (boost::filesystem::path file)
	: J2KPictureAsset (file)
{
	Kumu::FileReaderFactory factory;
	ASDCP::JP2K::MXFReader reader(factory);
	open_j2k_mxf (reader, file);

	read_picture_descriptor (j2k_picture_descriptor (reader));
	_id = read_writer_info (j2k_writer_info (reader));
}


MonoJ2KPictureAsset::MonoJ2KPictureAsset (Fraction edit_rate, Standard standard)
	: J2KPictureAsset (edit_rate, standard)
{

}


bool
MonoJ2KPictureAsset::equals(shared_ptr<const Asset> other, EqualityOptions const& opt, NoteHandler note) const
{
	auto other_picture = dynamic_pointer_cast<const MonoJ2KPictureAsset>(other);
	if (!other_picture) {
		return false;
	}

	Kumu::FileReaderFactory factory;
	ASDCP::JP2K::MXFReader reader_A(factory);
	DCP_ASSERT (_file);
	open_j2k_mxf (reader_A, *_file);

	ASDCP::JP2K::MXFReader reader_B(factory);
	DCP_ASSERT (other->file ());
	open_j2k_mxf (reader_B, *other->file());

	auto const desc_A = j2k_picture_descriptor (reader_A);
	auto const desc_B = j2k_picture_descriptor (reader_B);
	if (!descriptor_equals (desc_A, desc_B, note)) {
		return false;
	}

	auto const reader = start_read ();
	auto const other_reader = other_picture->start_read ();

	/* The frames are read one after another: a reader keeps its position in the file, so it cannot be shared between threads */
	return compare_frames (
		_intrinsic_duration, other_picture->intrinsic_duration(), opt, note,
		[&](int i, NoteHandler frame_note) {
			auto const frame_A = reader->get_frame (i);
			auto const frame_B = other_reader->get_frame (i);
			return frame_buffer_equals (
				i, opt, frame_note,
				frame_A->data(), frame_A->size(),
				frame_B->data(), frame_B->size()
				);
		});
}


shared_ptr<J2KPictureAssetWriter>
MonoJ2KPictureAsset::start_write(boost::filesystem::path file, Behaviour behaviour)
{
	/* Can't use make_shared here as the MonoJ2KPictureAssetWriter constructor is private */
	return shared_ptr<MonoJ2KPictureAssetWriter>(new MonoJ2KPictureAssetWriter(this, file, behaviour == Behaviour::OVERWRITE_EXISTING));
}

shared_ptr<MonoJ2KPictureAssetReader>
MonoJ2KPictureAsset::start_read () const
{
	/* Can't use make_shared here as the MonoJ2KPictureAssetReader constructor is private */
	return shared_ptr<MonoJ2KPictureAssetReader>(new MonoJ2KPictureAssetReader(this, key(), standard()));

}

string
MonoJ2KPictureAsset::cpl_node_name () const
{
	return "MainPicture";
}


bool
MonoJ2KPictureAsset::can_be_read() const
{
	if (!MXF::can_be_read()) {
		return false;
	}

	try {
		auto reader = start_read();
		reader->set_check_hmac(false);
		reader->get_frame(0)->xyz_image();
	} catch (dcp::ReadError&) {
		return false;
	} catch (dcp::MiscError&) {
		return false;
	}

	return true;
}
